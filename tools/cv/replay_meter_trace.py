"""Replay recorded meter observations through the real ReleasePlanner.

This never opens capture, reads pixels, connects to Titan, or changes settings.
Only the explicit output file is written, using exclusive creation. The normal
Apollo Python environment supplies the planner's existing NumPy/OpenCV imports.
Replay output is offline analysis of actual observations, not a new live test.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import statistics
import sys


ROOT = Path(__file__).resolve().parents[2]
MAX_BYTES = 8 * 1024 * 1024
MAX_ROWS = 7202


def load_planner(path):
    if path.stat().st_size > 1024 * 1024:
        raise ValueError("Planner module exceeds 1 MiB")
    sys.path.insert(0, str(ROOT / "python"))
    spec = importlib.util.spec_from_file_location("apollo_meter_replay", path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    return module


def load_trace(path):
    if path.stat().st_size > MAX_BYTES:
        raise ValueError("Trace exceeds 8 MiB")
    content = path.read_bytes()
    frames, metadata = [], None
    prior_seq = prior_ns = 0
    for number, line in enumerate(content.splitlines(), 1):
        if number > MAX_ROWS or len(line) > 65536:
            raise ValueError("Trace row bound exceeded")
        row = json.loads(line)
        if row.get("event") == "trace_started":
            metadata = row
        if row.get("event") != "frame":
            continue
        sequence, captured_ns = row.get("sequence"), row.get("captured_ns")
        if (type(sequence) is not int or type(captured_ns) is not int or
                sequence <= prior_seq or captured_ns <= prior_ns):
            raise ValueError("Replay needs strictly increasing real sequences and precise capture timestamps")
        prior_seq, prior_ns = sequence, captured_ns
        observation = row.get("observation")
        if observation is not None:
            required = ("x", "y", "width", "height", "tip_y", "entry_y", "score")
            if (not isinstance(observation, dict) or
                    not all(type(observation.get(key)) in (int, float) and
                            math.isfinite(observation[key]) for key in required) or
                    observation["width"] <= 0 or observation["height"] <= 0):
                raise ValueError("Malformed recorded observation")
            if observation.get("target_kind", "green_entry") not in ("green_entry", "bar_top"):
                raise ValueError("Unknown recorded meter target")
            if observation.get("target_kind") == "bar_top":
                bottom = observation.get("bar_bottom_y")
                if type(bottom) not in (int, float) or not math.isfinite(bottom) or bottom <= observation["entry_y"]:
                    raise ValueError("Malformed recorded bar endpoints")
        frames.append(row)
    if not metadata or not frames:
        raise ValueError("Trace has no start metadata or usable frames")
    return frames, metadata, hashlib.sha256(content).hexdigest()


def windows(frames):
    """Split at absent observations, target changes, and source gaps >=75ms."""
    result, current = [], []
    for frame in frames:
        if frame["observation"] is None or (current and
                (frame["captured_ns"] - current[-1]["captured_ns"] >= 75000000 or
                 target_kind(frame) != target_kind(current[-1]))):
            if current:
                result.append(current)
            current = []
        if frame["observation"] is not None:
            current.append(frame)
    if current:
        result.append(current)
    return result


def gap(frame):
    observation = frame["observation"]
    return observation["tip_y"] - observation["entry_y"]


def target_kind(frame):
    return frame["observation"].get("target_kind", "green_entry")


def timing_gap(frame):
    """Match the planner's fractional gap for independently measured bars."""
    if target_kind(frame) == "bar_top":
        observation = frame["observation"]
        return gap(frame) / (observation["bar_bottom_y"] - observation["entry_y"])
    return gap(frame)


def contact(frames):
    for index in range(1, len(frames)):
        previous, frame = frames[index - 1], frames[index]
        if target_kind(previous) != target_kind(frame):
            continue
        previous_gap, current_gap = timing_gap(previous), timing_gap(frame)
        if previous_gap > 0 and current_gap <= 0:
            distance = previous_gap - current_gap
            crossing = (previous["captured_ns"] +
                        (frame["captured_ns"] - previous["captured_ns"]) * previous_gap / distance)
            return index, frame["captured_ns"], crossing
    return None, None, None


def summarize(values):
    if not values:
        return {"count": 0}
    return {"count": len(values), "minimum": round(min(values), 3),
            "mean": round(statistics.mean(values), 3),
            "median": round(statistics.median(values), 3), "maximum": round(max(values), 3)}


def replay(module, frames, offset):
    planner = module.ReleasePlanner(offset)
    _, contact_ns, interpolated_ns = contact(frames)
    base_ms = frames[0]["captured_ns"] / 1000000
    events, deadlines, canceled, unarmed = [], [], [], []
    armed_cycle = None
    retired = set()
    pending_deadline = None
    pending_cycle = None
    first_due = None
    prior_key = None
    rows = []
    for frame in frames:
        now_ms = frame["captured_ns"] / 1000000
        # This checks packet-order arming under the explicit assumption that
        # physical Square is held throughout this observed meter window. No
        # real controller values are inferred from the video trace.
        if pending_deadline is not None and pending_deadline <= now_ms and first_due is None:
            first_due = pending_deadline
        observed = frame["observation"]
        values = {key: observed[key] for key in
                  ("x", "y", "width", "height", "tip_y", "entry_y", "score")}
        if observed.get("target_kind", "green_entry") != "green_entry":
            values.update(target_kind=observed["target_kind"], bar_bottom_y=observed["bar_bottom_y"])
        observation = module.Observation(**values)
        old_deadline, old_cycle = planner.deadline, planner.cycle
        decision = planner.update(observation, now_ms, frame["sequence"])
        key = (decision.active, decision.release, decision.cycle, decision.reason)
        row = {"sequence": frame["sequence"], "fromStartMs": round(now_ms - base_ms, 3),
               "gapPx": gap(frame), "active": decision.active, "release": decision.release,
               "cycle": decision.cycle, "reason": decision.reason,
               "remainingMs": decision.remaining_delay_ms,
               "estimatedContactFromObservedMs": (round(now_ms + decision.time_to_contact_ms - contact_ns / 1000000, 3)
                    if decision.time_to_contact_ms is not None and contact_ns is not None else None)}
        if planner.deadline is not None:
            row["deadlineFromObservedContactMs"] = (round(planner.deadline - contact_ns / 1000000, 3)
                if contact_ns is not None else None)
        if key != prior_key:
            events.append(row)
            prior_key = key
        rows.append(row)
        if planner.deadline is not None and (old_deadline is None or old_cycle != planner.cycle):
            deadlines.append({**row, "scheduledFromStartMs": round(now_ms - base_ms, 3),
                "horizonMs": round(planner.deadline - now_ms, 3),
                "predictionErrorMs": (round(planner.deadline - offset - contact_ns / 1000000, 3)
                    if contact_ns is not None else None)})
        if old_deadline is not None and (planner.deadline is None or old_cycle != planner.cycle):
            canceled.append({**row, "oldCycle": old_cycle,
                             "beforeOldDeadlineMs": round(old_deadline - now_ms, 3)})
        if not decision.active:
            if armed_cycle is not None:
                retired.add(armed_cycle)
            armed_cycle = pending_deadline = pending_cycle = None
        elif not decision.release:
            if decision.cycle not in retired:
                if armed_cycle is not None and armed_cycle != decision.cycle:
                    retired.add(armed_cycle)
                armed_cycle = decision.cycle
            pending_deadline = pending_cycle = None
        elif decision.cycle == armed_cycle:
            pending_deadline = now_ms + decision.remaining_delay_ms
            pending_cycle = decision.cycle
            if decision.remaining_delay_ms == 0 and first_due is None:
                first_due = now_ms
        else:
            unarmed.append(row)
            retired.add(decision.cycle)
            armed_cycle = pending_deadline = pending_cycle = None
    return {"offsetMs": offset, "schedules": deadlines, "cancellations": canceled,
            "unarmedReleasePacketCount": len(unarmed), "unarmedReleaseExamples": unarmed[:3],
            "firstUncanceledDeadlineFromObservedContactMs": (round(first_due - contact_ns / 1000000, 3)
                if first_due is not None and contact_ns is not None else None),
            "firstUncanceledDeadlineFromInterpolatedContactMs": (round(first_due - interpolated_ns / 1000000, 3)
                if first_due is not None and interpolated_ns is not None else None),
            "transitions": events, "frames": rows}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", type=Path)
    parser.add_argument("--script", type=Path, default=ROOT / "scripts/cv/green_meter.py")
    parser.add_argument("--offsets", default="20,0,-20,-40,-60,-90,-120")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    offsets = [float(value) for value in args.offsets.split(",")]
    if not 1 <= len(offsets) <= 9 or not all(math.isfinite(value) and -150 <= value <= 250 for value in offsets):
        parser.error("Use1..9 offsets in -150..250ms")
    if args.output.exists():
        parser.error("Output already exists; choose a new artifact")
    frames, metadata, trace_hash = load_trace(args.trace)
    script_hash = hashlib.sha256(args.script.read_bytes()).hexdigest()
    module = load_planner(args.script)
    cases = []
    for index, window in enumerate(windows(frames), 1):
        contact_index, contact_ns, interpolated_ns = contact(window)
        cases.append({"window": index, "firstSequence": window[0]["sequence"],
            "lastSequence": window[-1]["sequence"], "observations": len(window),
            "precontactFrames": contact_index, "firstObservedContactSequence": (window[contact_index]["sequence"]
                if contact_index is not None else None),
            "interpolationLeadMs": (round((contact_ns - interpolated_ns) / 1000000, 3)
                if contact_ns is not None else None),
            "continuousPrecontactToContact": contact_index is not None and contact_index >= 3 and
                all(right["sequence"] == left["sequence"] + 1 for left, right in zip(window[:contact_index], window[1:contact_index + 1])),
            "runs": [replay(module, window, offset) for offset in offsets]})
    summaries = []
    for offset in offsets:
        selected = [next(run for run in case["runs"] if run["offsetMs"] == offset)
                    for case in cases if case["continuousPrecontactToContact"]]
        summaries.append({"offsetMs": offset, "qualifiedWindows": len(selected),
            "deadlineRelativeToFirstObservedContactMs": summarize([run["firstUncanceledDeadlineFromObservedContactMs"]
                for run in selected if run["firstUncanceledDeadlineFromObservedContactMs"] is not None]),
            "deadlineRelativeToInterpolatedContactMs": summarize([run["firstUncanceledDeadlineFromInterpolatedContactMs"]
                for run in selected if run["firstUncanceledDeadlineFromInterpolatedContactMs"] is not None]),
            "effectiveOffsetErrorVsInterpolatedContactMs": summarize([run["firstUncanceledDeadlineFromInterpolatedContactMs"] - offset
                for run in selected if run["firstUncanceledDeadlineFromInterpolatedContactMs"] is not None]),
            "firstPredictionErrorMs": summarize([run["schedules"][0]["predictionErrorMs"]
                for run in selected if run["schedules"]]),
            "cancellationCount": sum(len(run["cancellations"]) for run in selected),
            "windowsWithoutUncanceledDeadline": sum(run["firstUncanceledDeadlineFromObservedContactMs"] is None for run in selected),
            "unarmedReleasePackets": sum(run["unarmedReleasePacketCount"] for run in selected)})
    if hashlib.sha256(args.script.read_bytes()).hexdigest() != script_hash:
        raise RuntimeError("Planner source changed during replay; discard analysis")
    report = {"schema": 1, "scope": "Offline replay of real recorded observations; no camera or Titan I/O.",
        "trace": args.trace.name, "traceSha256": trace_hash, "plannerSha256": script_hash,
        "traceOriginalDelayMs": metadata.get("delay_ms"), "recordedFrames": len(frames),
        "notes": ["Inactive trace rows are sampled; each contiguous observed window is replayed independently. No missing frame timestamps are fabricated.",
            "Contact is the first recorded gap<=0 after positive gap; interpolation uses fractional gap for full bars and pixel gap for legacy green entry. Different targets are separate windows.",
            "Receiver arming audit assumes an established session and physical Square held throughout each window; this video trace contains no actual button state.",
            "Uncanceled deadlines are a source-time scheduling model, excluding USB/driver/console/display latency and observed output acknowledgements."],
        "summaries": summaries, "windows": cases}
    output = json.dumps(report, indent=2, allow_nan=False) + "\n"
    if len(output.encode()) > 16 * 1024 * 1024:
        raise ValueError("Analysis output exceeds16MiB")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("x", encoding="utf-8") as destination:
        destination.write(output)
    print(json.dumps({"output": str(args.output), "summaries": summaries}, indent=2))


if __name__ == "__main__":
    main()
