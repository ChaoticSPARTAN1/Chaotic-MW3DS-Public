"""RP1 device transport for this preset. No game logic belongs in the viewer."""

import json
from pathlib import Path
import threading
import time
import performance_capture

from halo_adapter import ALLOWED_KEYS
from halo_runtime import HaloRuntime


class Adapter:
    def __init__(self, local_dir, manifest):
        self.local_dir = local_dir
        self.manifest = manifest
        self.catalog = json.loads(Path(__file__).with_name("catalog.json").read_text(encoding="utf-8"))
        self.runtime = None
        self.worker = None
        self.event_sink = None
        self.active = None
        self.started = False

    def set_network_host(self, host):
        if self.runtime is None:
            self.runtime = HaloRuntime(self.local_dir.parent, host)
            self.runtime.performance_active = lambda: performance_capture.enabled(self.local_dir)
            self.runtime.event_sink = self.event_sink
            if self.active is not None:
                self.runtime.active = self.active
            if self.started:
                self._start_worker()
        else:
            self.runtime.set_network_host(host)

    def set_event_sink(self, sink):
        self.event_sink = sink
        if self.runtime is not None:
            self.runtime.event_sink = sink

    def set_active(self, active):
        self.active = active
        if self.runtime is not None:
            self.runtime.active = active

    def configure(self, host="auto", port=38765):
        # Pairing may run before the viewer has supplied its LAN address.
        runtime = self.runtime or HaloRuntime(self.local_dir.parent, "192.168.1.1")
        return runtime.configure(host, port)

    def start(self):
        self.started = True
        if self.runtime is None:
            return
        self._start_worker()

    def _start_worker(self):
        if self.worker is not None and self.worker.is_alive():
            return
        self.worker = threading.Thread(target=self.runtime.run_forever, daemon=True)
        self.worker.start()

    def status(self):
        if self.runtime is None:
            return {"connected": False, "session": False, "host": "", "discovery": "Waiting for LAN setup",
                    "meta": None, "perf": None}
        value = self.runtime.status()
        return {"connected": value["connected"], "session": value["configured"],
                "host": value["host"], "discovery": value["error"],
                "meta": value["meta"], "perf": value["perf"]}

    def retry(self):
        if self.runtime is None:
            raise ValueError("The viewer needs a private LAN address")
        self.runtime.retry()

    def request(self, kind, payload):
        if self.runtime is None:
            raise ValueError("Paired device is not connected")
        # Controller samples expire quickly. Drop one if a screenshot or status
        # transfer owns the single device socket; the next sample supersedes it.
        if not self.runtime.io_lock.acquire(timeout=0.2 if kind in ('gamepad', 'touch') else 30.0):
            if kind in ('gamepad', 'touch'):
                return "busy"
            raise ValueError("Device is busy")
        try:
            if not self.runtime.status()["connected"]:
                raise ValueError("Paired device is not connected")
            result = self._request_connected(kind, payload)
            self.runtime.action_succeeded()
            return result
        finally:
            self.runtime.io_lock.release()

    def _request_connected(self, kind, payload):
        device = self.runtime.adapter(timeout=6.0 if kind == "gamepad" else 20.0 if kind in ("shot", "preview") else 12.0)
        if kind == "console":
            return device.console(payload)
        if kind == "input":
            fields = payload.split()
            if len(fields) != 6 or any(float(axis) for axis in fields[2:]):
                raise ValueError("This device accepts button input only")
            bits, frames = int(fields[0], 16), int(fields[1])
            if bits & ~ALLOWED_KEYS:
                raise ValueError("Button is unavailable on this device")
            return device.input(bits, frames)
        if kind == "gamepad":
            return device.pad(payload)
        if kind == 'touch':
            return device.touch(payload)
        if kind == "shot":
            return device.shot_bmp()
        if kind == "preview":
            fields = payload.split(":")
            maps = {item["id"] for item in self.catalog["multiplayer"] if "pc" in item["sources"]}
            if len(fields) == 2 and fields[0] == "map":
                valid = fields[1] in maps
            elif len(fields) == 3 and fields[0] in ("weapon", "vehicle"):
                classes = self.catalog["preview"]["weapon3d" if fields[0] == "weapon" else "vehicle3d"]
                valid = fields[1] in classes and fields[2] in maps
            else:
                valid = False
            if not valid:
                raise ValueError("Unknown or unavailable preview selection")
            if device.console("rp_preview " + payload) != "ok":
                raise ValueError("Preview requires the game's main menu and an installed map")
            time.sleep(0.8)
            return device.shot_bmp()
        if kind == "stream":
            return device.stream_av()
        if kind == "report":
            return device.report()
        if kind == "log":
            return device.log_tail()
        if kind == "perf":
            return json.dumps(device.perf())
        raise ValueError("Unsupported device action")


def create_adapter(local_dir, manifest):
    return Adapter(local_dir, manifest)
