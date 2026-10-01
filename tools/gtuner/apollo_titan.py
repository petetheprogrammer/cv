"""Apollo's read-only adapter for the documented Gtuner IV GCV host.

Runs inside Gtuner, never inside Apollo. No GPC feedback is returned. Only
the current controller sample is retained when the local receiver is slow.
"""
import json
import ctypes
import math
import os
from pathlib import Path
import queue
import struct
import threading


class LatestSampleSender:
    def __init__(self, session_path):
        self.session_path = Path(session_path)
        self.pending = queue.Queue(maxsize=1)
        self.stopped = threading.Event()
        self.thread = threading.Thread(target=self._run, name="ApolloLocalBridge", daemon=True)
        self.thread.start()

    def submit(self, packet):
        encoded = json.dumps(packet, separators=(",", ":"), allow_nan=False).encode("utf-8")
        if not 1 <= len(encoded) <= 4096:
            raise ValueError("Apollo sample exceeds the local protocol limit")
        framed = struct.pack("<I", len(encoded)) + encoded
        try:
            self.pending.put_nowait(framed)
        except queue.Full:
            try:
                self.pending.get_nowait()
            except queue.Empty:
                pass
            try:
                self.pending.put_nowait(framed)
            except queue.Full:
                pass

    def close(self):
        self.stopped.set()

    def _pipe_name(self):
        with self.session_path.open("rb") as source:
            raw = source.read(2049)
        if len(raw) > 2048:
            raise ValueError("Session file too large")
        session = json.loads(raw.decode("utf-8"))
        if not isinstance(session, dict):
            raise ValueError("Invalid session object")
        name = session.get("pipe", "")
        if session.get("version") != 1 or not isinstance(name, str):
            raise ValueError("Unsupported session")
        if not name.startswith("apollo-titan-v1-") or len(name) > 100:
            raise ValueError("Unexpected local pipe name")
        if not all(ch.isalnum() or ch == "-" for ch in name):
            raise ValueError("Invalid local pipe name")
        return "\\\\.\\pipe\\" + name

    def _run(self):
        # Pipe I/O is isolated from Gtuner's frame callback; the queue stays bounded.
        while not self.stopped.is_set():
            try:
                with open(self._pipe_name(), "wb", buffering=0) as pipe:
                    while not self.stopped.is_set():
                        try:
                            frame = self.pending.get(timeout=0.1)
                        except queue.Empty:
                            continue
                        view = memoryview(frame)
                        while view and not self.stopped.is_set():
                            count = pipe.write(view)
                            if not count:
                                raise OSError("Local receiver closed")
                            view = view[count:]
            except (OSError, ValueError, TypeError):
                self.stopped.wait(0.5)


def normalized(value, low, high):
    value = float(value) / 100.0
    if not math.isfinite(value) or value < low or value > high:
        raise ValueError("Gtuner returned an invalid controller value")
    return value


# PlayStation mapping from the vendor's public ps4.gph / ps5.gph headers.
# Symbolic names are resolved from the documented gtuner module at startup.
BUTTON_DESIGNATORS = (
    "BUTTON_16", "BUTTON_15", "BUTTON_17", "BUTTON_14",
    "BUTTON_7", "BUTTON_4", "BUTTON_18", "BUTTON_3",
    "BUTTON_9", "BUTTON_6", "BUTTON_10", "BUTTON_11",
    "BUTTON_12", "BUTTON_13", "BUTTON_1", "BUTTON_2",
)
STICK_DESIGNATORS = ("STICK_2_X", "STICK_2_Y", "STICK_1_X", "STICK_1_Y")
TRIGGER_DESIGNATORS = ("BUTTON_8", "BUTTON_5")


def read_state(module, getter):
    buttons = 0
    for index, name in enumerate(BUTTON_DESIGNATORS):
        if normalized(getter(getattr(module, name)), 0, 1) > 0:
            buttons |= 1 << index
    return {
        "buttons": buttons,
        "sticks": [normalized(getter(getattr(module, name)), -1, 1) for name in STICK_DESIGNATORS],
        "triggers": [normalized(getter(getattr(module, name)), 0, 1) for name in TRIGGER_DESIGNATORS],
    }


def host_connected(status_path, now_ms):
    try:
        with Path(status_path).open("rb") as source:
            raw = source.read(1025)
        if len(raw) > 1024:
            return False
        status = json.loads(raw.decode("utf-8"))
        if not isinstance(status, dict):
            return False
        stamp = status.get("timestampMs")
        return (status.get("version") == 1 and status.get("connected") is True
                and type(stamp) is int and 0 <= now_ms - stamp <= 1250)
    except (OSError, ValueError, TypeError):
        return False


class GCVWorker:
    def __init__(self, width, height):
        import gtuner
        self.gtuner = gtuner
        self.tick_count = ctypes.windll.kernel32.GetTickCount64
        self.tick_count.restype = ctypes.c_ulonglong
        self.sequence = 0
        # Gtuner executes source rather than importing a normal Python module;
        # the supervisor supplies this path explicitly instead of relying on __file__.
        directory = Path(os.environ["APOLLO_ADAPTER_DIR"])
        self.host_status_path = directory / "apollo-host-status.json"
        self.sender = LatestSampleSender(directory / "apollo-session.json")
        print("Apollo: read-only local bridge loaded. No controller output or video capture requested.")

    def process(self, frame):
        # Public Gtuner connection status is observed by the local host supervisor.
        # Missing or expired host status never turns cached controls into live data.
        timestamp = self.tick_count()
        connected = host_connected(self.host_status_path, timestamp)
        self.sequence += 1
        try:
            packet = {
                "version": 1, "sequence": self.sequence, "timestampMs": timestamp, "connected": connected,
                "input": read_state(self.gtuner, self.gtuner.get_actual),
                "output": read_state(self.gtuner, self.gtuner.get_val),
            }
            self.sender.submit(packet)
        except (ValueError, AttributeError, TypeError):
            # Silence stale values; Apollo's receiver expires the previous sample.
            pass
        return frame, None

    def __del__(self):
        if hasattr(self, "sender"):
            self.sender.close()
