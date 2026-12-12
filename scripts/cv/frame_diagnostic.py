"""Real capture diagnostic for Apollo CV API 1. Produces no Titan feedback.

The script returns the complete, clean capture frame. The worker handles the
1080p display limit once. Timing stays in the surrounding Apollo UI.
"""
from apollo_cv import Result


def process(frame, context):
    return Result(preview=frame.copy() if getattr(context, "preview_requested", True) else None)
