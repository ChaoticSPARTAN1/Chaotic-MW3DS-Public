"""Pairing and bounded discovery checks without a device or live LAN."""

import json
from pathlib import Path
import tempfile
import time
import unittest
from unittest import mock

from halo_runtime import HaloRuntime
from plugin_runtime import PluginRuntime
from presets import PRESETS


class RuntimeTest(unittest.TestCase):
    def test_adapter_can_start_offline_then_receive_current_lan(self):
        with tempfile.TemporaryDirectory() as directory:
            runtime = PluginRuntime({"id": "halo"}, PRESETS, Path(directory))
            adapter = runtime.adapter
            self.assertIsNotNone(adapter)
            with mock.patch.object(adapter, "_start_worker") as start_worker:
                adapter.start()
                self.assertIsNone(adapter.runtime)
                runtime.set_network_host("192.168.42.21")
                start_worker.assert_called_once()
            self.assertEqual(adapter.runtime.pc_host, "192.168.42.21")
            adapter.runtime.host = "192.168.42.245"
            runtime.set_network_host(None)
            self.assertIsNone(adapter.runtime.pc_host)
            self.assertEqual(adapter.runtime.host, "")
            self.assertEqual(adapter.runtime.status()["error"], "Waiting for private LAN")

    def test_preset_adapter_dispatches_and_rejects_unsupported_input(self):
        class Device:
            def input(self, keys, frames):
                return f"{keys:x}:{frames}"

            def perf(self):
                return {"fps": 30}

            def pad(self, payload):
                return "queued" if payload.startswith("buttons=") else "rejected"

            def console(self, expression):
                return "ok" if expression == "rp_preview map:bloodgulch" else "rejected"

            def shot_bmp(self):
                return b"preview-bmp"

        with tempfile.TemporaryDirectory() as directory:
            adapter = PluginRuntime({"id": "halo"}, PRESETS, Path(directory),
                                    network_host="192.168.42.21").adapter
            self.assertIsNotNone(adapter)
            with mock.patch.object(adapter.runtime, "status", return_value={
                    "connected": True, "configured": True, "host": "192.168.42.245",
                    "error": "", "meta": None, "perf": {"fps": 30}}), \
                    mock.patch.object(adapter.runtime, "adapter", return_value=Device()) as device_factory:
                self.assertTrue(adapter.status()["connected"])
                self.assertEqual(adapter.request("input", "10 2 0 0 0 0"), "10:2")
                self.assertEqual(json.loads(adapter.request("perf", "-"))["fps"], 30)
                self.assertEqual(adapter.request("gamepad", "buttons=0000,lx=0,ly=0,rx=0,ry=0,lt=0,rt=0,frames=1"),
                                 "queued")
                device_factory.assert_called_with(timeout=6.0)
                with adapter.runtime.io_lock:
                    self.assertEqual(adapter.request("gamepad", "buttons=0000,lx=0,ly=0,rx=0,ry=0,lt=0,rt=0,frames=1"),
                                     "busy")
                self.assertEqual(adapter.request("preview", "map:bloodgulch"), b"preview-bmp")
                with self.assertRaises(ValueError):
                    adapter.request("preview", "map:missing")
                with self.assertRaises(ValueError):
                    adapter.request("input", "10 2 0.5 0 0 0")
                with self.assertRaises(ValueError):
                    adapter.request("input", "8 2 0 0 0 0")

    def test_background_performance_can_be_disabled_without_stopping_events(self):
        class StopPoll(Exception): pass
        class Device:
            perf_calls = 0
            sequence = 0
            def meta(self): return {"bugItSequence": self.sequence}
            def perf(self):
                self.perf_calls += 1
                return {"fps": 30}
        with tempfile.TemporaryDirectory() as directory:
            adapter = PluginRuntime({"id": "halo"}, PRESETS, Path(directory), network_host="192.168.42.21").adapter
            runtime = adapter.runtime
            device = Device()
            events = []
            runtime.event_sink = lambda *args: events.append(args)
            with mock.patch.object(runtime, "discover_once", return_value=True), mock.patch.object(runtime, "adapter", return_value=device), mock.patch.object(runtime.retry_event, "wait", side_effect=StopPoll):
                for capture in (False, True, False):
                    import performance_capture
                    performance_capture.set_enabled(adapter.local_dir, capture)
                    runtime.last_background_poll = 0
                    with self.assertRaises(StopPoll): runtime.run_forever()
                    device.sequence += 1
                    self.assertEqual(runtime.perf is not None, capture)
            self.assertEqual(device.perf_calls, 1)
            self.assertEqual(events, [("bug-it", 1), ("bug-it", 2)])

    def test_pairing_config_and_explicit_probe(self):
        with tempfile.TemporaryDirectory() as directory:
            runtime = HaloRuntime(Path(directory), "192.168.42.21")
            sd_path = runtime.configure("192.168.42.245", 38765)
            self.assertTrue(sd_path.is_file())
            self.assertEqual(runtime.config()["host"], "192.168.42.245")
            self.assertIn("session=on\nmode=reverse\n", sd_path.read_text(encoding="ascii"))
            token = runtime.config()["token"]
            self.assertEqual(len(token), 64)
            with mock.patch.object(runtime, "_probe", return_value="192.168.42.245") as probe:
                self.assertEqual(runtime.discover_once(), "192.168.42.245")
                probe.assert_called_once()
            self.assertTrue(runtime.status()["connected"])
            runtime.last_seen = time.monotonic() - 15
            self.assertTrue(runtime.status()["connected"])
            runtime.last_seen = time.monotonic() - 31
            self.assertFalse(runtime.status()["connected"])
            self.assertEqual(json.loads(runtime.cache_path.read_text())["host"], "192.168.42.245")
            runtime.configure("auto", 38765)
            self.assertEqual(runtime.config()["token"], token)
            with self.assertRaises(ValueError):
                runtime.configure("8.8.8.8", 38765)

    def test_new_address_connects_before_other_probes_finish(self):
        with tempfile.TemporaryDirectory() as directory:
            runtime = HaloRuntime(Path(directory), "192.168.42.1")
            runtime.configure("auto")
            def probe(host, config):
                if host == "192.168.42.2":
                    return host
                time.sleep(0.4)
                return None
            started = time.monotonic()
            with mock.patch.object(runtime, "_probe", side_effect=probe):
                self.assertEqual(runtime.discover_once(), "192.168.42.2")
            self.assertLess(time.monotonic() - started, 0.3)


if __name__ == "__main__":
    unittest.main()
