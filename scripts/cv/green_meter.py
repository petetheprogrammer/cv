"""Apollo meter tracking and release planning; no direct device access.

The two reference screenshots establish appearance, not timing calibration.
Only the matching GPC receiver may act on feedback, and it must gate every
release on the physical Square button. Detection outlines are drawn only on
the preview copy, after source-pixel measurements and release planning.
"""
from collections import deque
from dataclasses import dataclass
import json
import math
from pathlib import Path
import secrets
import struct
import time

import cv2
import numpy as np

from apollo_cv import ControllerState, Result


# Nominal RGB colors are #16FF16 (HSV hue 60) and #FFFFFF. Captured
# antialiased/compressed edges differ substantially: neither reference cap has
# an exact #16FF16 pixel. Keep measured HSV tolerance plus the shape checks;
# exact RGB equality or a higher white cutoff would shift contact geometry.
GREEN_LOW = (35, 100, 90)
GREEN_HIGH = (92, 255, 255)
WHITE_LOW = (0, 0, 165)
WHITE_HIGH = (179, 80, 255)


@dataclass(frozen=True, slots=True)
class Observation:
    """All coordinates are source pixels; positive gap is before contact."""

    x: int
    y: int
    width: int
    height: int
    tip_y: float
    entry_y: float
    score: float
    target_kind: str = "green_entry"
    bar_bottom_y: float | None = None

    @property
    def gap_px(self):
        return self.tip_y - self.entry_y

    @property
    def center_x(self):
        return self.x + self.width / 2


@dataclass(frozen=True, slots=True)
class Decision:
    active: bool = False
    release: bool = False
    cycle: int = 0
    reason: str = "searching"
    gap_px: float | None = None
    time_to_contact_ms: float | None = None
    remaining_delay_ms: int = 0
    speed_px_per_ms: float | None = None


class MeterDetector:
    """Tracks an upright outlined ribbon, with optional legacy green targeting.

    Bar-top mode independently measures both diagonal borders and the fill's
    bottom notch. Multiple plausible meters never select an arbitrary target.
    A local search follows the previous bar without resizing its source pixels.
    """

    def __init__(self, diagnostics=False, target="green_entry", backend="cpu", model_path="", model_confidence=.45):
        if target not in ("green_entry", "bar_top"):
            raise ValueError("target must be green_entry or bar_top")
        self.previous = None
        self.diagnostics = diagnostics
        self.last_debug = None
        self.target = target
        if backend not in ("auto", "cpu", "cuda"):
            raise ValueError("meter_backend must be auto, cpu or cuda")
        self.backend = backend
        self.model_path = model_path
        self.model_confidence = model_confidence
        self.model = None
        self._model_box = None
        self._model_track_frames = 0
        self._model_checked_ns = 0
        self.cuda = None
        self.last_backend = "cpu"
        self.backend_detail = "CPU search and tracking"
        if model_path:
            if target != 'bar_top' or backend == 'cpu':
                raise ValueError('A meter model requires the full-bar target and CUDA or Auto processing')
            from apollo_cv.meter_model import MeterModel
            self.model = MeterModel(model_path, model_confidence)
            self.backend_detail = f'CUDA meter model {self.model.name}; CPU source-pixel fill measurement'
        elif backend != "cpu" and target == "bar_top":
            try:
                from apollo_cv.meter_cuda import CudaBarRails
                self.cuda = CudaBarRails()
                # Load/compile kernels before a real shot begins. Buffer sizes
                # adjust if capture uses another mode; tiny ROIs stay on CPU.
                self.cuda.warmup((720, 1920, 3))
                self.backend_detail = f"CUDA search on {self.cuda.device_name}; CPU local tracking"
            except Exception as error:
                self.close()
                if backend == "cuda":
                    raise RuntimeError(f"Meter CUDA could not start: {error}. Run tools/setup-meter-cuda.ps1 or choose CPU.") from error
                self.backend_detail = f"CPU fallback (CUDA unavailable: {error})"
        elif backend == "cuda":
            raise ValueError("CUDA processing requires the full-bar target (bar_top)")

    def close(self):
        model, self.model = self.model, None
        if model is not None:
            model.close()
        backend, self.cuda = self.cuda, None
        if backend is not None:
            try:
                backend.close()
            except Exception as error:
                print(f"Green Meter CUDA cleanup: {error}")

    def _global_bar_observations(self, frame):
        # The meter never occupies the top third. Crop discovery before CPU
        # conversion or CUDA transfer; validate candidates in source pixels so
        # a complete head at this boundary is not mistaken for a clipped one.
        search_top = frame.shape[0] // 3
        region = frame[search_top:]
        mask = None
        self.last_backend = "cpu"
        if self.cuda is not None and region.shape[0]*region.shape[1] >= 300_000:
            try:
                mask = self.cuda.bar_rails_mask(region)
                self.last_backend = "cuda"
            except Exception as error:
                if self.backend == "cuda":
                    raise RuntimeError(f"Meter CUDA processing failed: {error}") from error
                self.close()
                self.backend_detail = f"CPU fallback after CUDA failure: {error}"
                print(f"Green Meter: {self.backend_detail}")
        return self._bar_observations(region, mask, source_frame=frame, origin=(0, search_top))

    @staticmethod
    def _green_masks(image):
        hsv = cv2.cvtColor(image, cv2.COLOR_BGR2HSV)
        green = cv2.inRange(hsv, GREEN_LOW, GREEN_HIGH)
        # At contact white can divide a one-row cap into two green lobes.
        # Join only white source pixels bracketed by green within 24 pixels;
        # black gaps and general RGB dilation never create a candidate bridge.
        # Refinement ROIs can be narrower than the closing kernel. Padding
        # retains bracketed white gaps at ROI/frame edges before cropping back.
        padded = cv2.copyMakeBorder(green, 0, 0, 24, 24, cv2.BORDER_CONSTANT, value=0)
        closed = cv2.morphologyEx(padded, cv2.MORPH_CLOSE, np.ones((1, 25), np.uint8),
                                  borderType=cv2.BORDER_CONSTANT, borderValue=0)[:, 24:-24]
        white = cv2.inRange(hsv, WHITE_LOW, WHITE_HIGH)
        bridged = cv2.bitwise_or(green, cv2.bitwise_and(closed, white))
        return green, bridged

    @staticmethod
    def _component_bounds(green, scale=1):
        _, _, stats, _ = cv2.connectedComponentsWithStats(green, connectivity=8)
        stats = stats[1:]
        widths, heights, areas = stats[:, 2], stats[:, 3], stats[:, 4]
        if scale > 1:
            # Conservative discovery bounds account for either pixel parity.
            # Source-resolution refinement supplies all final shape/area tests.
            return stats[(widths >= 3) & (widths <= 36) & (heights >= 1) & (heights <= 43)
                         & (areas >= 2)]
        regular = ((heights >= 4) & (widths >= heights * 0.42)
                   & (widths <= heights * 2.5) & (areas >= 12))
        thin = ((heights >= 1) & (heights <= 7) & (areas >= 3)
                & (areas >= widths * 0.20))
        return stats[(widths >= 5) & (widths <= 70) & (heights <= 84)
                     & (areas >= widths * heights * 0.20) & (regular | thin)]

    @classmethod
    def _green_components(cls, image, offset_x=0, offset_y=0):
        green, bridged = cls._green_masks(image)
        stats = list(cls._component_bounds(green))
        if not np.array_equal(green, bridged):
            # A bridge may restore only a thin cap. The unmodified green mask
            # still supplies its supporting area and outer bounds.
            for item in cls._component_bounds(bridged):
                x, y, width, height, _ = map(int, item)
                if height > 7:
                    continue
                support = green[y:y + height, x:x + width]
                area = cv2.countNonZero(support)
                if (area >= max(3, width * height * 0.20)
                        and np.any(support[:, 0]) and np.any(support[:, -1])):
                    stats.append((x, y, width, height, area))
        candidates = []
        seen = set()
        for x, y, width, height, area in stats:
            key = (int(x), int(y), int(width), int(height))
            if key in seen:
                continue
            seen.add(key)
            candidates.append((int(x + offset_x), int(y + offset_y),
                               int(width), int(height), int(area)))
        return candidates

    @staticmethod
    def _validate(frame, cap):
        x, y, width, height, area = cap
        frame_h, frame_w = frame.shape[:2]
        # Keep neighboring court lines outside the central fill search.
        x0, x1 = max(0, x - 3), min(frame_w, x + width + 3)
        y0, y1 = max(0, y), min(frame_h, y + max(90, width * 15))
        roi = frame[y0:y1, x0:x1]
        hsv = cv2.cvtColor(roi, cv2.COLOR_BGR2HSV)
        white = cv2.inRange(hsv, WHITE_LOW, WHITE_HIGH)
        _, _, stats, _ = cv2.connectedComponentsWithStats(white, connectivity=8)
        matches = []
        for wx, wy, ww, wh, white_area in stats[1:]:
            wx, wy, ww, wh, white_area = map(int, (wx, wy, ww, wh, white_area))
            aligned = abs((wx + x0 + ww / 2) - (x + width / 2))
            # Thin green HUD marks can align with short white text strokes.
            # Require enough vertical fill support to distinguish that case.
            minimum_fill = max(24 if height <= 7 else 12, width * 1.5)
            if (not 2 <= ww <= width * 0.90 + 1 or wh < minimum_fill
                    or wh < ww * 2.5 or wh > width * 15
                    or aligned > max(2.5, width * 0.28)
                    or white_area < ww * wh * 0.43):
                continue
            tip = wy + y0
            entry = y + height - 1
            gap = tip - entry
            if gap < -height or gap > width * 8:
                continue
            if tip + wh < entry + width:
                continue
            # A row supported by at least two pixels rejects isolated bright
            # compression speckles above the actual white fill.
            column = white[wy:wy + wh, wx:wx + ww]
            rows = np.flatnonzero(np.count_nonzero(column, axis=1) >= max(2, ww // 3))
            if len(rows) < wh * 0.55:
                continue
            tip = float(y0 + wy + rows[0])
            density = min(1.0, white_area / (ww * wh))
            score = density * 0.6 + (1 - aligned / max(1, width)) * 0.4
            matches.append(Observation(x, y, width, max(height, tip + wh - y),
                                       tip, float(entry), score))
        return max(matches, key=lambda item: item.score) if matches else None

    @staticmethod
    def _bar_rails(frame, vertical=None):
        """Find narrow uninterrupted neutral-bright side rails, without green."""
        if vertical is None:
            gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
            bright = cv2.inRange(gray, 90, 255)
            vertical = cv2.morphologyEx(bright, cv2.MORPH_OPEN, np.ones((41, 1), np.uint8),
                                        borderType=cv2.BORDER_CONSTANT, borderValue=0)
        contours, _ = cv2.findContours(vertical, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
        bounds = (cv2.boundingRect(contour) for contour in contours)
        return sorted(item for item in bounds if 1 <= item[2] <= 8 and 60 <= item[3] <= 360)[:128]

    @classmethod
    def _neutral_rails(cls, frame):
        """Find gray outline strokes over a colored, transparent interior.

        The actual meter can show the wood court through its body. A gray
        stroke need not be brighter than the court, nor face dark pixels on
        the inside. Neutral color separates this stroke from the wood while
        the full head/fill/notch checks still establish a complete meter.
        """
        hsv = cv2.cvtColor(frame, cv2.COLOR_BGR2HSV)
        neutral = cv2.inRange(hsv, (0, 0, 75), (179, 85, 255))
        vertical = cv2.morphologyEx(neutral, cv2.MORPH_OPEN, np.ones((41, 1), np.uint8),
                                   borderType=cv2.BORDER_CONSTANT, borderValue=0)
        return cls._bar_rails(frame, vertical)

    @staticmethod
    def _gradient_rails(frame):
        """Keep individual outline columns when a court seam joins components.

        Either side of a stroke may provide contrast; a transparent meter can
        cross from dark floor to light floor within a single frame. Short gaps
        are only discovery hints. Head, fill and notch still require pixels.
        """
        if frame.shape[1] < 5:
            return []
        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        neighbor = cv2.min(gray[:, :-4], gray[:, 4:])
        edges = np.zeros(gray.shape, np.uint8)
        edges[:, 2:-2] = cv2.inRange(cv2.subtract(gray[:, 2:-2], neighbor), 20, 255)
        hsv = cv2.cvtColor(frame, cv2.COLOR_BGR2HSV)
        edges = cv2.bitwise_and(edges, cv2.inRange(hsv, (0, 0, 75), (179, 90, 255)))
        # Connected-component bounds can swallow a rail into a touching court
        # line. Runs in each column retain the independently visible strokes.
        rails = set()
        for gap in (11, 21):
            # Retain short-gap runs as well: bridging a wider interruption can
            # join a valid stroke to a separate marking beyond the actual bar.
            joined = cv2.morphologyEx(edges, cv2.MORPH_CLOSE, np.ones((gap, 1), np.uint8),
                                     borderType=cv2.BORDER_CONSTANT, borderValue=0)
            support = cv2.reduce(joined, 0, cv2.REDUCE_SUM, dtype=cv2.CV_32S).ravel()
            columns = np.flatnonzero(support >= 60 * 255)
            if not len(columns):
                continue
            changes = np.diff(np.pad((joined[:, columns] != 0).T, ((0, 0), (1, 1))).astype(np.int8), axis=1)
            xs, starts = np.nonzero(changes == 1)
            _, ends = np.nonzero(changes == -1)
            lengths = ends - starts
            keep = (lengths >= 60) & (lengths <= 360)
            rails.update((int(columns[x]), int(y), 1, int(h)) for x, y, h in zip(xs[keep], starts[keep], lengths[keep]))
        return sorted(rails) if len(rails) <= 512 else []

    @classmethod
    def _contrast_rails(cls, frame):
        """Separate rail edges from bright court pixels touching their outside.

        A rail must have a darker horizontal neighbor. Uniform bright regions
        cannot merge into that edge mask, unlike an absolute brightness mask.
        Discovery only: current head, fill and notch pixels must still validate.
        """
        gray = cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)
        bright = cv2.inRange(gray, 90, 255)
        groups = []
        for direction in (1, -1):
            # Each rail faces the dark interior. The opposite edges of the
            # white fill face outwards and cannot impersonate a rail pair.
            edges = np.zeros(gray.shape, np.uint8)
            if direction == 1:
                edges[:, :-1] = cv2.inRange(cv2.subtract(gray[:, :-1], gray[:, 1:]), 35, 255)
            else:
                edges[:, 1:] = cv2.inRange(cv2.subtract(gray[:, 1:], gray[:, :-1]), 35, 255)
            edges = cv2.bitwise_and(edges, bright)
            bx, by, bw, bh = cv2.boundingRect(edges)
            if bh < 60 or not bw:
                groups.append([])
                continue
            # Everything outside these bounds is zero. Opening only this
            # region is equivalent to a whole-frame zero-bordered opening.
            vertical = cv2.morphologyEx(edges[by:by + bh, bx:bx + bw], cv2.MORPH_OPEN, np.ones((41, 1), np.uint8),
                                       borderType=cv2.BORDER_CONSTANT, borderValue=0)
            rails = []
            for x, y, w, h in cls._bar_rails(frame, vertical):
                x, y = x + bx, y + by
                # Recover the adjoining stroke pixels, rather than treating
                # its single inside edge as the entire rail. Only similar
                # pixels supported along most of the rail may extend it.
                edge_x = x + w - 1 if direction == 1 else x
                rows = slice(y + h // 4, y + h * 3 // 4)
                reference = gray[rows, edge_x].astype(np.int16)
                for _ in range(3):
                    outside = x - 1 if direction == 1 else x + w
                    if not 0 <= outside < gray.shape[1]:
                        break
                    difference = np.abs(gray[rows, outside].astype(np.int16) - reference)
                    if np.count_nonzero(difference <= 20) < len(reference) * 0.85:
                        break
                    if direction == 1:
                        x -= 1
                    w += 1
                rails.append((x, y, w, h))
            groups.append(sorted(set(rails)))
        return groups

    @staticmethod
    def _diagonal_inner(values, guess, columns):
        """Inner edge of a supported diagonal border band, in source pixels."""
        bins = np.arange(int(guess) - 12, int(guess) + 13)
        counts = np.bincount(values - bins[0], minlength=len(bins)) if len(values) and values.min() >= bins[0] else None
        if counts is None:
            counts = np.array([np.count_nonzero(values == value) for value in bins])
        else:
            counts = counts[:len(bins)]
        peak = int(np.argmax(counts))
        if counts[peak] < max(4, columns * 0.65):
            return None
        strong = counts >= max(columns * 0.65, counts[peak] * 0.85)
        low = high = peak
        while low > 0 and strong[low - 1]:
            low -= 1
        while high + 1 < len(bins) and strong[high + 1]:
            high += 1
        # A broad bright triangle/window is not a measured outline stroke.
        if high - low > 5 or low == 0 or high == len(bins) - 1:
            return None
        if high + 1 < len(bins) and counts[high + 1] >= max(2, columns * 0.18):
            high += 1
        return float(bins[high]), min(1.0, float(counts[peak]) / columns)

    @classmethod
    def _validate_bar(cls, frame, left, right):
        measured = cls._measure_bar(frame, left, right, contrast_top=True)
        if measured is None:
            measured = cls._measure_bar(frame, left, right)
        if measured is None:
            measured = cls._measure_bar(frame, left, right, contrast_top=True, dark_interior=False)
        return measured

    @classmethod
    def _measure_bar(cls, frame, left, right, contrast_top=False, dark_interior=True):
        frame_h, frame_w = frame.shape[:2]
        x0, x1 = left[0], right[0] + right[2] - 1
        body_top = min(left[1], right[1])
        side_bottom = max(left[1] + left[3], right[1] + right[3]) - 1
        width = x1 - x0 + 1
        center = (x0 + x1) / 2
        top_search = int(body_top - width * 0.85)
        if top_search <= 0 or side_bottom >= frame_h - 2 or x0 <= 0 or x1 >= frame_w - 1:
            return None  # Unobserved/clipped endpoints are never extrapolated.
        roi = frame[top_search:body_top + 4, x0:x1 + 1]
        hsv = cv2.cvtColor(roi, cv2.COLOR_BGR2HSV)
        neutral = cv2.inRange(hsv, (0, 0, 75), (179, 90, 255))
        if contrast_top:
            # Gray courts can otherwise vote as broad diagonal bands. The
            # inward side of the measured head stroke borders darker pixels.
            # The relative-only fallback also permits a light gray interior.
            # Keep the ordinary path for green-filled/antialiased heads whose
            # contrast is weak; never infer a missing head from old geometry.
            gray_head = cv2.cvtColor(frame[top_search:body_top + 6, x0:x1 + 1], cv2.COLOR_BGR2GRAY)
            supported = cv2.inRange(cv2.subtract(gray_head[:-2], gray_head[2:]), 20, 255)
            if dark_interior:
                supported = cv2.bitwise_and(supported, cv2.inRange(gray_head[2:], 0, 74))
            neutral = cv2.bitwise_and(neutral, supported)
        ys, xs = np.nonzero(neutral)
        xs, ys = xs + x0, ys + top_search
        left_mask = (xs >= x0 + width * 0.12) & (xs <= center - 2)
        right_mask = (xs >= center + 2) & (xs <= x1 - width * 0.12)
        columns = max(1, int(math.floor(center - 2) - math.ceil(x0 + width * 0.12) + 1))
        ldiag = cls._diagonal_inner(xs[left_mask] + ys[left_mask], x0 + body_top, columns)
        rdiag = cls._diagonal_inner(ys[right_mask] - xs[right_mask], body_top - x1, columns)
        if ldiag is None or rdiag is None:
            return None
        # The head must join the observed rail tops. Unrelated court patterns
        # above a missing head can fit diagonal votes but leave this gap.
        junction_limit = max(8, width * 0.25)
        # Use the common shoulder: removing a green cap can shorten one
        # thresholded rail while the other still observes that shoulder.
        if (not -2 <= ldiag[0] - x0 - body_top <= junction_limit
                or not -2 <= rdiag[0] + x1 - body_top <= junction_limit):
            return None
        apex_x = (ldiag[0] - rdiag[0]) / 2
        # A rasterized corner can protrude one pixel past the fitted diagonal
        # band. Stay one source pixel inside its first mathematical interior
        # row so that corner is never counted as an advancing white fill.
        target = float(math.ceil((ldiag[0] + rdiag[0]) / 2) + 2)
        if (abs(apex_x - center) > max(2, width * 0.10)
                or not width * 0.20 <= body_top - target <= width * 0.70):
            return None
        # Rail pixels never enter the fill search. Top is independently
        # measured from the inward edges of both visible diagonal strokes.
        ix0 = left[0] + left[2] + 1
        ix1 = right[0] - 1
        iy0, iy1 = int(target), side_bottom + 1
        if ix1 - ix0 < 4:
            return None
        fill_roi = frame[iy0:iy1, ix0:ix1]
        fill_hsv = cv2.cvtColor(fill_roi, cv2.COLOR_BGR2HSV)
        white = cv2.inRange(fill_hsv, WHITE_LOW, WHITE_HIGH)
        # A full fill can touch the bright top outline. Exclude the measured
        # border before component labeling so this contact never turns the
        # outline itself into a fill tip or changes the component's width.
        columns_x = np.arange(ix0, ix1)
        inner_top = np.maximum(ldiag[0] - columns_x, rdiag[0] + columns_x) + 1
        white[np.arange(iy0, iy1)[:, None] <= inner_top[None, :]] = 0
        _, labels, stats, _ = cv2.connectedComponentsWithStats(white, connectivity=8)
        matches = []
        for label, item in enumerate(stats[1:], 1):
            wx, wy, ww, wh, area = map(int, item)
            # A candidate made from the white fill's own edges truncates that
            # fill at the ROI boundary; it is not an independently seen border.
            if (wx == 0 or wx + ww == white.shape[1]
                    or not max(3, width * 0.25) <= ww <= width * 0.80
                    or wh < max(12, width * 0.65) or wh < ww * 1.1
                    or area < ww * wh * 0.65
                    or abs((ix0 + wx + ww / 2) - center) > max(2, width * 0.12)):
                continue
            component = labels[wy:wy + wh, wx:wx + ww] == label
            occupied = component.any(axis=0)
            if occupied.sum() < ww * 0.85:
                continue
            bottoms = wh - 1 - np.argmax(component[::-1], axis=0)
            mid = center - ix0 - wx
            central = [max(0, min(ww - 1, int(math.floor(mid)))),
                       max(0, min(ww - 1, int(math.ceil(mid))))]
            middle_bottom = int(min(bottoms[central]))
            side_left = float(np.median(bottoms[1:max(2, ww // 4)]))
            side_right = float(np.median(bottoms[min(ww - 2, ww * 3 // 4):ww - 1]))
            # The actual fill has a V-notch at its base. This rejects straight
            # white text strokes/windows and measures a stable central bottom.
            if (not ww * 0.18 <= side_left - middle_bottom <= ww * 0.75
                    or not ww * 0.18 <= side_right - middle_bottom <= ww * 0.75
                    or abs(side_left - side_right) > max(3, ww * 0.20)):
                continue
            bottom = float(iy0 + wy + middle_bottom)
            if (not width * 2.5 <= bottom - target <= width * 10
                    or not width * 0.30 <= side_bottom - bottom <= width * 0.95):
                continue
            # A separate visible neutral notch must continue below the fill;
            # a cropped white column cannot establish a full-bar endpoint.
            notch_y0, notch_y1 = int(bottom + 1), min(frame_h, int(bottom + width * 0.40) + 1)
            notch_x0, notch_x1 = max(0, int(center) - 2), min(frame_w, int(center) + 3)
            notch = frame[notch_y0:notch_y1, notch_x0:notch_x1]
            notch_hsv = cv2.cvtColor(notch, cv2.COLOR_BGR2HSV)
            if cv2.countNonZero(cv2.inRange(notch_hsv, (0, 0, 75), (179, 90, 255))) < 3:
                continue
            tip = float(iy0 + wy)
            score = min(ldiag[1], rdiag[1]) * 0.5 + min(1.0, area / (ww * wh)) * 0.5
            matches.append(Observation(x0, int(target), width, side_bottom - target + 1,
                                       tip, target, score, "bar_top", bottom))
        return max(matches, key=lambda item: item.score) if matches else None

    @classmethod
    def _bar_observations(cls, frame, rail_mask=None, *, source_frame=None, origin=(0, 0)):
        source = frame if source_frame is None else source_frame
        def source_rails(rails):
            return [(x + origin[0], y + origin[1], w, h) for x, y, w, h in rails]
        rails = source_rails(cls._bar_rails(frame, rail_mask))
        found, rail_count, pairs = cls._observations_from_rails(source, rails)
        # Inspect both representations even when one finds a meter. A second
        # meter on a brighter background must still make acquisition ambiguous.
        left_edges, right_edges = cls._contrast_rails(frame)
        found, edge_count, edge_pairs = cls._observations_from_rails(
            source, source_rails(left_edges), source_rails(right_edges), found)
        found, neutral_count, neutral_pairs = cls._observations_from_rails(
            source, source_rails(cls._neutral_rails(frame)), observations=found)
        found, gradient_count, gradient_pairs = cls._observations_from_rails(
            source, source_rails(cls._gradient_rails(frame)), observations=found,
            shared_extent=True, prefer_existing=True)
        if source_frame is not None:
            found = [item for item in found if item.entry_y >= source.shape[0] // 3]
        return (found, rail_count + edge_count + neutral_count + gradient_count,
                pairs + edge_pairs + neutral_pairs + gradient_pairs)

    @classmethod
    def _observations_from_rails(cls, frame, rails, right_rails=None, observations=None,
                                 *, shared_extent=False, prefer_existing=False):
        observations = [] if observations is None else observations
        protected = len(observations) if prefer_existing else 0
        pairs = 0
        for index, left in enumerate(rails):
            for right in rails[index + 1:] if right_rails is None else right_rails:
                separation = right[0] - left[0]
                if separation > 70:
                    break
                if separation < 15:
                    continue
                overlap = min(left[1] + left[3], right[1] + right[3]) - max(left[1], right[1])
                if (overlap < min(left[3], right[3]) * 0.80
                        or abs(left[1] - right[1]) > 10
                        or abs(left[3] - right[3]) > (max(14, separation) if shared_extent else 14)
                        or not 3 <= min(left[3], right[3]) / separation <= 12):
                    continue
                pairs += 1
                if pairs > 64:
                    break
                measured_left, measured_right = left, right
                if shared_extent:
                    # One contrast stroke can continue into a court marking.
                    # Use their shared observed extent, never extend a rail.
                    top = max(left[1], right[1])
                    bottom = min(left[1] + left[3], right[1] + right[3])
                    measured_left = (left[0], top, left[2], bottom - top)
                    measured_right = (right[0], top, right[2], bottom - top)
                found = cls._validate_bar(frame, measured_left, measured_right)
                if found is not None:
                    duplicate = next((i for i, prior in enumerate(observations)
                                      if abs(found.center_x - prior.center_x) <= max(3, min(found.width, prior.width) * 0.15)
                                      and abs(found.entry_y - prior.entry_y) <= max(3, max(found.width, prior.width) * 0.20)
                                      and abs(found.bar_bottom_y - prior.bar_bottom_y) <= max(3, max(found.width, prior.width) * 0.20)), None)
                    if duplicate is None:
                        observations.append(found)
                    elif duplicate >= protected:
                        prior = observations[duplicate]
                        # Gradient columns can include the outline's shadow
                        # edges. Prefer the widest validated pair for the same
                        # meter, while preserving earlier discovery results.
                        better = ((found.width, found.score) > (prior.width, prior.score)
                                  if prefer_existing else found.score > prior.score)
                        if better:
                            observations[duplicate] = found
            if pairs > 64:
                break
        return observations, len(rails) + (len(right_rails) if right_rails is not None else 0), pairs

    def _detect_bar(self, frame):
        if self.model is not None:
            return self._detect_model_bar(frame)
        previous = self.previous
        search_top = frame.shape[0] // 3
        observations, rail_count, pair_count = [], 0, 0
        search = "global"
        self.last_backend = "cpu"
        if previous is not None and previous.target_kind == "bar_top":
            pad = max(35, previous.width * 2)
            x0, y0 = max(0, previous.x - pad), max(search_top, previous.y - previous.width)
            x1 = min(frame.shape[1], previous.x + previous.width + pad)
            y1 = min(frame.shape[0], previous.y + int(previous.height) + previous.width)
            if x1 > x0 and y1 > y0:
                observations, rail_count, pair_count = self._bar_observations(
                    frame[y0:y1, x0:x1], source_frame=frame, origin=(x0, y0))
            search = "local"
        if not observations:
            observations, rail_count, pair_count = self._global_bar_observations(frame)
            search = "global"
        validated_count = len(observations)
        if previous is not None:
            observations = [item for item in observations
                            if abs(item.center_x - previous.center_x) <= max(65, previous.width * 5)
                            and abs(item.y - previous.y) <= max(55, previous.width * 4)
                            and 0.55 <= item.width / previous.width <= 1.8]
        best = observations[0] if len(observations) == 1 else None
        if self.diagnostics:
            self.last_debug = {"search": search, "target": "bar_top", "backend": self.last_backend,
                               "search_top_y": search_top,
                               "backend_requested": self.backend, "rail_candidates": rail_count,
                               "outline_pairs": pair_count, "green_candidates": 0,
                               "validated_candidates": validated_count,
                               "associated_candidates": len(observations), "caps": []}
        self.previous = best
        return best

    def _detect_model_bar(self, frame):
        from apollo_cv.meter_model import measure_meter
        previous = self.previous
        now=time.perf_counter_ns()
        tracking=(previous is not None and self._model_box is not None
                  and self._model_track_frames<5 and now-self._model_checked_ns<75_000_000)
        tracked_measurement=measure_meter(frame,self._model_box) if tracking else None
        if tracked_measurement is not None:
            boxes=[(self._model_box,previous.score)]
            self._model_track_frames+=1
            model_ms=0.
        else:
            boxes = self.model.detect(frame)
            self._model_checked_ns=now
            self._model_track_frames=0
            self._model_box=None
            model_ms=self.model.last_ms
        self.last_backend = 'cuda_model'
        best = None
        method = 'unmeasured'
        # Never choose an arbitrary meter when the model sees multiple bars.
        if len(boxes) == 1:
            box, confidence = boxes[0]
            measured = tracked_measurement if tracked_measurement is not None else measure_meter(frame, box)
            if measured is not None:
                measured.pop('fit_score')
                measured['score'] = min(measured['score'], confidence)
                best = Observation(**measured, target_kind='bar_top')
                method = 'guided_pixels'
            else:
                x0,y0,x1,y1=map(int,box);pad=max(25,x1-x0)
                x0,y0=max(0,x0-pad),max(frame.shape[0]//3,y0-pad)
                x1,y1=min(frame.shape[1],x1+pad),min(frame.shape[0],y1+pad)
                observations,_,_=self._bar_observations(frame[y0:y1,x0:x1],source_frame=frame,origin=(x0,y0))
                observations=[o for o in observations if box[0]<=o.center_x<=box[2] and abs(o.entry_y-box[1])<=box[2]-box[0]]
                if len(observations)==1:
                    best=observations[0];method='outlined_pixels'
        if best is not None and previous is not None:
            if (abs(best.center_x-previous.center_x)>max(65,previous.width*5)
                    or abs(best.y-previous.y)>max(55,previous.width*4)
                    or not .55<=best.width/previous.width<=1.8):
                best=None
        if best is not None:
            box=np.array(boxes[0][0],dtype=float).copy()
            if tracked_measurement is not None:
                box[[0,2]]+=best.center_x-previous.center_x
                box[[1,3]]+=best.y-previous.y
            self._model_box=box
        else:
            self._model_box=None
        if self.diagnostics:
            self.last_debug={'search':'model_tracking' if tracked_measurement is not None else 'model','target':'bar_top','backend':self.last_backend,
                'backend_requested':self.backend,'model_candidates':len(boxes),'model_ms':model_ms,
                'measurement':method,'validated_candidates':int(best is not None),'associated_candidates':int(best is not None),'caps':[]}
        self.previous=best
        return best

    def detect(self, frame):
        if self.target == "bar_top":
            return self._detect_bar(frame)
        frame_h, frame_w = frame.shape[:2]
        candidates = []
        previous = self.previous
        search_mode = "local" if previous is not None else "global"
        if previous is not None:
            pad_x = max(42, previous.width * 4)
            pad_y = max(38, previous.width * 3)
            x0 = max(0, previous.x - pad_x)
            y0 = max(0, previous.y - pad_y)
            x1 = min(frame_w, previous.x + previous.width + pad_x)
            y1 = min(frame_h, previous.y + int(previous.height) + pad_y)
            candidates = self._green_components(frame[y0:y1, x0:x1], x0, y0)
        if not candidates:
            search_mode = "global"
            # Pool a source-resolution mask, not RGB pixels: nearest-neighbor
            # RGB sampling can erase a one-row cap on every other source row.
            scale = 2 if frame_w >= 640 and frame_h >= 360 else 1
            if scale > 1:
                hsv = cv2.cvtColor(frame, cv2.COLOR_BGR2HSV)
                green = cv2.inRange(hsv, GREEN_LOW, GREEN_HIGH)
                # Anchor (0,0) takes the maximum of each source 2x2 block.
                # Zero borders and ceil-shaped slicing retain odd final rows.
                pooled = cv2.dilate(green, np.ones((2, 2), np.uint8), anchor=(0, 0),
                                    borderType=cv2.BORDER_CONSTANT, borderValue=0)[::2, ::2]
                coarse = list(self._component_bounds(pooled, scale=2))
                # Cheap secondary seeds retain split thin caps without doing
                # white/bridge work across the full frame. Grouping here is
                # only a search hint; source ROI validation must prove the gap
                # is white and derive final geometry from source green pixels.
                padded = cv2.copyMakeBorder(pooled, 0, 0, 12, 12, cv2.BORDER_CONSTANT, value=0)
                grouped = cv2.morphologyEx(padded, cv2.MORPH_CLOSE, np.ones((1, 13), np.uint8),
                                           borderType=cv2.BORDER_CONSTANT, borderValue=0)[:, 12:-12]
                if not np.array_equal(pooled, grouped):
                    coarse.extend(item for item in self._component_bounds(grouped, scale=2)
                                  if item[3] <= 4)
                # Ordinary caps survive even if an unrelated white bridge
                # makes a separate discovery component oversized.
                coarse = list({tuple(map(int, item[:4])): tuple(map(int, item))
                               for item in coarse}.values())
            else:
                coarse = self._green_components(frame)
            for x, y, width, height, area in coarse[:64]:
                if scale == 1:
                    candidates.append((x, y, width, height, area))
                    continue
                x0, y0 = max(0, x * scale - 4), max(0, y * scale - 4)
                x1 = min(frame_w, (x + width) * scale + 4)
                y1 = min(frame_h, (y + height) * scale + 4)
                candidates.extend(self._green_components(frame[y0:y1, x0:x1], x0, y0))
        observations = []
        for candidate in list(dict.fromkeys(candidates))[:64]:
            match = self._validate(frame, candidate)
            if match is not None:
                observations.append(match)
        validated_count = len(observations)
        if previous is not None:
            observations = [item for item in observations
                            if abs(item.center_x - previous.center_x) <= max(65, previous.width * 5)
                            and abs(item.y - previous.y) <= max(55, previous.width * 4)
                            and 0.55 <= item.width / previous.width <= 1.8]
        # Do not arbitrarily choose a player when two plausible meters exist.
        best = observations[0] if len(observations) == 1 else None
        if self.diagnostics:
            self.last_debug = {"search": search_mode, "green_candidates": len(candidates),
                               "validated_candidates": validated_count,
                               "associated_candidates": len(observations),
                               "caps": [list(item) for item in candidates[:12]]}
        self.previous = best
        return best


class ReleasePlanner:
    """One release per visible meter cycle, with a bounded timing adjustment.

    Full-bar mode forecasts contact for positive, zero and negative offsets.
    The legacy green mode waits for observed contact at nonnegative offsets.
    No advancing fill means no release.
    Missing, ambiguous, backward, or stale observations cancel a pending release.
    """

    def __init__(self, delay_ms=0):
        self.delay_ms = self._validated_delay(delay_ms)
        self.pending_delay_ms = None
        # A time window, not five frames, retains enough travel to arm at
        # 120 fps. Fits still favor recent motion; legacy green mode uses five.
        self.history = deque(maxlen=24)
        self.cycle = 0
        self.last_time = None
        self.last_sequence = None
        self.last_seen = None
        self.last_observation = None
        self.missing_since = None
        self.released = False
        self.armed = False
        self.contact_time = None
        self.deadline = None
        self.precontact_seen = False

    @staticmethod
    def _validated_delay(delay_ms):
        delay = float(delay_ms)
        if not math.isfinite(delay) or not -350 <= delay <= 250:
            raise ValueError("delay_ms must be a finite number from -350 to 250")
        return delay

    def update_delay(self, delay_ms):
        """Keep an acquired shot's timing stable; latest change wins next cycle."""
        delay = self._validated_delay(delay_ms)
        if self.cycle == 0 or self.missing_since is not None:
            self.delay_ms = delay
            self.pending_delay_ms = None
        else:
            self.pending_delay_ms = delay

    def reset_tracking(self):
        """Cancel the old hold without resetting sender/frame identity or timing."""
        self.history.clear()
        self.released = self.armed = self.precontact_seen = False
        self.contact_time = self.deadline = self.last_observation = None
        # The next valid observation creates a fresh cycle and applies pending
        # live timing, even if a release/repress occurred between video frames.
        self.missing_since = self.last_time if self.last_time is not None else 0

    def _new_cycle(self):
        if self.pending_delay_ms is not None:
            self.delay_ms = self.pending_delay_ms
            self.pending_delay_ms = None
        self.cycle = (self.cycle + 1) & 0xFFFF or 1
        self.history.clear()
        self.released = False
        self.armed = False
        self.contact_time = None
        self.deadline = None
        self.precontact_seen = False
        self.last_observation = None

    def _motion(self, now, span, full_bar):
        """Fit recent relative fill. GPU dispatch would cost more than this fit."""
        points = list(self.history)
        points = ([point for point in points if now-point[0] <= 80.001]
                  if full_bar else points[-5:])
        if len(points) < 3 or points[-1][0]-points[0][0] < 24:
            return 0.0, False, None
        times = np.array([point[0]-now for point in points], dtype=np.float64)
        gaps = np.array([point[1]*span for point in points], dtype=np.float64)
        centered = times-times.mean()
        speed = -float(np.dot(centered, gaps-gaps.mean()) / np.dot(centered, centered))
        residual = gaps-(gaps.mean()-speed*centered)
        tolerance = max(1.8, abs(gaps[0]-gaps[-1])*0.23)
        linear_error = float(np.max(np.abs(residual)))
        consistent = linear_error <= tolerance
        contact = max(0.0, gaps[-1]/speed) if speed > 0.015 else None
        # Only use acceleration when sustained curvature is visibly stronger
        # than pixel quantization and improves the fit. Uncertain curvature
        # retains the linear estimate; a credible predicted stall cancels it.
        # Integer tip/endpoints can make a quadratic fit look statistically
        # better even when linear motion already explains every sample within
        # one pixel. Extrapolating that tiny curvature can invent a future
        # stall and cancel a valid release. Require observable nonlinearity.
        if (full_bar and len(points) >= 5 and times[-1]-times[0] >= 48
                and linear_error > 1.0):
            design = np.column_stack((np.ones(len(times)), times/100, (times/100)**2))
            coefficients = np.linalg.lstsq(design, gaps, rcond=None)[0]
            quadratic_residual = gaps-design@coefficients
            velocity = -float(coefficients[1])/100
            acceleration = -2*float(coefficients[2])/10000
            curvature = abs(acceleration)*times[0]**2/2
            linear_sse = float(np.dot(residual, residual))
            quadratic_sse = float(np.dot(quadratic_residual, quadratic_residual))
            # A relative percentage alone rewards fitting quantization noise.
            # Demand at least half a source pixel of RMS improvement as well.
            improved = (quadratic_sse < linear_sse*0.45
                        and math.sqrt(linear_sse/len(points))
                        - math.sqrt(quadratic_sse/len(points)) >= 0.5)
            if (curvature >= max(2.0, abs(gaps[0]-gaps[-1])*0.08) and improved
                    and float(np.max(np.abs(quadratic_residual))) <= tolerance
                    and 0.015 <= velocity <= 4.0
                    and 0.015 <= velocity+acceleration*times[0] <= 4.0):
                discriminant = velocity*velocity+2*acceleration*max(0.0, gaps[-1])
                if discriminant <= 0:
                    return velocity, False, None
                future_velocity = math.sqrt(discriminant)
                estimate = 2*max(0.0, gaps[-1])/(velocity+future_velocity)
                if future_velocity <= 4.0 and estimate <= 250:
                    speed, consistent, contact = velocity, True, estimate
        return speed, consistent, contact

    def update(self, observation, timestamp_ms, sequence):
        now = float(timestamp_ms)
        if not math.isfinite(now):
            raise ValueError("capture timestamp must be finite")
        # Duplicate source timestamps are possible with Windows' uptime clock.
        # They do not add a velocity sample or initiate a delayed release.
        if self.last_sequence is not None and sequence <= self.last_sequence:
            return Decision(cycle=self.cycle, reason="out-of-order frame")
        self.last_sequence = sequence
        if self.last_time is not None and now < self.last_time:
            self._new_cycle()
            self.last_seen = None
            self.missing_since = now
        elif self.last_time is not None and now - self.last_time >= 75:
            # The paired receiver retires the shot when its heartbeat expires.
            # Reusing that identifier after a capture gap could never re-arm it.
            self._new_cycle()
        self.last_time = now
        if observation is None:
            if self.missing_since is None:
                self.missing_since = now
            self.history.clear()
            self.armed = False
            self.contact_time = None
            self.deadline = None
            self.precontact_seen = False
            return Decision(cycle=self.cycle, reason="meter not visible")
        if self.cycle == 0 or self.missing_since is not None:
            self._new_cycle()
        elif self.last_observation is not None:
            prior = self.last_observation
            if (observation.target_kind != prior.target_kind
                    or abs(observation.center_x - prior.center_x) > max(65, prior.width * 5)
                    or abs(observation.y - prior.y) > max(55, prior.width * 4)
                    or not 0.55 <= observation.width / prior.width <= 1.8):
                self._new_cycle()
        self.missing_since = None
        self.last_seen = now
        self.last_observation = observation
        gap = observation.gap_px
        # Full-bar observations include both independently measured endpoints.
        # Fit fractional remaining fill, then convert the slope to source px/ms.
        # Camera zoom must not turn a stationary percentage into apparent fill.
        span = 1.0
        if observation.target_kind == "bar_top":
            span = (observation.bar_bottom_y - observation.entry_y
                    if observation.bar_bottom_y is not None else 0.0)
        if not math.isfinite(span) or span <= 0:
            self.reset_tracking()
            return Decision(cycle=self.cycle, reason="bar endpoints unavailable")
        history_gap = gap / span
        if observation.target_kind == "bar_top" and self.deadline is not None and self.deadline <= now:
            self.released = True
        if self.released:
            return Decision(True, True, self.cycle, "release scheduled", gap,
                            remaining_delay_ms=0)
        if self.history and gap > self.history[-1][1] * span + max(4, observation.width * 0.35):
            had_deadline = self.deadline is not None
            self._new_cycle()
            if had_deadline:
                self.missing_since = now
                return Decision(cycle=self.cycle, reason="fill reversed; timer cancelled")
        if not self.history or now > self.history[-1][0]:
            self.history.append((now, history_gap))
        while self.history and now - self.history[0][0] > 160:
            self.history.popleft()
        if gap >= max(3, observation.width * 0.15):
            self.precontact_seen = True
        full_bar = observation.target_kind == "bar_top"
        speed, consistent, time_to_contact = self._motion(now, span, full_bar)
        if len(self.history) >= 3 and self.history[-1][0] - self.history[0][0] >= 24:
            travel_history = list(self.history) if full_bar else list(self.history)[-5:]
            travel = (travel_history[0][1]-travel_history[-1][1])*span
            # Require real initial travel so pixel jitter on a stationary fill
            # cannot arm a shot. Once armed, small per-window movement is valid.
            if (self.precontact_seen and consistent and 0.015 <= speed <= 4.0
                    and (self.armed or travel > max(4.0, observation.width * 0.18))):
                self.armed = True
            elif self.deadline is not None and self.contact_time is None and now < self.deadline:
                # A prediction is no longer valid when the fill reverses or
                # stalls before contact. Explicit neutral cancels the GPC timer.
                self._new_cycle()
                self.missing_since = now
                return Decision(cycle=self.cycle, reason="prediction invalidated")
        if full_bar and self.armed and self.contact_time is None and gap > 0:
            # A five/eight-frame average can still look positive after the fill
            # stops. Fresh contradictory movement must cancel a pending timer.
            recent = list(self.history)
            start = len(recent)-2
            while start > 0 and now-recent[start][0] < 24:
                start -= 1
            recent = recent[max(0, start):]
            reversed_now = (len(recent) >= 2 and
                            (recent[-1][1]-recent[-2][1])*span > max(0.8, observation.width*0.04))
            stalled_now = (len(recent) >= 2 and recent[-1][0]-recent[0][0] >= 24 and
                           (recent[0][1]-recent[-1][1])*span <= max(1.0, observation.width*0.025))
            if reversed_now or stalled_now or not consistent or not 0.015 <= speed <= 4.0:
                self._new_cycle()
                self.missing_since = now
                return Decision(cycle=self.cycle, reason="fill stalled or reversed; timer cancelled")
        if not self.armed:
            return Decision(True, False, self.cycle, "waiting for rising fill", gap)
        if gap <= 0 and self.contact_time is None:
            # A forecast can place contact between source frames; do not add
            # another frame's delay when contact is first visible afterward.
            self.contact_time = (min(now, self.deadline-self.delay_ms)
                                 if full_bar and self.deadline is not None else now)
        if full_bar:
            if self.deadline is not None and self.deadline <= now:
                # The receiver may already have executed this countdown.
                # A later estimate cannot turn that release into a new press.
                self.released = True
            elif self.contact_time is not None:
                # Once contact is seen, a positive wait is anchored there.
                self.deadline = self.contact_time+max(0.0, self.delay_ms)
            elif time_to_contact is not None and consistent:
                remaining = time_to_contact+self.delay_ms
                # Forecast for every timing sign, including zero. Future
                # observations can revise this in either direction until due.
                self.deadline = now+max(0.0, remaining) if remaining <= 80 else None
        elif self.deadline is None:
            if self.delay_ms >= 0 and self.contact_time is not None:
                self.deadline = self.contact_time + self.delay_ms
            elif self.delay_ms < 0 and speed > 0.015:
                remaining = time_to_contact + self.delay_ms
                if remaining <= 80:
                    self.deadline = now + max(0, remaining)
        if (not full_bar and self.delay_ms < 0 and self.deadline is not None and now < self.deadline
                and gap > 0 and speed > 0.015):
            # A rising fill can accelerate. Refresh its early forecast while
            # the timer is pending, but never keep postponing an accepted target.
            self.deadline = min(self.deadline, now + max(0, time_to_contact + self.delay_ms))
        if self.deadline is not None:
            remaining = max(0, math.ceil(self.deadline - now))
            self.released = remaining == 0
            return Decision(True, True, self.cycle, "release scheduled", gap,
                            time_to_contact, remaining, speed)
        return Decision(True, False, self.cycle, "tracking", gap, time_to_contact,
                        speed_px_per_ms=speed)


_detector = MeterDetector(target="bar_top")
_planner = ReleasePlanner()
last_decision = Decision()
_session_id = secrets.randbits(32) or 1
_initial_heartbeat = True
_trace = None
_press_generation = None
# OpenCV otherwise uses all logical processors on this PC. Keep the remaining
# CPU image work bounded while this script owns the worker, including preview
# conversion, and restore the worker's prior setting when the script closes.
_OPENCV_THREADS = 2
_previous_opencv_threads = None


class BoundedTrace:
    """Explicit, temporary diagnostics. Never enabled by normal script settings."""

    def __init__(self, settings):
        path = Path(settings["trace_path"])
        seconds = float(settings.get("trace_seconds", 90))
        limit = settings.get("trace_maxframes", 7200)
        if (not math.isfinite(seconds) or not 1 <= seconds <= 120
                or isinstance(limit, bool) or not isinstance(limit, int) or not 1 <= limit <= 7200):
            raise ValueError("trace_seconds must be 1..120 and trace_maxframes an integer 1..7200")
        if not path.is_absolute() or path.suffix.lower() != ".jsonl" or not path.parent.is_dir():
            raise ValueError("trace_path must be a new absolute .jsonl path in an existing directory")
        images = settings.get("trace_images", False)
        if not isinstance(images, bool):
            raise ValueError("trace_images must be true or false")
        self.shots_only = settings.get("trace_shots_only", False)
        if not isinstance(self.shots_only, bool):
            raise ValueError("trace_shots_only must be true or false")
        self.image_directory = path.with_name(path.stem + "-frames") if images else None
        if self.image_directory is not None and self.image_directory.exists():
            raise FileExistsError("Trace image directory already exists; choose a fresh trace_path")
        self.file = path.open("x", encoding="utf-8", buffering=65536)
        try:
            if self.image_directory is not None:
                self.image_directory.mkdir()
        except Exception:
            self.file.close()
            raise
        self.started_ns = time.perf_counter_ns()
        self.duration_ns = int(seconds * 1_000_000_000)
        self.frame_limit = limit
        self.frames = self.rows = self.bytes = self.images = 0
        self.last_key = None
        self.last_baseline_ns = self.last_image_ns = 0
        self.closed = False
        self._write({"event": "trace_started", "schema": 1, "started_ns": self.started_ns,
                     "seconds": seconds, "frame_limit": limit, "image_limit": 12 if images else 0,
                     "target": settings.get("target", "bar_top"),
                     "delay_ms": float(settings.get("delay_ms", 0))})
        self.file.flush()

    def _write(self, record):
        line = json.dumps(record, separators=(",", ":"), allow_nan=False) + "\n"
        self.file.write(line)
        self.bytes += len(line.encode("utf-8"))
        self.rows += 1
        if self.rows % 10 == 0:
            self.file.flush()

    def record(self, frame, context, observation, decision, feedback, detector, processing_ms,
               effective_delay_ms, pending_delay_ms):
        if self.closed:
            return
        now = time.perf_counter_ns()
        if now - self.started_ns >= self.duration_ns or self.frames >= self.frame_limit or self.bytes >= 8 * 1024 * 1024:
            self.close("limit reached")
            return
        self.frames += 1
        key = (decision.active, decision.release, decision.cycle, decision.reason,
               effective_delay_ms, pending_delay_ms)
        transition = key != self.last_key
        baseline = now - self.last_baseline_ns >= 1_000_000_000
        controller = getattr(context, "controller", ControllerState())
        shot_image = (self.shots_only and controller.fresh and controller.square_held
                      and now - self.last_image_ns >= 500_000_000)
        self.last_key = key
        if not (decision.active or transition or baseline or shot_image):
            return
        if baseline:
            self.last_baseline_ns = now
        observed = (None if observation is None else {
            "x": observation.x, "y": observation.y, "width": observation.width,
            "height": observation.height, "tip_y": observation.tip_y,
            "entry_y": observation.entry_y, "gap_px": observation.gap_px, "score": observation.score,
            "target_kind": observation.target_kind, "bar_bottom_y": observation.bar_bottom_y})
        record = {"event": "frame", "sequence": context.sequence, "captured_ms": context.captured_ms,
                  "captured_ns": getattr(context, "captured_ns", 0), "logged_ns": now,
                  "observation": observed, "detector": detector.last_debug,
                  "decision": {"active": decision.active, "release": decision.release,
                               "cycle": decision.cycle, "reason": decision.reason,
                               "gap_px": decision.gap_px, "time_to_contact_ms": decision.time_to_contact_ms,
                               "speed_px_per_ms": decision.speed_px_per_ms,
                               "remaining_delay_ms": decision.remaining_delay_ms},
                  "feedback_flags": feedback[5], "feedback_hex": feedback.hex(),
                  "effective_delay_ms": effective_delay_ms, "pending_delay_ms": pending_delay_ms,
                  "processing_before_trace_ms": processing_ms}
        record["controller"] = {"sequence": controller.sequence, "received_ns": controller.received_ns,
                                "press_ns": controller.press_ns, "press_generation": controller.press_generation,
                                "connected": controller.connected, "fresh": controller.fresh,
                                "square_held": controller.square_held}
        image_due = shot_image if self.shots_only else transition or now - self.last_image_ns >= 8_000_000_000
        if self.image_directory is not None and self.images < 12 and image_due:
            okay, encoded = cv2.imencode(".jpg", frame, [cv2.IMWRITE_JPEG_QUALITY, 80])
            if okay and encoded.nbytes <= 2 * 1024 * 1024:
                filename = f"frame-{context.sequence:08d}.jpg"
                with (self.image_directory / filename).open("xb") as output:
                    output.write(encoded.tobytes())
                record["image"] = filename
                self.images += 1
                self.last_image_ns = now
        self._write(record)

    def close(self, reason="script closed"):
        if self.closed:
            return
        self.closed = True
        try:
            self._write({"event": "trace_stopped", "reason": reason, "processed_frames": self.frames,
                         "logged_rows": self.rows, "images": self.images})
        finally:
            self.file.close()


def encode_feedback(decision, session_id, sequence, ttl_ms=75):
    """APMG v1, 24 bytes, big endian; implemented by the paired GPC receiver."""
    if not 1 <= session_id <= 0xFFFFFFFF or not 1 <= sequence <= 0xFFFFFFFF:
        raise ValueError("feedback session and sequence must be nonzero uint32")
    if not 1 <= ttl_ms <= 150:
        raise ValueError("feedback TTL must be between 1 and 150 ms")
    flags = (1 if decision.active else 0) | (2 if decision.active and decision.release else 0)
    shot = decision.cycle if decision.active else 0
    delay = decision.remaining_delay_ms if decision.active and decision.release else 0
    if (decision.active and not 1 <= shot <= 0xFFFF) or not 0 <= delay <= 1000:
        raise ValueError("invalid shot identifier or remaining delay")
    packet = struct.pack(">4sBBHIIHHH", b"APMG", 1, flags, 24, session_id, sequence,
                         shot, delay, ttl_ms)
    return packet + struct.pack(">H", sum(packet) & 0xFFFF)


def configure(settings):
    global _detector, _planner, last_decision, _session_id, _initial_heartbeat, _trace, _press_generation
    global _previous_opencv_threads
    target = settings.get("target", "bar_top")
    if target not in ("bar_top", "green_entry"):
        raise ValueError("target must be bar_top or green_entry")
    close()
    _previous_opencv_threads = cv2.getNumThreads()
    try:
        cv2.setNumThreads(_OPENCV_THREADS)
        _planner = ReleasePlanner(settings.get("delay_ms", 0))
        _trace = BoundedTrace(settings) if settings.get("trace_path") else None
        _detector = MeterDetector(diagnostics=_trace is not None, target=target,
                                  backend=settings.get("meter_backend", "auto"),
                                  model_path=settings.get('meter_model',''),
                                  model_confidence=settings.get('meter_confidence',.45))
    except Exception:
        # The host cannot call close() on a script whose configure() failed.
        close()
        raise
    print(f"Green Meter: {_detector.backend_detail}; OpenCV CPU threads: {cv2.getNumThreads()}; "
          f"target {target}; predictive release with signed timing")
    last_decision = Decision()
    _session_id = secrets.randbits(32) or 1
    _initial_heartbeat = True
    _press_generation = None


def update_settings(settings):
    """Apply live timing without restarting tracking, the sender session or CV."""
    if settings.get("target", _detector.target) != _detector.target or settings.get("meter_backend", _detector.backend) != _detector.backend:
        raise ValueError("Stop vision before changing meter target or processing backend")
    if (settings.get('meter_model',_detector.model_path)!=_detector.model_path
            or settings.get('meter_confidence',_detector.model_confidence)!=_detector.model_confidence):
        raise ValueError('Stop vision before changing the meter model or model confidence')
    _planner.update_delay(settings.get("delay_ms", 0))


def _draw_detection(preview, observation):
    """Mark only this frame's validated meter, without altering detector input."""
    if observation is None:
        return
    height, width = preview.shape[:2]
    left = max(0, observation.x - 4)
    right = min(width - 1, observation.x + observation.width + 3)
    top = max(0, int(math.floor(observation.y)) - 4)
    bottom = min(height - 1, int(math.ceil(observation.y + observation.height)) + 3)
    target = max(0, min(height - 1, round(observation.entry_y)))
    # Cyan identifies a detected meter; green marks the measured target. It
    # does not claim that the game registered a successful green release.
    cv2.rectangle(preview, (left, top), (right, bottom), (255, 255, 0), 2, cv2.LINE_AA)
    cv2.line(preview, (left, target), (right, target), (22, 255, 22), 2, cv2.LINE_AA)


def process(frame, context):
    global last_decision, _initial_heartbeat, _trace, _press_generation
    processing_started_ns = time.perf_counter_ns() if _trace is not None else 0
    captured_ns = getattr(context, "captured_ns", None)
    timestamp_ms = captured_ns / 1_000_000 if captured_ns else context.captured_ms
    controller = getattr(context, "controller", ControllerState())
    age_ns = time.perf_counter_ns() - controller.received_ns
    held = (controller.connected and controller.fresh and controller.square_held
            and controller.press_generation > 0 and controller.press_ns > 0
            and -1_000_000 <= age_ns < 75_000_000
            and captured_ns and captured_ns >= controller.press_ns)
    observation = None
    if held:
        if _press_generation != controller.press_generation:
            _detector.previous = None
            _planner.reset_tracking()
            _press_generation = controller.press_generation
        observation = _detector.detect(frame)
        last_decision = _planner.update(observation, timestamp_ms, context.sequence)
    else:
        _detector.previous = None
        _press_generation = None
        if _detector.diagnostics:
            _detector.last_debug = {"search": "idle", "green_candidates": 0,
                                    "validated_candidates": 0, "associated_candidates": 0, "caps": []}
        _planner.update(None, timestamp_ms, context.sequence)
        last_decision = Decision(cycle=_planner.cycle, reason="waiting for physical Square")
    # Keep source detail; the worker applies the shared 1080p display bound.
    preview = frame.copy()
    _draw_detection(preview, observation)
    decision = Decision() if _initial_heartbeat else last_decision
    _initial_heartbeat = False
    feedback = encode_feedback(decision, _session_id, context.sequence)
    if _trace is not None:
        try:
            elapsed_ms = (time.perf_counter_ns() - processing_started_ns) / 1_000_000
            _trace.record(frame, context, observation, last_decision, feedback, _detector, elapsed_ms,
                          _planner.delay_ms, _planner.pending_delay_ms)
            if _trace.closed:
                _trace = None
                _detector.diagnostics = False
        except OSError as error:
            print(f"Meter trace stopped after a file error: {error}")
            try:
                _trace.close("file error")
            except OSError:
                pass
            _trace = None
            _detector.diagnostics = False
    return Result(preview=preview, feedback=feedback)


def close():
    global _trace, _previous_opencv_threads
    trace, _trace = _trace, None
    try:
        if trace is not None:
            try:
                trace.close()
            except OSError:
                pass
    finally:
        try:
            _detector.diagnostics = False
            _detector.close()
        finally:
            previous, _previous_opencv_threads = _previous_opencv_threads, None
            if previous is not None:
                cv2.setNumThreads(previous)
