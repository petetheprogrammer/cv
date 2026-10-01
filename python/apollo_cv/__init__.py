"""Apollo CV API 1: trusted local Python scripts, outside the desktop process."""
from dataclasses import dataclass
from typing import Any, Mapping

API_VERSION = 1
MAX_FEEDBACK_BYTES = 255


@dataclass(frozen=True, slots=True)
class ControllerState:
    """Physical Titan input sampled for this frame, independent of output.

    received_ns and press_ns use perf_counter_ns/QPC. press_ns marks the native
    monitor first observing a Square rise, not its exact physical/console time.
    Fresh input expires after
    75 ms; square_held is false when stale or disconnected. press_generation
    preserves observed release/repress transitions across latest-only delivery.
    """

    sequence: int = 0
    received_ns: int = 0
    press_ns: int = 0
    press_generation: int = 0
    connected: bool = False
    fresh: bool = False
    square_held: bool = False


@dataclass(frozen=True, slots=True)
class Context:
    """Driver-return arrival times, never exposure or HDMI presentation time.

    captured_ms is the original Windows uptime clock. captured_ns is the
    system-wide performance-counter clock (Python 3.11+ on Windows), or zero
    for older callers. The two clocks must not be subtracted from each other.
    settings is the immutable snapshot applied before this frame. Live updates
    replace the snapshot; settings retained from an earlier frame never change.
    """

    sequence: int
    captured_ms: int
    settings: Mapping[str, Any]
    captured_ns: int = 0
    controller: ControllerState = ControllerState()
    # Display cadence is independent of vision. Scripts can skip drawing when
    # false, but must still process the frame and return timely feedback.
    preview_requested: bool = True


@dataclass(frozen=True, slots=True)
class Result:
    """Optional BGR uint8 preview and opaque feedback; no device I/O is performed.

    Returning feedback alone does not enable hardware output. Apollo routes
    matching profiles' validated APMG (meter) or APAI (aim) packets only after
    explicit enablement and receiver checks. Return None for no feedback.
    """

    preview: Any = None
    feedback: bytes | None = None


__all__ = ["API_VERSION", "MAX_FEEDBACK_BYTES", "ControllerState", "Context", "Result"]
