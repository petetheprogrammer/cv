"""Preview-only vertical motion: measured screen pixels, never swing commands."""
from dataclasses import dataclass
import math

import cv2
import numpy as np


@dataclass(frozen=True)
class VerticalMotion:
    points: tuple
    span_ms: float
    drop_px: float
    speed_px_s: float
    state: str


def vertical_motion(samples, height):
    """Fit the last 100 ms of distinct measured centers; positive Y is down.

    A short fit suppresses pixel jitter without using predicted ball positions.
    Repeated pictures never extend this history. The caller gates freshness,
    acquisition and missing detections using the existing tracking readout.
    """
    if len(samples) < 3:
        return None
    end = samples[-1][0]
    recent = [s for s in samples if 0 <= end-s[0] <= 100_000_000]
    if len(recent) < 3 or not all(math.isfinite(v) for s in recent for v in s):
        return None
    if any(not 0 < b[0]-a[0] < 75_000_000 for a, b in zip(recent, recent[1:])):
        return None
    span_ms = (end-recent[0][0])/1e6
    if span_ms < 30:
        return None
    times = [(s[0]-end)/1e9 for s in recent]
    ys = [s[2] for s in recent]
    mt, my = sum(times)/len(times), sum(ys)/len(ys)
    speed = sum((t-mt)*(y-my) for t, y in zip(times, ys))/sum((t-mt)**2 for t in times)
    drop = speed*span_ms/1000
    # Resolution-scaled deadband keeps tiny box jitter from flashing red/green.
    threshold = max(1.0, height*.0015)
    state = 'DROPPING' if drop > threshold else 'RISING' if drop < -threshold else 'LEVEL'
    return VerticalMotion(tuple(zip(times, ys)), span_ms, drop, speed, state)


def draw_vertical_motion(preview, zone, motion):
    """Small height-versus-time trace beside the zone, kept inside the picture."""
    height, width = preview.shape[:2]
    scale = max(.70, min(1.35, height/1080))
    font = cv2.FONT_HERSHEY_SIMPLEX
    font_scale = .43*scale
    color = ((85, 85, 250) if motion.state == 'DROPPING' else (100, 225, 100)) if motion else (155, 155, 155)
    title = 'Ball: '+(motion.state.lower() if motion else 'waiting for track')
    lines = ([f'Drop {motion.drop_px:+.0f} px / {motion.span_ms:.0f} ms',
              f'Vertical {motion.speed_px_s:+.0f} px/s'] if motion else
             ['Drop -- px', 'Vertical -- px/s'])
    pad, line_h = round(8*scale), round(19*scale)
    graph_h = round(29*scale)
    panel_w = max(round(194*scale), max(cv2.getTextSize(t, font, font_scale, 1)[0][0]
                                      for t in [title]+lines)+2*pad)
    panel_h = 3*line_h+graph_h+3*pad
    if width < panel_w+2*pad or height < panel_h+64:
        return  # Do not truncate labels on unsupported thumbnail-sized frames.
    gap = round(12*scale)
    # Prefer the left side, with a right-side fallback at the picture's edge.
    left = round(zone[0])-gap-panel_w
    if left < pad:
        left = round(zone[2])+gap
    left = max(pad, min(width-panel_w-pad, left))
    top = max(60, min(height-panel_h-pad, round((zone[1]+zone[3]-panel_h)/2)))
    area = preview[top:top+panel_h, left:left+panel_w]
    cv2.addWeighted(area, .35, np.full_like(area, (31, 27, 22)), .65, 0, dst=area)

    def text(line, y, ink):
        cv2.putText(preview, line, (left+pad, y), font, font_scale, ink, 1, cv2.LINE_AA)

    text(title, top+pad+line_h, color)
    gx, gy = left+pad, top+line_h+2*pad
    gw = panel_w-2*pad
    cv2.line(preview, (gx, gy+graph_h//2), (gx+gw, gy+graph_h//2), (100, 100, 100), 1)
    if motion:
        ys = [p[1] for p in motion.points]
        middle = (max(ys)+min(ys))/2
        extent = max(height*.025, max(ys)-min(ys))
        # Left to right is the last 100 ms, not horizontal ball displacement.
        # Vertical scaling is bounded for readability; the labels keep real units.
        points = np.array([(gx+round((t+.1)*10*gw),
                            gy+round(graph_h*(.5+(y-middle)/extent)))
                           for t, y in motion.points], dtype=np.int32)
        cv2.polylines(preview, [points], False, color, max(1, round(2*scale)), cv2.LINE_AA)
        cv2.circle(preview, tuple(points[-1]), max(2, round(3*scale)), color, -1, cv2.LINE_AA)
    for index, line in enumerate(lines):
        text(line, gy+graph_h+(index+1)*line_h, (230, 230, 230))
