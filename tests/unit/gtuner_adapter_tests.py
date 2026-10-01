"""Protocol and conversion tests only; never launch Gtuner or feed the desktop."""
import importlib.util
import math
from pathlib import Path
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("apollo_titan", Path(__file__).parents[2] / "tools/gtuner/apollo_titan.py")
adapter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(adapter)


class AdapterTests(unittest.TestCase):
    def test_expired_host_status_is_not_live(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "host.json"
            self.assertFalse(adapter.host_connected(path, 2000))
            path.write_text('{"version":1,"connected":true,"timestampMs":1000}')
            self.assertTrue(adapter.host_connected(path, 2000))
            self.assertFalse(adapter.host_connected(path, 2300))
            self.assertFalse(adapter.host_connected(path, 999))
            path.write_text('{"version":1,"connected":true,"timestampMs":true}')
            self.assertFalse(adapter.host_connected(path, 1))
            for data in ('null','[]','42','"text"'):
                path.write_text(data)
                self.assertFalse(adapter.host_connected(path, 2000))

    def test_known_controller_trace(self):
        class Vendor:
            pass
        vendor = Vendor()
        for name in adapter.BUTTON_DESIGNATORS + adapter.STICK_DESIGNATORS + adapter.TRIGGER_DESIGNATORS:
            setattr(vendor, name, name)
        values = {"BUTTON_16": 100, "BUTTON_7": 100, "STICK_2_X": -100, "STICK_1_Y": 37.5, "BUTTON_8": 50}
        state = adapter.read_state(vendor, lambda name: values.get(name, 0))
        self.assertEqual(state, {"buttons": 17, "sticks": [-1, 0, 0, .375], "triggers": [.5, 0]})
        # Public PlayStation mapping: Circle is East, Square is West; touch
        # click and Create/Share are distinct from finger contact (BUTTON_19).
        for designator, expected in (("BUTTON_15", 2), ("BUTTON_17", 4), ("BUTTON_18", 64), ("BUTTON_2", 32768), ("BUTTON_19", 0)):
            actual = adapter.read_state(vendor, lambda name: 100 if name == designator else 0)
            self.assertEqual(actual["buttons"], expected)

    def test_invalid_vendor_values_do_not_become_controls(self):
        for value in (math.nan, math.inf, -101, 101):
            with self.assertRaises(ValueError):
                adapter.normalized(value, -1, 1)
        with self.assertRaises(ValueError):
            adapter.normalized(-1, 0, 1)

    def test_pipe_is_local_and_scoped(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "session.json"
            sender = object.__new__(adapter.LatestSampleSender)
            sender.session_path = path
            path.write_text('{"version":1,"pipe":"apollo-titan-v1-abc123"}')
            self.assertEqual(sender._pipe_name(), r"\\.\pipe\apollo-titan-v1-abc123")
            for data in ('null','[]','42','"text"','{"version":2,"pipe":"apollo-titan-v1-abc"}', '{"version":1,"pipe":"remote-server"}', '{"version":1,"pipe":"apollo-titan-v1-a/b"}', ' ' * 2049):
                path.write_text(data)
                with self.assertRaises(ValueError):
                    sender._pipe_name()


if __name__ == "__main__":
    unittest.main()
