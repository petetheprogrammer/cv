"""Zone PCI: calibrated screen-space projection toward bat contact.

The target follows a measured curve at the queued swing's contact time, not a
3-D plate intersection. The game's Zone interface maps stick deflection to PCI
position. Physical override and the final output lease live in the receiver.
"""
from collections import deque
import math
from swing_trajectory import project_ball

# Mirrored by the receiver: the action's original deadline owns this window.
SNAP_BEFORE_MS = 50
SNAP_AFTER_MS = 350


def map_stick(tx, ty, cx, cy, hx, hy, settings):
    """Invert calibrated screen travel, including MLB's radial response curve.

    Ranges remain stick percentages required at each zone edge. Corrections
    are screen offsets in percent of the zone's half-width/height, applied
    before inversion so a center correction stays consistent across the zone.
    """
    power = 2 if settings.pci_squared_response else 1
    x = ((tx-cx)/hx+settings.pci_x_offset/100)*(settings.pci_x_range/100)**power
    y = ((ty-cy)/hy+settings.pci_y_offset/100)*(settings.pci_y_range/100)**power
    if power == 1:
        x, y = max(-1, min(1, x)), max(-1, min(1, y))
    radius = math.hypot(x,y)
    if radius > 0:
        # The measured response scales the entire stick vector by its length;
        # independent square roots would give wrong diagonal placement.
        scale = min(1.0, radius**(1/power))/radius
        x, y = x*scale, y*scale
    if settings.pci_invert_y:
        y = -y
    return x*100, y*100


class ForecastStability:
    """Require agreement across distinct measured frames before fast movement."""
    def __init__(self):
        self.samples = deque(maxlen=3)

    def clear(self):
        self.samples.clear()

    def observe(self, stamp, target_ns, point, hx, hy):
        if self.samples:
            previous_stamp, previous_time, previous_point = self.samples[-1]
            if stamp <= previous_stamp:
                return False  # A repeated picture is not independent evidence.
            distance = math.hypot((point[0]-previous_point[0])/hx, (point[1]-previous_point[1])/hy)
            if stamp-previous_stamp >= 75_000_000 or abs(target_ns-previous_time) > 75_000_000 or distance > .35:
                self.clear()
        self.samples.append((stamp,target_ns,point))
        if len(self.samples) < 3 or stamp-self.samples[0][0] < 25_000_000:
            return False
        return all(math.hypot((point[0]-p[0])/hx, (point[1]-p[1])/hy) <= .35
                   for _,_,p in self.samples)


def placement_error(current, desired, settings):
    """Distance in zone half-extents, accounting for MLB's radial response."""
    power = 2 if settings.pci_squared_response else 1
    def position(axes):
        x,y = (v/100 for v in axes)
        scale = math.hypot(x,y) if power == 2 else 1
        return (x*scale/(settings.pci_x_range/100)**power,
                y*scale/(settings.pci_y_range/100)**power)
    a,b = position(current),position(desired)
    return math.dist(a,b)


class PciController:
    def __init__(self):
        self.clear()

    def clear(self):
        self.axes = None
        self._filtered_axes = None
        self.target = None
        self.updated_ns = None
        self.holding = False
        self.coasting = False
        self.velocity = (0.0, 0.0)
        self.lease_ms = 75
        self.projected_contact = False
        self.forecast = ForecastStability()
        self.forecast_ready = False
        self.response = 'waiting'
        self.response_ms = 0.0
        self.projection_ns = None

    def step(self, engine, settings, width, height, now_ns, fresh=True):
        axes = self._track(engine, settings, width, height, now_ns, fresh)
        if not settings.pci_snap or axes is None:
            return axes
        if engine.pending is None:
            self.response = 'manual - waiting for swing'
            return None
        due = engine.pending[0]
        end = due+min(settings.pulse_ms, SNAP_AFTER_MS)*1_000_000
        if not due-SNAP_BEFORE_MS*1_000_000 <= now_ns < end:
            self.response = 'manual - outside swing window'
            return None
        self.lease_ms = min(self.lease_ms, max(1, math.ceil((end-now_ns)/1e6)))
        self.response = 'snap at swing'
        return axes

    def _track(self, engine, settings, width, height, now_ns, fresh=True):
        if (not fresh or not settings.enabled or not settings.pci_enabled or
                settings.edit_box or engine.last_frame_ns is None or
                now_ns < engine.pci_resume_ns or
                now_ns < engine.last_frame_ns or now_ns-engine.last_frame_ns >= 75_000_000):
            self.clear()
            return None
        committed = (engine.pending is not None and
                     engine.pending[0] <= now_ns < engine.pending[0]+settings.pulse_ms*1_000_000)
        calibration = engine.track.calibration if settings.contact_enabled else None
        if settings.contact_enabled and calibration is None:
            self.clear()
            return None
        image_lead = calibration.command_to_contact_ms if calibration else settings.lead_ms+settings.pci_lead_ms
        contact_ns = (engine.pending[0]+round(image_lead*1_000_000)
                      if engine.pending is not None else None)
        if committed and contact_ns <= now_ns:
            if self.axes is not None:
                self.holding = True
                self.response = 'holding'
                self.coasting = False
                self.lease_ms = 75
                return self.axes
            self.clear()
            return None
        # The grace deadline stays anchored to the last real observation,
        # never to an extrapolated position. Ambiguity gets no grace.
        coasting = (not engine.measured_this_frame and engine.track_gap_safe and
            engine.track.confirmed and self.axes is not None and
            engine.track.last_ns is not None and
            0 <= now_ns-engine.track.last_ns < 75_000_000)
        if not engine.measured_this_frame or not engine.track.confirmed:
            if committed and self.axes is not None:
                self.holding = True
                self.response = 'holding'
                self.coasting = False
                self.lease_ms = 75
                return self.axes
            if not coasting:
                self.clear()
                return None
        x, y, w, h = settings.zone_box
        cx, cy, hx, hy = (x+w/2)*width, (y+h/2)*height, w*width/2, h*height/2
        stamp, bx, by = engine.track.samples[-1]
        vx, vy = self.velocity if coasting else engine.track.velocity
        if not coasting and engine.prediction is not None:
            vx, vy = engine.prediction.velocity
        if not all(math.isfinite(v) for v in (bx, by, vx, vy, hx, hy)) or min(hx, hy) <= 0:
            self.clear()
            return None
        # Do not chase a post-pitch result marker or ball rolling off-screen.
        if abs(bx-cx) > hx*2 or abs(by-cy) > hy*2:
            if committed and self.axes is not None:
                self.holding = True
                self.response = 'holding'
                self.coasting = False
                self.lease_ms = 75
                return self.axes
            self.clear()
            return None
        lead = min(100.0, max(0.0, (now_ns-stamp)/1e6)+settings.pci_lead_ms)
        tx = bx+max(-hx, min(hx, vx*lead))
        ty = by+max(-hy, min(hy, vy*lead))
        if settings.contact_enabled:
            # The shared calibration already includes button-to-contact and
            # capture delay. Do not add the legacy PCI delay/lead a second time.
            fit = engine.track.contact_fit
            if fit is not None and calibration.pci_radius is not None:
                contact_ns = fit.time_at_radius(calibration.radius,calibration.pci_radius)
            elif contact_ns is None and engine.prediction is not None:
                contact_ns = engine.prediction.contact_ns+settings.contact_timing_ms*1_000_000
            point = fit.project(contact_ns) if fit is not None and contact_ns is not None else None
            if point is None:
                if committed and self.axes is not None:
                    self.response = 'holding'; self.holding = True
                    return self.axes
                self.clear()
                return None
            tx,ty,_ = point
            projected = (tx,ty)
            self.projection_ns = contact_ns
        else:
            projected, horizon = self.legacy_projection(engine,settings,height,now_ns,stamp,contact_ns)
            self.projection_ns = stamp+round(horizon*1e6) if projected is not None else None
            if projected is not None:
                tx, ty = projected
        self.projected_contact = projected is not None
        if not coasting:
            if projected is None:
                self.forecast.clear()
                self.forecast_ready = False
            else:
                self.forecast_ready = self.forecast.observe(stamp,self.projection_ns,projected,hx,hy)
        self.target = (max(0, min(width-1, tx)), max(0, min(height-1, ty)))
        ax, ay = map_stick(tx, ty, cx, cy, hx, hy, settings)
        self.response_ms = float(settings.pci_smoothing_ms)
        self.response = ('coasting' if coasting else 'confirming contact' if projected is not None else 'following')
        if settings.pci_snap:
            # Still measure/project throughout the pitch, but publish only in
            # the action window. The snap uses the calibrated contact target
            # immediately instead of smoothing toward it after the swing.
            self.response_ms = 0.0
        elif self.axes is not None and self.updated_ns is not None and settings.pci_smoothing_ms:
            current = self._filtered_axes if self._filtered_axes is not None else self.axes
            if self.forecast_ready and not coasting:
                error = placement_error(current,(ax,ay),settings)
                fast = max(0.0,min(1.0,(error-.10)/.50))
                self.response_ms += (min(4.0,self.response_ms)-self.response_ms)*fast
                self.response = 'positioning' if fast > 0 else 'correcting'
                # The game commits PCI as the swing begins. Fine corrections
                # must settle before the button deadline too, not spend the
                # user's full smoothing interval converging after commitment.
                # Only a queued swing plus independent, agreeing forecasts can
                # use this fast path. Gaps/ambiguity/staleness keep their guards.
                if engine.pending is not None and 0 <= engine.pending[0]-now_ns <= 75_000_000:
                    self.response_ms = min(4.0,self.response_ms)
                    self.response = 'positioning before swing'
            dt = max(0, min(75, (now_ns-self.updated_ns)/1e6))
            alpha = 1-math.exp(-dt/self.response_ms)
            ax = current[0]+alpha*(ax-current[0])
            ay = current[1]+alpha*(ay-current[1])
        elif self.forecast_ready and not coasting:
            self.response = 'positioning'
        self._filtered_axes = (ax,ay)
        self.axes = (int(round(ax)), int(round(ay)))
        self.updated_ns = now_ns
        self.holding = False
        self.coasting = coasting
        self.velocity = (vx, vy)
        self.lease_ms = (max(1, 75-math.ceil((engine.last_frame_ns-stamp)/1e6))
                         if coasting else 75)
        return self.axes

    @staticmethod
    def legacy_projection(engine, settings, height, now_ns, stamp, contact_ns):
        if contact_ns is None:
            # Position for the forecast swing rather than following a rolling
            # "swing now" horizon. Never aim for contact earlier than a button
            # press issued now could reach. Queued deadlines stay authoritative.
            contact_ns = now_ns+(settings.lead_ms+settings.pci_lead_ms)*1_000_000
            if engine.prediction is not None:
                requested = engine.prediction.contact_ns+(settings.timing_ms+settings.pci_lead_ms)*1_000_000
                contact_ns = max(contact_ns, requested)
        # Estimate both coordinates at the same bat-contact time. In particular
        # a falling pitch must not be aimed using only its present velocity or
        # the swing predictor's fixed-height screen line. Cap extrapolation to
        # the measured history; unreliable fits keep the short fallback above.
        span = ((stamp-engine.track.samples[0][0])/1e6 if engine.track.samples else 0)
        # Arrival timestamps only expose time spent inside Apollo. The delayed
        # HDMI image still needs its separately calibrated capture compensation.
        horizon = min(400, max(0, span)*3,
                      max(0, (contact_ns-stamp)/1e6)+settings.pci_capture_delay_ms)
        projected = project_ball(engine.track.samples, stamp+round(horizon*1e6), height,
                                 engine.track.sizes)
        if projected is None:
            short_horizon=min(horizon,200,max(0,span)*1.5)
            projected=project_ball(engine.track.samples,stamp+round(short_horizon*1e6),height)
            horizon=short_horizon
        return projected, horizon
