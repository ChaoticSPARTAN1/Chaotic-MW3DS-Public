"""Local pairing and discovery for the optional RP1 device adapter."""

from concurrent.futures import ThreadPoolExecutor, as_completed
import ipaddress
import json
from pathlib import Path
import secrets
import threading
import time

from halo_adapter import HaloAdapter, HaloAdapterError


class HaloRuntime:
    def __init__(self, local_dir: Path, pc_host: str | None, active=None):
        self.local_dir = Path(local_dir)
        self.pc_host = str(ipaddress.IPv4Address(pc_host)) if pc_host else None
        self.active = active or (lambda: True)
        self.performance_active = lambda: False
        self.config_path = self.local_dir / "halo-pairing.json"
        self.sd_config_path = self.local_dir / "halo-device.cfg"
        self.cache_path = self.local_dir / "halo-last-device.json"
        self.lock = threading.Lock()
        self.io_lock = threading.Lock()
        self.retry_event = threading.Event()
        self.host = ""
        self.last_seen = 0.0
        self.last_action = 0.0
        self.last_background_poll = 0.0
        self.suppress_next_event = False
        self.meta = None
        self.perf = None
        self.error = ""
        self.event_sink = None
        self.last_bug_it_sequence = 0

    def set_network_host(self, host):
        host = str(ipaddress.IPv4Address(host)) if host else None
        with self.lock:
            if host == self.pc_host:
                return
            self.pc_host = host
            self.host = ""
            self.last_seen = 0.0
            self.meta = None
            self.perf = None
            self.error = "Waiting for private LAN" if host is None else "Searching current private LAN"
        self.retry_event.set()

    def config(self):
        if not self.config_path.is_file():
            return None
        data = json.loads(self.config_path.read_text(encoding="ascii"))
        if not isinstance(data, dict) or data.get("host") != "auto" and not self._private(data.get("host")):
            raise ValueError("Invalid device host in local pairing")
        if not isinstance(data.get("port"), int) or not 1024 <= data["port"] <= 65535:
            raise ValueError("Invalid device port in local pairing")
        token = data.get("token")
        if not isinstance(token, str) or len(token) != 64 or any(c not in "0123456789abcdef" for c in token):
            raise ValueError("Invalid local pairing token")
        return data

    @staticmethod
    def _private(host):
        try:
            ip = ipaddress.IPv4Address(host)
        except (ipaddress.AddressValueError, TypeError):
            return False
        return any(ip in ipaddress.IPv4Network(net) for net in
                   ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"))

    def configure(self, host="auto", port=38765):
        if host != "auto" and not self._private(host):
            raise ValueError("Device host must be auto or a private IPv4 address")
        if not isinstance(port, int) or isinstance(port, bool) or not 1024 <= port <= 65535:
            raise ValueError("Port must be 1024..65535")
        self.local_dir.mkdir(parents=True, exist_ok=True)
        existing = self.config()
        token = existing["token"] if existing else secrets.token_hex(32)
        config = {"host": host, "port": port, "token": token}
        temporary = self.config_path.with_suffix(".tmp")
        temporary.write_text(json.dumps(config) + "\n", encoding="ascii")
        temporary.replace(self.config_path)
        self.sd_config_path.write_text(f"port={port}\ntoken={token}\nsession=on\nmode=reverse\n", encoding="ascii")
        return self.sd_config_path

    def status(self):
        with self.lock:
            # Full image and telemetry transfers can take several seconds on a 3DS.
            # The worker clears host on a failed poll; allow time for a busy poll.
            fresh = time.monotonic() - self.last_seen < 30
            return {"connected": bool(self.host and fresh),
                    "host": self.host if fresh else "",
                    "meta": self.meta, "perf": self.perf, "error": self.error,
                    "configured": self.config_path.is_file()}

    def _probe(self, host, config):
        try:
            HaloAdapter(host, config["port"], config["token"], timeout=8.0).heartbeat()
            return host
        except (HaloAdapterError, ValueError):
            return None

    def discover_once(self):
        config = self.config()
        if not config:
            return None
        with self.lock:
            previous = self.host
            pc_host = self.pc_host
        if pc_host is None:
            with self.lock:
                self.error = "Waiting for private LAN"
            return None
        candidates = []
        if config["host"] != "auto":
            candidates.append(config["host"])
        else:
            if previous:
                candidates.append(previous)
            try:
                cached = json.loads(self.cache_path.read_text(encoding="ascii"))["host"]
                if cached not in candidates:
                    candidates.append(cached)
            except (OSError, ValueError, KeyError):
                pass
        network = ipaddress.IPv4Network(f"{pc_host}/24", strict=False)
        candidates = [host for host in candidates if self._private(host) and
                      (config["host"] != "auto" or ipaddress.IPv4Address(host) in network)]
        for host in candidates:
            if self._probe(host, config):
                return self._record(host)
        if config["host"] != "auto":
            return None
        hosts = [str(ip) for ip in network.hosts() if str(ip) != pc_host and str(ip) not in candidates]
        pool = ThreadPoolExecutor(max_workers=48)
        try:
            futures = [pool.submit(self._probe, host, config) for host in hosts]
            for future in as_completed(futures):
                host = future.result()
                if host:
                    return self._record(host)
        finally:
            pool.shutdown(wait=False, cancel_futures=True)
        return None

    def _record(self, host):
        with self.lock:
            self.host = host
            self.last_seen = time.monotonic()
            self.error = ""
        self.cache_path.write_text(json.dumps({"host": host}) + "\n", encoding="ascii")
        return host

    def adapter(self, timeout=12.0):
        config = self.config()
        with self.lock:
            host = self.host
        if not config or not host:
            raise HaloAdapterError("Paired device is not connected")
        return HaloAdapter(host, config["port"], config["token"], timeout=timeout)

    def action_succeeded(self):
        with self.lock:
            self.last_seen = time.monotonic()
            self.last_action = self.last_seen
            self.error = ""

    def retry(self):
        with self.lock:
            self.host = ""
            self.last_seen = 0.0
            self.last_action = 0.0
            self.meta = None
            self.perf = None
            self.error = "Fresh search requested"
        self.retry_event.set()

    def _event_from_meta(self, meta):
        sequence = meta.get("bugItSequence", 0)
        if type(sequence) is not int or not 0 <= sequence <= 0xffffffff:
            raise ValueError("Invalid Bug It sequence")
        if sequence == self.last_bug_it_sequence:
            return None
        self.last_bug_it_sequence = sequence
        return ("bug-it", sequence) if sequence else None

    def run_forever(self):
        while True:
            event = None
            if not self.active():
                # A Bug It press while the viewer is disconnected cannot be
                # captured at the original moment. Do not replay it later.
                self.suppress_next_event = True
                self.last_background_poll = 0.0
                self.retry_event.wait(1)
                self.retry_event.clear()
                continue
            try:
                with self.lock:
                    recently_active = bool(self.host and time.monotonic() - self.last_action < 3)
                # A continuously refreshed live preview counts as an action.
                # Still poll metadata periodically so an in-game Bug It press
                # reaches the PC while the viewer is streaming.
                if recently_active and time.monotonic() - self.last_background_poll < 3:
                    self.retry_event.wait(0.5)
                    self.retry_event.clear()
                    continue
                if not self.io_lock.acquire(blocking=False):
                    self.retry_event.wait(0.5)
                    self.retry_event.clear()
                    continue
                try:
                    if self.discover_once():
                        adapter = self.adapter()
                        meta = adapter.meta()
                        perf = adapter.perf() if self.performance_active() else None
                        event = self._event_from_meta(meta)
                        if self.suppress_next_event:
                            event = None
                            self.suppress_next_event = False
                        with self.lock:
                            self.meta = meta
                            self.perf = perf if self.performance_active() else None
                            self.last_seen = time.monotonic()
                            self.error = ""
                        self.last_background_poll = time.monotonic()
                    else:
                        with self.lock:
                            self.host = ""
                            self.meta = None
                            self.perf = None
                finally:
                    self.io_lock.release()
                if event and self.event_sink:
                    self.event_sink(*event)
                self.retry_event.wait(1)
                self.retry_event.clear()
            except (HaloAdapterError, OSError, ValueError, json.JSONDecodeError) as exc:
                with self.lock:
                    self.error = str(exc)
                    self.host = ""
                    self.meta = None
                    self.perf = None
                self.retry_event.wait(3)
                self.retry_event.clear()
