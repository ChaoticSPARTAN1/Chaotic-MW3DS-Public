"""Local protocol checks; no 3DS or game data required."""

import http.client
import hashlib
import hmac
from contextlib import closing
import json
from pathlib import Path
import socket
import struct
import tempfile
import threading
import time
import unittest
from types import SimpleNamespace
from unittest import mock
import zlib

import receiver
from halo_runtime import HaloRuntime


def bmp(width, height):
    image = bytearray(54 + width * height * 3)
    image[:2] = b"BM"
    struct.pack_into("<I", image, 2, len(image))
    struct.pack_into("<I", image, 10, 54)
    struct.pack_into("<I", image, 14, 40)
    struct.pack_into("<II", image, 18, width, height)
    struct.pack_into("<HH", image, 26, 1, 24)
    struct.pack_into("<I", image, 34, width * height * 3)
    return bytes(image)


def compressed_preview(frame):
    return b"MWZ1" + struct.pack("<I", len(frame)) + zlib.compress(frame, 1)


class ReceiverTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        receiver.LOCAL = Path(self.temp.name)
        receiver.SECRET = receiver.LOCAL / "token"
        receiver.DB = receiver.LOCAL / "queue.sqlite3"
        receiver.CAPTURES = receiver.LOCAL / "captures"
        receiver.CONFIG = receiver.LOCAL / "receiver.cfg"
        receiver.LAST_DEVICE = receiver.LOCAL / "last-device.json"
        receiver.SELECTED_PRESET = receiver.LOCAL / "selected-preset.json"
        receiver.selected_preset = 'morrowind'
        receiver.plugin_runtimes = {}
        receiver.plugin_frames = {}
        receiver.plugin_versions = {}
        receiver.plugin_audio_chunks = {}
        receiver.plugin_audio_versions = {}
        receiver.plugin_stream_busy = set()
        receiver.plugin_pad_states = {}
        receiver.plugin_pad_errors = {}
        receiver.local()
        receiver.SECRET.write_text("a" * 64)
        receiver.CONFIG.write_text("session=on\n")
        receiver.live_frame = b""
        receiver.live_version = 0
        receiver.live_audio = b""
        receiver.live_audio_version = 0
        receiver.device_perf = None
        receiver.device_perf_at = 0.0
        receiver.live_audio_chunks.clear()
        receiver.pad_payload = ""
        receiver.pad_revision = receiver.pad_delivered = 0
        receiver.pad_updated = 0.0
        receiver.touch_payload = ''
        receiver.touch_revision = receiver.touch_delivered = 0
        receiver.touch_updated = 0.0
        receiver.last_live_input = 'touch'
        receiver.stream_pending = False
        receiver.stream_requested = 0.0
        receiver.perf_pending = False
        receiver.perf_requested = 0.0
        receiver.last_aux = ""
        receiver.link_enabled = True
        receiver.retry_generation = 0
        receiver.last_device_contact = 0.0
        with closing(receiver.database()):
            pass
        self.server = receiver.ThreadingHTTPServer(("127.0.0.1", 0), receiver.Receiver)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.viewer = receiver.ThreadingHTTPServer(("127.0.0.1", 0), receiver.Viewer)
        self.viewer_thread = threading.Thread(target=self.viewer.serve_forever, daemon=True)
        self.viewer_thread.start()

    def tearDown(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()
        self.viewer.shutdown()
        self.viewer.server_close()
        self.viewer_thread.join()
        self.temp.cleanup()

    def call(self, method, path, body=b"", token="a" * 64, **headers):
        client = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=2)
        client.request(method, path, body, {"X-MW3DS-Token": token, **headers})
        answer = client.getresponse()
        result = answer.status, answer.read()
        client.close()
        return result

    def view(self, method, path, body=b"", **headers):
        client = http.client.HTTPConnection("127.0.0.1", self.viewer.server_port, timeout=2)
        client.request(method, path, body, headers)
        answer = client.getresponse()
        result = answer.status, answer.read()
        client.close()
        return result

    def test_auth_queue_and_result(self):
        receiver.enqueue("console", "unstuck")
        self.assertEqual(self.call("GET", "/next", token="wrong")[0], 403)
        status, body = self.call("GET", "/next")
        self.assertEqual((status, body), (200, b"1\nconsole\nunstuck\n"))
        self.assertEqual(self.call("GET", "/next")[1], b"0\nnone\n\n")
        self.assertEqual(self.call("POST", "/result", b"moved", **{"X-MW3DS-ID": "1", "X-MW3DS-Type": "text"})[0], 200)
        with closing(receiver.database()) as db:
            self.assertEqual(db.execute("SELECT state, result FROM tasks WHERE id=1").fetchone(), ("done", "moved"))

    def test_capture_is_private_and_bounded(self):
        self.assertEqual(self.call("POST", "/bug-it", b"report", **{"X-MW3DS-ID": "0"})[0], 201)
        self.assertEqual(len(list(receiver.CAPTURES.glob("report-*.txt"))), 1)
        self.assertEqual(self.call("POST", "/upload", b"bad", **{"X-MW3DS-Type": "shot", "X-MW3DS-ID": "2"})[0], 400)
        self.assertEqual(self.call("POST", "/upload", bmp(200, 240), **{"X-MW3DS-Type": "shot", "X-MW3DS-ID": "2"})[0], 400)
        self.assertEqual(self.call("POST", "/upload", bmp(400, 480), **{"X-MW3DS-Type": "shot", "X-MW3DS-ID": "2"})[0], 201)
        self.assertEqual(len(list(receiver.CAPTURES.glob("shot-*.bmp"))), 1)
        state = json.loads(self.view("GET", "/api/state")[1])
        self.assertIsInstance(state["captureAtMs"], int)
        self.assertLessEqual(state["captureAtMs"], int(time.time() * 1000))
        self.assertEqual(self.call("POST", "/upload", b"", **{"X-MW3DS-Type": "shot",
            "Content-Length": str(receiver.MAX_SHOT + 1)})[0], 413)

    def test_ping_and_local_viewer_controls(self):
        self.assertEqual(self.call("GET", "/ping"), (200, b"ready\n"))
        status, body = self.view("GET", "/api/state")
        self.assertEqual(status, 200)
        state = json.loads(body)
        self.assertTrue(state["session"])
        self.assertNotIn("a" * 64, body.decode())
        self.assertEqual(self.view("GET", "/", Host="example.com")[0], 403)
        command = json.dumps({"text": "getcell"}).encode()
        self.assertEqual(self.view("POST", "/api/console", command)[0], 403)
        status, body = self.view("POST", "/api/console", command, **{"X-Remote-Pilot-Viewer": "1", "Origin": "http://evil.invalid"})
        self.assertEqual(status, 403)
        status, body = self.view("POST", "/api/console", command, **{"X-Remote-Pilot-Viewer": "1"})
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body)["id"], 1)
        self.assertEqual(self.call("GET", "/next")[1], b"1\nconsole\ngetcell\n")
        bad_input = json.dumps({"buttons": "HOME", "frames": 1}).encode()
        self.assertEqual(self.view("POST", "/api/input", bad_input, **{"X-Remote-Pilot-Viewer": "1"})[0], 400)

    def test_retry_requires_armed_reverse_link_and_starts_fresh_search(self):
        headers = {"X-Remote-Pilot-Viewer": "1"}
        receiver.CONFIG.write_text("session=on\nmode=reverse\n")
        status, body = self.view("POST", "/api/retry", b"{}", **headers)
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body), {"retryRequested": True})
        self.assertEqual(receiver.retry_generation, 1)
        receiver.link_enabled = False
        self.assertEqual(self.view("POST", "/api/retry", b"{}", **headers)[0], 400)
        self.assertEqual(receiver.retry_generation, 1)
        receiver.link_enabled = True
        receiver.CONFIG.write_text("session=off\nmode=reverse\n")
        self.assertEqual(self.view("POST", "/api/retry", b"{}", **headers)[0], 400)
        self.assertEqual(receiver.retry_generation, 1)

    def test_retry_selected_halo_preset_wakes_its_discovery(self):
        class FakeRuntime:
            calls = 0

            def status(self):
                return {"connected": False, "session": True, "host": "",
                        "meta": None, "perf": None, "discovery": "searching"}

            def retry(self):
                self.calls += 1

        runtime = FakeRuntime()
        receiver.plugin_runtimes["halo"] = runtime
        receiver.select_preset("halo")
        headers = {"X-Remote-Pilot-Viewer": "1"}
        self.assertEqual(self.view("POST", "/api/retry", b"{}", **headers)[0], 200)
        self.assertEqual(runtime.calls, 1)
        self.assertEqual(receiver.retry_generation, 0)
        receiver.link_enabled = False
        self.assertEqual(self.view("POST", "/api/retry", b"{}", **headers)[0], 400)
        self.assertEqual(runtime.calls, 1)

    def test_halo_retry_clears_stale_connection_and_wakes_scan(self):
        runtime = HaloRuntime(Path(self.temp.name), "192.168.1.2")
        runtime.host = "192.168.1.7"
        runtime.last_seen = time.monotonic()
        runtime.meta = {"deviceModel": "new"}
        runtime.perf = {"fps": 20}
        runtime.retry()
        self.assertFalse(runtime.status()["connected"])
        self.assertIsNone(runtime.status()["meta"])
        self.assertIsNone(runtime.status()["perf"])
        self.assertTrue(runtime.retry_event.is_set())

    def test_halo_bug_it_meta_sequence_is_deduplicated(self):
        runtime = HaloRuntime(Path(self.temp.name), "192.168.1.2")
        self.assertIsNone(runtime._event_from_meta({"bugItSequence": 0}))
        self.assertEqual(runtime._event_from_meta({"bugItSequence": 1}), ("bug-it", 1))
        self.assertIsNone(runtime._event_from_meta({"bugItSequence": 1}))
        self.assertEqual(runtime._event_from_meta({"bugItSequence": 2}), ("bug-it", 2))
        self.assertIsNone(runtime._event_from_meta({"bugItSequence": 0}))
        self.assertEqual(runtime._event_from_meta({"bugItSequence": 1}), ("bug-it", 1))
        with self.assertRaises(ValueError):
            runtime._event_from_meta({"bugItSequence": True})

    def test_halo_disconnect_stops_authenticated_background_polls(self):
        receiver.select_preset("halo")
        self.assertTrue(receiver.plugin_poll_active("halo"))
        receiver.link_enabled = False
        self.assertFalse(receiver.plugin_poll_active("halo"))
        receiver.select_preset("morrowind")
        self.assertTrue(receiver.plugin_poll_active("morrowind"))

    def test_selected_adapter_routes_actions_and_catalog(self):
        class FakeRuntime:
            def status(self):
                return {"connected": True, "session": True, "host": "192.168.1.7",
                        "meta": None, "perf": None, "discovery": "paired"}
            def request(self, kind, payload):
                return bmp(400, 480) if kind in ("shot", "preview") else "ok"
        receiver.plugin_runtimes["halo"] = FakeRuntime()
        headers = {"X-Remote-Pilot-Viewer": "1"}
        status, body = self.view("GET", "/api/presets")
        self.assertEqual(status, 200)
        self.assertEqual([item["id"] for item in json.loads(body)["presets"]], ["example", "morrowind", "halo"])
        self.assertEqual(self.view("POST", "/api/preset", b'{"id":"halo"}', **headers)[0], 200)
        self.assertTrue(json.loads(self.view("GET", "/api/state")[1])["connected"])
        self.assertEqual(len(json.loads(self.view("GET", "/api/catalog")[1])["campaign"]), 10)
        self.assertEqual(self.view("POST", "/api/input", b'{"buttons":"START","frames":1}', **headers)[0], 400)
        self.assertEqual(self.view("POST", "/api/console", b'{"text":"example"}', **headers)[0], 200)
        self.assertEqual(self.call("GET", "/next")[1], b"0\nnone\n\n")
        self.assertEqual(self.view("POST", "/api/shot", b"{}", **headers)[0], 200)
        for _ in range(30):
            with closing(receiver.database()) as db:
                states = [row[0] for row in db.execute("SELECT state FROM tasks ORDER BY id")]
            if states == ["done", "done"]:
                break
            time.sleep(.05)
        self.assertEqual(states, ["done", "done"])
        self.assertEqual(self.view("GET", "/latest.bmp"), (200, bmp(400, 480)))
        self.assertEqual(self.view("POST", "/api/preview", b'{"kind":"map","id":"../bad"}', **headers)[0], 400)
        self.assertEqual(self.view("POST", "/api/preview", b'{"kind":"map","id":"bloodgulch"}', **headers)[0], 200)
        for _ in range(30):
            with closing(receiver.database()) as db:
                preview = db.execute("SELECT kind,state FROM tasks ORDER BY id DESC LIMIT 1").fetchone()
            if preview == ("plugin:halo:preview", "done"):
                break
            time.sleep(.05)
        self.assertEqual(preview, ("plugin:halo:preview", "done"))

    def test_request_log_follows_selected_preset(self):
        class FakeRuntime:
            def status(self):
                return {"connected": False, "session": False, "host": "",
                        "meta": None, "perf": None, "discovery": "offline"}

        receiver.plugin_runtimes["halo"] = FakeRuntime()
        with closing(receiver.database()) as db:
            db.execute("INSERT INTO tasks (kind, payload, state) VALUES ('console', 'getpos', 'done')")
            db.execute("INSERT INTO tasks (kind, payload, state) VALUES ('plugin:halo:preview', 'map', 'done')")
            db.commit()
        state = json.loads(self.view("GET", "/api/state")[1])
        self.assertEqual([task["kind"] for task in state["tasks"]], ["console"])
        receiver.select_preset("halo")
        state = json.loads(self.view("GET", "/api/state")[1])
        self.assertEqual([task["kind"] for task in state["tasks"]], ["plugin:halo:preview"])

    def test_registered_python_transport_routes_viewer_actions(self):
        class FakeRuntime:
            def status(self):
                return {"connected": True, "session": True, "host": "192.168.1.8",
                        "discovery": "paired", "meta": {"deviceModel": "original"}, "perf": None}

            def request(self, kind, payload):
                return bmp(400, 480) if kind == "shot" else \
                    (bmp(200, 240), struct.pack("<3h", 1200, -1200, 0)) if kind == "stream" else f"ok:{kind}"

        manifest = {"id": "sample", "name": "Sample", "transport": "python-v1",
                    "capabilities": ["console", "input", "screenshot", "stream", "audio", "report", "log"]}
        receiver.plugin_runtimes["sample"] = FakeRuntime()
        headers = {"X-Remote-Pilot-Viewer": "1"}
        with mock.patch.object(receiver, "public_presets", return_value=[manifest]):
            self.assertEqual(self.view("POST", "/api/preset", b'{"id":"sample"}', **headers)[0], 200)
            state = json.loads(self.view("GET", "/api/state")[1])
            self.assertTrue(state["connected"])
            self.assertEqual(state["deviceMeta"]["deviceModel"], "original")
            self.assertEqual(self.view("POST", "/api/console", b'{"text":"help"}', **headers)[0], 200)
            self.assertEqual(self.view("POST", "/api/shot", b"{}", **headers)[0], 200)
            self.assertEqual(self.view("POST", "/api/stream", b"{}", **headers)[0], 200)
            for _ in range(30):
                with closing(receiver.database()) as db:
                    states = [row[0] for row in db.execute("SELECT state FROM tasks ORDER BY id")]
                if states == ["done", "done"] and receiver.plugin_versions.get("sample"):
                    break
                time.sleep(.05)
            self.assertEqual(states, ["done", "done"])
            self.assertEqual(self.view("GET", "/latest.bmp"), (200, bmp(400, 480)))
            self.assertEqual(self.view("GET", "/live.bmp"), (200, bmp(200, 240)))
            state = json.loads(self.view("GET", "/api/state")[1])
            self.assertEqual(state["audioVersion"], 1)
            audio_response = self.view("GET", "/live-audio.pcm?since=0")
            self.assertEqual(audio_response[0], 200)
            self.assertEqual(audio_response[1], struct.pack("<I3h", 1, 1200, -1200, 0))
            self.assertEqual(self.view("POST", "/api/gamepad", b"{}", **headers)[0], 400)

    def test_in_game_bug_it_saves_screens_and_report(self):
        class FakeRuntime:
            def status(self):
                return {'connected': True, 'session': True}

            def request(self, kind, payload):
                return bmp(400, 480) if kind == "shot" else "Halo diagnostic log"

        receiver.plugin_runtimes["halo"] = FakeRuntime()
        receiver.select_preset("halo")
        receiver.plugin_event("halo", "bug-it", 7)
        for _ in range(50):
            with closing(receiver.database()) as db:
                tasks = list(db.execute("SELECT kind, state FROM tasks ORDER BY id"))
            if tasks == [("plugin:halo:shot", "done"), ("plugin:halo:report", "done")]:
                break
            time.sleep(.02)
        self.assertEqual(tasks, [("plugin:halo:shot", "done"), ("plugin:halo:report", "done")])
        self.assertEqual(receiver.latest_capture().read_bytes(), bmp(400, 480))
        reports = list(receiver.CAPTURES.glob("halo-report-*.txt"))
        self.assertEqual(len(reports), 1)
        self.assertEqual(reports[0].read_text(), "Halo diagnostic log")

    def test_in_game_bug_it_waits_for_connected_status(self):
        class FakeRuntime:
            polls = 0

            def status(self):
                self.polls += 1
                return {'connected': self.polls > 1, 'session': True}

            def request(self, kind, payload):
                return bmp(400, 480) if kind == "shot" else "Halo diagnostic log"

        runtime = FakeRuntime()
        receiver.plugin_runtimes["halo"] = runtime
        receiver.select_preset("halo")
        receiver.plugin_event("halo", "bug-it", 1)
        for _ in range(50):
            with closing(receiver.database()) as db:
                tasks = list(db.execute("SELECT kind, state FROM tasks ORDER BY id"))
            if tasks == [("plugin:halo:shot", "done"), ("plugin:halo:report", "done")]:
                break
            time.sleep(.02)
        self.assertGreater(runtime.polls, 1)
        self.assertEqual(tasks, [("plugin:halo:shot", "done"), ("plugin:halo:report", "done")])

    def test_registered_controller_coalesces_latest_state(self):
        entered = threading.Event()
        release = threading.Event()
        sent = []

        class FakeRuntime:
            def status(self):
                return {"connected": True, "session": True}

            def request(self, kind, payload):
                sent.append((kind, payload))
                if len(sent) == 1:
                    entered.set()
                    release.wait(2)
                return "queued"

        manifest = {"id": "sample", "transport": "python-v1", "capabilities": ["controller"]}
        receiver.plugin_runtimes["sample"] = FakeRuntime()
        headers = {"X-Remote-Pilot-Viewer": "1"}
        with mock.patch.object(receiver, "public_presets", return_value=[manifest]):
            self.assertEqual(self.view("POST", "/api/preset", b'{"id":"sample"}', **headers)[0], 200)
            self.assertEqual(self.view("POST", "/api/gamepad", b'{"padMask":65536}', **headers)[0], 400)
            for mask in (1, 2, 4):
                payload = json.dumps({"padMask": mask, "frames": 8, "moveX": .25,
                                      "moveY": -.5, "lookX": 0, "lookY": 0, "lt": 0, "rt": .7}).encode()
                self.assertEqual(self.view("POST", "/api/gamepad", payload, **headers)[0], 200)
                if mask == 1:
                    self.assertTrue(entered.wait(1))
            release.set()
            for _ in range(40):
                if len(sent) == 2:
                    break
                time.sleep(.025)
            self.assertEqual([kind for kind, _ in sent], ["gamepad", "gamepad"])
            self.assertIn("buttons=0004,lx=250,ly=-500", sent[-1][1])

    def test_live_preview_and_coalesced_gamepad(self):
        headers = {"X-Remote-Pilot-Viewer": "1"}
        first = json.dumps({"buttons": "A", "frames": 8, "moveY": 0.5}).encode()
        latest = json.dumps({"buttons": "B", "frames": 8, "moveY": -0.5}).encode()
        self.assertEqual(self.view("POST", "/api/gamepad", first, **headers)[0], 200)
        self.assertEqual(self.view("POST", "/api/gamepad", latest, **headers)[0], 200)
        self.assertEqual(self.view("POST", "/api/stream", b"{}", **headers)[0], 200)
        # The obsolete A state never reaches the 3DS; pad and preview alternate.
        self.assertEqual(self.call("GET", "/next")[1], b"0\npad\n2 8 0.000 -0.500 0.000 0.000\n")
        self.assertEqual(self.call("GET", "/next")[1], b"0\nstream\n-\n")
        preview = bmp(200, 240)
        self.assertEqual(self.call("POST", "/upload", preview,
            **{"X-MW3DS-Type": "stream", "X-MW3DS-ID": "0"})[0], 201)
        self.assertEqual(self.view("GET", "/live.bmp"), (200, preview))
        self.assertEqual(self.call("POST", "/upload", compressed_preview(preview),
            **{"X-MW3DS-Type": "streamz", "X-MW3DS-ID": "0"})[0], 201)
        self.assertEqual(self.view("GET", "/live.bmp"), (200, preview))
        packed = compressed_preview(preview)
        sound = struct.pack("<4h", -32768, 0, 12000, 32767)
        av = b"MWAV" + struct.pack("<II", len(packed), len(sound) // 2) + packed + sound
        self.assertEqual(self.call("POST", "/upload", av,
            **{"X-MW3DS-Type": "streamav", "X-MW3DS-ID": "0"})[0], 201)
        self.assertEqual(self.view("GET", "/live.bmp"), (200, preview))
        self.assertEqual(self.view("GET", "/live.pcm"), (200, sound))
        self.assertEqual(json.loads(self.view("GET", "/api/state")[1])["audioVersion"], 3)
        self.assertEqual(self.call("POST", "/upload", av,
            **{"X-MW3DS-Type": "streamav", "X-MW3DS-ID": "0"})[0], 201)
        self.assertEqual(self.view("GET", "/live-audio.pcm?since=2"),
                         (200, struct.pack("<I", 4) + sound + sound))
        self.assertEqual(self.view("GET", "/live-audio.pcm?since=3"),
                         (200, struct.pack("<I", 4) + sound))
        self.assertEqual(self.view("GET", "/live-audio.pcm?since=oops")[0], 400)
        self.assertEqual(self.call("POST", "/upload", av[:-1],
            **{"X-MW3DS-Type": "streamav", "X-MW3DS-ID": "0"})[0], 400)
        self.assertEqual(self.call("POST", "/upload", b"MWZ1" + struct.pack("<I", len(preview)) + zlib.compress(preview + b"x"),
            **{"X-MW3DS-Type": "streamz", "X-MW3DS-ID": "0"})[0], 400)
        state = json.loads(self.view("GET", "/api/state")[1])
        self.assertEqual(state["streamVersion"], 4)
        self.assertEqual(self.call("GET", "/next")[1], b"0\nnone\n\n")
        self.assertEqual(self.view("POST", "/api/gamepad", first)[0], 403)

    def test_rgb565_preview_decode(self):
        pixels = bytearray(200 * 240 * 2)
        struct.pack_into("<HH", pixels, 0, 0xF800, 0x07E0)
        packed = b"MWZ2" + struct.pack("<I", len(pixels)) + zlib.compress(pixels, 1)
        expected = bytearray(bmp(200, 240))
        expected[54:60] = bytes((0, 0, 248, 0, 252, 0))
        self.assertEqual(receiver.decode_stream("streamz", packed), bytes(expected))
        self.assertEqual(self.call("POST", "/upload", packed,
            **{"X-MW3DS-Type": "streamz", "X-MW3DS-ID": "0"})[0], 201)
        self.assertEqual(self.view("GET", "/live.bmp"), (200, bytes(expected)))
        self.assertIsNone(receiver.decode_stream("streamz", packed + b"tail"))
        self.assertIsNone(receiver.decode_stream("streamz", packed[:4] + struct.pack("<I", len(pixels) + 2) + packed[8:]))

    def test_viewer_disconnect_and_reconnect_pauses_commands(self):
        headers = {"X-Remote-Pilot-Viewer": "1"}
        receiver.enqueue("console", "getcell")
        pause = json.dumps({"connected": False}).encode()
        self.assertEqual(self.view("POST", "/api/link", pause, **headers)[0], 200)
        self.assertFalse(json.loads(self.view("GET", "/api/state")[1])["linkEnabled"])
        self.assertEqual(self.call("GET", "/next")[1], b"0\nnone\n\n")
        self.assertEqual(self.view("POST", "/api/gamepad", b"{}", **headers)[0], 400)
        self.assertEqual(self.call("POST", "/bug-it", b"report", **{"X-MW3DS-ID": "0"})[0], 201)
        resume = json.dumps({"connected": True}).encode()
        self.assertEqual(self.view("POST", "/api/link", resume, **headers)[0], 200)
        self.assertEqual(self.call("GET", "/next")[1], b"1\nconsole\ngetcell\n")

    def test_lan_viewer_requires_one_session_pairing_code(self):
        class RemoteViewer(receiver.Viewer):
            def setup(self):
                super().setup()
                self.client_address = ("192.168.1.55", 12345)

        server = receiver.ThreadingHTTPServer(("127.0.0.1", 0), RemoteViewer)
        server.lan_enabled = True
        receiver.viewer_pin = "123456"
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        host = f"192.168.1.8:{server.server_port}"

        def call(method, path, body=b"", **headers):
            conn = http.client.HTTPConnection("127.0.0.1", server.server_port, timeout=2)
            conn.request(method, path, body, {"Host": host, "Origin": f"http://{host}", **headers})
            result = conn.getresponse()
            answer = result.status, result.read(), result.getheader("Set-Cookie")
            conn.close()
            return answer

        try:
            self.assertIn(b"Pairing code", call("GET", "/")[1])
            self.assertEqual(call("GET", "/api/state")[0], 403)
            form = {"Content-Type": "application/x-www-form-urlencoded"}
            self.assertEqual(call("POST", "/pair", b"pin=000000", **form)[0], 403)
            status, _, cookie = call("POST", "/pair", b"pin=123456", **form)
            self.assertEqual(status, 303)
            self.assertIn("HttpOnly", cookie)
            self.assertEqual(call("GET", "/api/state", Cookie=cookie.split(";", 1)[0])[0], 200)
            self.assertEqual(call("GET", "/api/state", Host=f"example.com:{server.server_port}")[0], 403)
        finally:
            server.shutdown()
            server.server_close()
            thread.join()

    def reverse_fake(self, response, valid_proof=True, link=None):
        """Exercise the PC-originated wire exchange against a paired fake 3DS."""
        listener = socket.socket()
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        listener.settimeout(3)
        errors = []

        def device():
            try:
                with listener:
                    conn, _ = listener.accept()
                    with conn:
                        conn.settimeout(2)
                        self.assertEqual(conn.recv(13), b"MW3DS1 HELLO\n")
                        nonce = bytes(range(16))
                        proof = hmac.new(bytes.fromhex("a" * 64), nonce + b"server\n", hashlib.sha256).hexdigest().encode()
                        if not valid_proof:
                            proof = b"0" * 64
                        conn.sendall(b"MW3DS1 CHALLENGE " + nonce.hex().encode() + b" " + proof + b"\n")
                        if not valid_proof:
                            self.assertEqual(conn.recv(1), b"")
                            return
                        request = bytearray()
                        while not request.endswith(b"\n"):
                            request += conn.recv(1)
                        prefix, given, action = bytes(request).split(b" ", 2)
                        self.assertEqual(prefix, b"MW3DS1")
                        expected = hmac.new(bytes.fromhex("a" * 64), nonce + action, hashlib.sha256).hexdigest().encode()
                        self.assertTrue(hmac.compare_digest(given, expected))
                        conn.sendall(response)
            except BaseException as exc:
                errors.append(exc)

        thread = threading.Thread(target=device)
        thread.start()
        try:
            with mock.patch.object(receiver, "private_host", lambda value: value):
                result = receiver.reverse_exchange("127.0.0.1", listener.getsockname()[1], link)
        finally:
            thread.join(timeout=3)
        if errors:
            raise errors[0]
        return result

    def test_reverse_pairing_command_result_and_capture(self):
        receiver.last_device_contact = time.monotonic()
        receiver.enqueue("console", "getcell")
        self.assertEqual(self.reverse_fake(b"MW3DS1 result 1 7\nBalmora"), "result")
        with closing(receiver.database()) as db:
            self.assertEqual(db.execute("SELECT state, result FROM tasks WHERE id=1").fetchone(),
                             ("done", "Balmora"))
        preview = bmp(200, 240)
        response = f"MW3DS1 stream 0 {len(preview)}\n".encode() + preview
        self.assertEqual(self.reverse_fake(response), "stream")
        self.assertEqual(receiver.live_frame, preview)
        self.assertEqual(receiver.live_version, 1)
        packed = compressed_preview(preview)
        response = f"MW3DS1 streamz 0 {len(packed)}\n".encode() + packed
        self.assertEqual(self.reverse_fake(response), "streamz")
        self.assertEqual(receiver.live_frame, preview)
        self.assertEqual(receiver.live_version, 2)
        self.assertTrue(receiver.viewer_state()["connected"])

    def test_reverse_reuses_authenticated_socket_for_preview(self):
        listener = socket.socket()
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        listener.settimeout(3)
        errors = []
        nonce = bytes(range(16))
        key = bytes.fromhex("a" * 64)
        packed = compressed_preview(bmp(200, 240))

        def device():
            try:
                with listener:
                    conn, _ = listener.accept()
                    with conn:
                        conn.settimeout(3)
                        self.assertEqual(conn.recv(13), b"MW3DS1 HELLO\n")
                        proof = hmac.new(key, nonce + b"server\n", hashlib.sha256).hexdigest().encode()
                        conn.sendall(b"MW3DS1 CHALLENGE " + nonce.hex().encode() + b" " + proof + b"\n")
                        for sequence in range(3):
                            request = bytearray()
                            while not request.endswith(b"\n"):
                                request += conn.recv(1)
                            prefix, given, action = bytes(request).split(b" ", 2)
                            self.assertEqual(prefix, b"MW3DS1")
                            salt = struct.pack("<I", sequence) if sequence else b""
                            expected = hmac.new(key, nonce + salt + action, hashlib.sha256).hexdigest().encode()
                            self.assertTrue(hmac.compare_digest(given, expected))
                            if sequence < 2:
                                conn.sendall(f"MW3DS1 streamz 0 {len(packed)}\n".encode() + packed)
                            else:
                                self.assertIn(b"console getcell", action)
                                conn.sendall(b"MW3DS1 result 1 7\nBalmora")
                                conn.shutdown(socket.SHUT_WR)
                                self.assertEqual(conn.recv(1), b"")
            except BaseException as exc:
                errors.append(exc)

        thread = threading.Thread(target=device)
        thread.start()
        link = receiver.ReverseLink()
        try:
            host, port = listener.getsockname()
            with mock.patch.object(receiver, "private_host", lambda value: value):
                self.assertEqual(receiver.reverse_exchange(host, port, link), "streamz")
                self.assertIsNotNone(link.conn)
                self.assertEqual(receiver.reverse_exchange(host, port, link), "streamz")
                self.assertEqual(link.sequence, 2)
                receiver.last_device_contact = time.monotonic()
                receiver.enqueue("console", "getcell")
                self.assertEqual(receiver.reverse_exchange(host, port, link), "result")
                self.assertIsNone(link.conn)
                self.assertEqual(receiver.live_version, 2)
        finally:
            link.close()
            thread.join(timeout=4)
        if errors:
            raise errors[0]

    def test_reverse_legacy_socket_closes_after_one_frame(self):
        link = receiver.ReverseLink()
        packed = compressed_preview(bmp(200, 240))
        response = f"MW3DS1 streamz 0 {len(packed)}\n".encode() + packed
        self.assertEqual(self.reverse_fake(response, link=link), "streamz")
        self.assertIsNone(link.conn)

    def test_reverse_rejects_unpaired_device_before_sending_command(self):
        receiver.last_device_contact = time.monotonic()
        receiver.enqueue("console", "getcell")
        with self.assertRaisesRegex(ValueError, "pairing proof failed"):
            self.reverse_fake(b"", valid_proof=False)
        with closing(receiver.database()) as db:
            self.assertEqual(db.execute("SELECT state FROM tasks WHERE id=1").fetchone(), ("queued",))

    def test_reverse_late_capture_completes_cancelled_task(self):
        receiver.last_device_contact = time.monotonic()
        ident = receiver.enqueue("shot", "-")
        receiver.cancel_pending()
        image = bmp(400, 480)
        response = f"MW3DS1 shot {ident} {len(image)}\n".encode() + image
        self.assertEqual(self.reverse_fake(response), "shot")
        with closing(receiver.database()) as db:
            self.assertEqual(db.execute("SELECT state, result FROM tasks WHERE id=?", (ident,)).fetchone(),
                             ("done", "screenshot saved on SD and PC"))
        self.assertEqual(len(list(receiver.CAPTURES.glob(f"shot-{ident}-*.bmp"))), 1)
        # A duplicate queued acknowledgement must not overwrite the saved file result.
        with closing(receiver.database()) as db, db:
            db.execute("UPDATE tasks SET result=? WHERE id=?", ("screenshot saved on SD, queued for PC", ident))
        self.assertEqual(self.reverse_fake(response), "shot")
        with closing(receiver.database()) as db:
            self.assertEqual(db.execute("SELECT result FROM tasks WHERE id=?", (ident,)).fetchone(),
                             ("screenshot saved on SD and PC",))

    def test_reverse_capture_waits_for_file_before_next_command(self):
        receiver.last_device_contact = time.monotonic()
        shot = receiver.enqueue("shot", "-")
        query = receiver.enqueue("console", "getcell")
        queued = b"screenshot saved on SD, queued for PC"
        self.reverse_fake(f"MW3DS1 result {shot} {len(queued)}\n".encode() + queued)
        self.assertEqual(receiver.reverse_action(), (0, "none", "-"))
        with closing(receiver.database()) as db:
            self.assertEqual(db.execute("SELECT state FROM tasks WHERE id=?", (shot,)).fetchone(), ("sent",))
            self.assertEqual(db.execute("SELECT state FROM tasks WHERE id=?", (query,)).fetchone(), ("queued",))
        image = bmp(400, 480)
        self.reverse_fake(f"MW3DS1 shot {shot} {len(image)}\n".encode() + image)
        self.assertEqual(receiver.reverse_action(), (query, "console", "getcell"))

    def test_capture_api_groups_morrowind_screens_and_existing_logs(self):
        headers = {'X-Remote-Pilot-Viewer': '1'}
        response = self.view('POST', '/api/capture', b'{}', **headers)
        self.assertEqual(response[0], 200)
        bundle = json.loads(response[1])
        self.assertEqual(len(bundle['tasks']), 2)
        self.assertEqual(json.loads(self.view('POST', '/api/capture', b'{}', **headers)[1]), bundle)
        for task, kind, body in zip(bundle['tasks'], ['shot', 'report'], [bmp(400, 480), b'existing device logs']):
            self.assertEqual(self.call('GET', '/next')[1].splitlines()[1], kind.encode())
            self.assertEqual(self.call('POST', '/upload', body,
                **{'X-MW3DS-Type': kind, 'X-MW3DS-ID': str(task)})[0], 201)
        state = json.loads(self.view('GET', '/api/state')[1])
        self.assertEqual(state['captures'][0]['id'], bundle['capture'])
        for item in state['captures'][0]['items']:
            self.assertEqual(item['state'], 'done')
            self.assertEqual(self.view('GET', '/captures/' + item['file'])[0], 200)
        self.assertEqual(self.view('GET', '/captures/../token')[0], 404)
        manifest = json.loads((receiver.CAPTURES / f"capture-{bundle['capture']}.json").read_text())
        self.assertEqual(len(manifest['items']), 2)

    def test_shared_touch_coordinates_drag_release_and_live_fairness(self):
        headers = {'X-Remote-Pilot-Viewer':'1'}
        for sample in ({'x':319,'y':239,'down':True}, {'x':70,'y':30,'down':True}):
            self.assertEqual(self.view('POST','/api/touch',json.dumps(sample).encode(),**headers)[0],200)
        self.assertEqual(self.call('GET','/next')[1], b'0\ntouch\nx=70,y=30,down=1\n')
        self.assertEqual(self.view('POST','/api/touch',b'{"x":0,"y":0,"down":false}',**headers)[0],200)
        self.assertEqual(self.call('GET','/next')[1],b'0\ntouch\nx=0,y=0,down=0\n')
        for sample in ({'x':320,'y':0,'down':True}, {'x':0,'y':240,'down':False},
                       {'x':True,'y':0,'down':True}, {'x':0,'y':0,'down':1}):
            self.assertEqual(self.view('POST','/api/touch',json.dumps(sample).encode(),**headers)[0],400)
        # Touch, pad and video each get a turn, even with continuous updates.
        receiver.last_aux = ''; receiver.last_live_input = 'touch'
        receiver.touch_revision += 1; receiver.touch_updated = time.monotonic()
        receiver.pad_revision += 1; receiver.pad_updated = time.monotonic(); receiver.pad_payload='0 1 0 0 0 0'
        receiver.stream_pending = True; receiver.stream_requested=time.monotonic()
        self.assertEqual(receiver.next_live_action().splitlines()[1],b'pad')
        self.assertEqual(receiver.next_live_action().splitlines()[1],b'stream')
        self.assertEqual(receiver.next_live_action().splitlines()[1],b'touch')
        receiver.touch_revision += 1; receiver.touch_updated = time.monotonic()-2
        self.assertEqual(receiver.next_live_action().splitlines()[1],b'none')
        self.assertEqual(self.view('POST','/api/touch',b'{"x":0,"y":0,"down":false}')[0],403)

    def test_halo_shared_touch_uses_plugin_contract(self):
        calls=[]
        class FakeRuntime:
            def status(self): return {'connected':True,'session':True}
            def request(self, kind, payload): calls.append((kind,payload)); return 'queued'
        receiver.plugin_runtimes['halo']=FakeRuntime(); receiver.select_preset('halo')
        for sample in ({'x':100,'y':120,'down':True},{'x':0,'y':0,'down':False}):
            status=self.view('POST','/api/touch',json.dumps(sample).encode(),**{'X-Remote-Pilot-Viewer':'1'})[0]
            self.assertEqual(status,200)
            for _ in range(30):
                if calls and calls[-1][1].endswith('down='+str(int(sample['down']))): break
                time.sleep(.01)
        self.assertEqual(calls,[('touch','x=100,y=120,down=1'),('touch','x=0,y=0,down=0')])

    def test_example_stays_local_and_cannot_send_device_actions(self):
        receiver.enqueue('console','getcell')
        receiver.last_device_contact=time.monotonic()
        receiver.live_frame=bmp(200,240); receiver.live_audio_chunks.append((1,b'\0\0'))
        receiver.select_preset('example')
        state=receiver.viewer_state()
        self.assertFalse(state['connected']); self.assertFalse(state['session'])
        self.assertEqual(state['streamVersion'],0); self.assertEqual(state['tasks'],[])
        self.assertEqual(self.call('GET','/next')[1],b'0\nnone\n\n')
        self.assertEqual(receiver.reverse_action(),(0,'none','-'))
        self.assertEqual(self.view('GET','/live.bmp')[0],404)
        self.assertEqual(self.view('GET','/latest.bmp')[0],404)
        self.assertEqual(self.view('GET','/live-audio.pcm?since=0')[1],b'\0\0\0\0')
        for endpoint in ('touch','gamepad','stream','capture','shot','console','input','report','log','retry','link'):
            self.assertEqual(self.view('POST','/api/'+endpoint,b'{}',**{'X-Remote-Pilot-Viewer':'1'})[0],400)
        class EndLoop(Exception): pass
        with mock.patch.object(receiver.time,'sleep',side_effect=EndLoop), \
             mock.patch.object(receiver,'discover_paired_host') as discover, \
             mock.patch.object(receiver,'reverse_exchange') as exchange:
            with self.assertRaises(EndLoop): receiver.reverse_loop('auto',38765,'192.168.1.2')
            discover.assert_not_called(); exchange.assert_not_called()

    def test_capture_api_halo_missing_log_keeps_screenshot(self):
        class FakeRuntime:
            def status(self): return {'connected': True, 'session': True}
            def request(self, kind, payload): return bmp(400, 480) if kind == 'shot' else ''
        receiver.plugin_runtimes['halo'] = FakeRuntime()
        receiver.select_preset('halo')
        result = receiver.request_capture()
        for _ in range(100):
            bundles = receiver.capture_bundles('halo')
            if all(item['state'] == 'done' for item in bundles[0]['items']): break
            time.sleep(.02)
        self.assertEqual([item['state'] for item in bundles[0]['items']], ['done', 'done'])
        self.assertTrue(bundles[0]['items'][0]['file'])
        self.assertIsNone(bundles[0]['items'][1]['file'])
        self.assertIn('unavailable', bundles[0]['items'][1]['result'])
        self.assertEqual(list(receiver.CAPTURES.glob('halo-log-*.txt')), [])

    def test_reverse_authenticated_body_refreshes_contact_during_long_transfer(self):
        clock = [100.0]
        connect = socket.create_connection
        class ProgressSocket:
            def __init__(self, conn): self.conn = conn
            def __getattr__(self, name): return getattr(self.conn, name)
            def __enter__(self): return self
            def __exit__(self, *args): self.conn.close()
            def recv(self, size):
                value = self.conn.recv(size)
                if size > 1 and value:
                    self_test.assertTrue(receiver.device_connected())
                    clock[0] += .5
                return value
        self_test = self
        fake_time = SimpleNamespace(monotonic=lambda: clock[0], sleep=time.sleep)
        receiver.last_device_contact = clock[0]
        with mock.patch.object(receiver, 'time', fake_time), \
             mock.patch.object(receiver.socket, 'create_connection', lambda *a, **k: ProgressSocket(connect(*a, **k))):
            image = bmp(400, 480)
            self.reverse_fake(f'MW3DS1 shot 0 {len(image)}\n'.encode() + image)
            self.assertGreater(clock[0], 108)
            self.assertTrue(receiver.device_connected())

    def test_reverse_device_timing_is_bounded_fresh_and_preset_scoped(self):
        sample = {'fps': 23.5, 'frameMs': 42.55, 'workMs': 38.25,
                  'cpuMs': 10, 'gpuMs': 15, 'linearFreeKb': 18000,
                  'heapUsedKb': 42000, 'timestampMs': 1791995000000}
        body = json.dumps(sample).encode()
        receiver.last_device_contact = time.monotonic()
        self.assertFalse(receiver.viewer_state()['perfEnabled'])
        self.assertEqual(self.view('POST', '/api/perf', b'{}', **{'X-Remote-Pilot-Viewer':'1'})[0], 400)
        self.assertEqual(self.view('POST', '/api/performance', b'{"preset":"morrowind","enabled":true}', **{'X-Remote-Pilot-Viewer':'1'})[0], 200)
        self.assertTrue(receiver.viewer_state()['perfEnabled'])
        self.assertEqual(self.view('POST', '/api/perf', b'{}', **{'X-Remote-Pilot-Viewer':'1'})[0], 200)
        self.assertEqual(receiver.next_live_action(), b'0\nperf\n-\n')
        self.assertEqual(self.view('POST', '/api/perf', b'{}', **{'X-Remote-Pilot-Viewer':'1'})[0], 200)
        self.assertEqual(receiver.next_live_action(), b'0\nnone\n\n')
        receiver.perf_requested -= 2
        self.assertEqual(self.view('POST', '/api/perf', b'{}', **{'X-Remote-Pilot-Viewer':'1'})[0], 200)
        self.assertEqual(self.reverse_fake(b'MW3DS1 none 0 0\n'), 'none')
        self.assertTrue(receiver.device_connected()) # older devices ignore the optional action
        self.reverse_fake(f'MW3DS1 perf 0 {len(body)}\n'.encode() + body)
        state = receiver.viewer_state()
        self.assertEqual(state['perf']['fps'], 23.5)
        self.assertEqual(state['perf']['workMs'], 38.25)
        self.assertEqual(state['perf']['source'], 'device')
        self.assertEqual(state['streamVersion'], 0)
        self.assertEqual(list(receiver.CAPTURES.iterdir()), [])
        receiver.device_perf_at -= 6
        self.assertIsNone(receiver.viewer_state()['perf'])
        receiver.device_perf_at = time.monotonic()
        self.assertEqual(self.view('POST', '/api/performance', b'{"preset":"morrowind","enabled":false}', **{'X-Remote-Pilot-Viewer':'1'})[0], 200)
        self.assertFalse(receiver.perf_pending)
        self.assertIsNone(receiver.viewer_state()['perf'])
        for value in (b'{"preset":"morrowind","enabled":1}', b'{"preset":"../escape","enabled":true}'):
            self.assertEqual(self.view('POST', '/api/performance', value, **{'X-Remote-Pilot-Viewer':'1'})[0], 400)
        receiver.select_preset('example')
        self.assertIsNone(receiver.viewer_state()['perf'])
        for name, number in [('fps', -1), ('workMs', float('nan')),
                             ('frameMs', float('inf')), ('timestampMs', True)]:
            with self.assertRaises(ValueError):
                receiver.telemetry_api.decode_morrowind(json.dumps({**sample, name: number}).encode())
        for value in (b'[]', b'{}', b'broken', b'x' * 1025):
            with self.assertRaises(ValueError):
                receiver.telemetry_api.decode_morrowind(value)

    def test_reverse_mode_requires_explicit_one_boot_session(self):
        with self.assertRaises(ValueError):
            receiver.setup("192.168.1.10", 38763, reverse=True)
        receiver.setup("192.168.1.10", 38763, session=True, reverse=True)
        config = receiver.CONFIG.read_text(encoding="ascii")
        self.assertIn("session=on\n", config)
        self.assertIn("mode=reverse\n", config)
        receiver.last_device_contact = 0.0
        with self.assertRaisesRegex(ValueError, "not connected"):
            receiver.enqueue("console", "getcell")
        receiver.last_device_contact = time.monotonic()
        receiver.enqueue("console", "getcell")
        receiver.cancel_pending()
        with closing(receiver.database()) as db:
            self.assertEqual(db.execute("SELECT state FROM tasks WHERE id=1").fetchone(), ("cancelled",))

    def test_discovery_selects_only_paired_device_and_caches_it(self):
        attempts = []
        def probe(host, port, token, timeout=0.8):
            attempts.append(host)
            return host == "192.168.42.2" and port == 38763 and token == "a" * 64
        with mock.patch.object(receiver, "paired_challenge", side_effect=probe):
            found = receiver.discover_paired_host("192.168.42.1", 38763, "a" * 64,
                                                  "192.168.42.0/30")
        self.assertEqual(found, "192.168.42.2")
        self.assertEqual(json.loads(receiver.LAST_DEVICE.read_text())["host"], found)
        self.assertIn(found, attempts)
        with mock.patch.object(receiver, "paired_challenge", side_effect=probe):
            self.assertEqual(receiver.discover_paired_host("192.168.42.1", 38763, "a" * 64,
                                                           "192.168.42.0/30"), found)
        self.assertEqual(attempts[-1], found)

    def test_discovery_rejects_public_or_unbounded_network(self):
        with self.assertRaises(ValueError):
            receiver.discover_paired_host("192.168.42.1", 38763, "a" * 64,
                                          "8.8.8.0/24")
        with self.assertRaises(ValueError):
            receiver.discover_paired_host("192.168.42.1", 38763, "a" * 64,
                                          "10.0.0.0/8")

    def test_discovery_returns_without_waiting_for_unrelated_hosts(self):
        def probe(host, port, token, timeout=0.8):
            if host == "192.168.42.2":
                return True
            time.sleep(0.4)
            return False
        started = time.monotonic()
        with mock.patch.object(receiver, "paired_challenge", side_effect=probe):
            self.assertEqual(receiver.discover_paired_host("192.168.42.1", 38763, "a" * 64,
                                                           "192.168.42.0/29"), "192.168.42.2")
        self.assertLess(time.monotonic() - started, 0.3)

    def test_reverse_receiver_uses_current_pc_lan_after_moving_checkout(self):
        with mock.patch.object(receiver, "local_pc_host", return_value="192.168.42.7"):
            self.assertEqual(receiver.serving_pc_host(None, "192.168.86.21", True), "192.168.42.7")
            self.assertEqual(receiver.serving_pc_host(None, None, False), "192.168.42.7")
        with mock.patch.object(receiver, "local_pc_host", side_effect=ValueError("No private LAN")):
            self.assertIsNone(receiver.serving_pc_host(None, "192.168.86.21", True, offline_ok=True))
            self.assertIsNone(receiver.serving_pc_host(None, None, False, offline_ok=True))
            with self.assertRaises(ValueError):
                receiver.serving_pc_host(None, "192.168.86.21", True)
        self.assertEqual(receiver.serving_pc_host("192.168.42.8", "192.168.86.21", True),
                         "192.168.42.8")
        self.assertEqual(receiver.serving_pc_host(None, "192.168.86.21", False), "192.168.86.21")

    def test_reverse_receiver_waits_offline_then_discovers_on_new_lan(self):
        clock = [3.0]
        receiver.SECRET.write_text("a" * 64, encoding="ascii")
        def sleep(seconds):
            clock[0] += seconds
            if clock[0] > 12:
                raise AssertionError("Receiver did not retry when LAN appeared")
        with mock.patch.object(receiver, "cancel_pending"), \
                mock.patch.object(receiver.time, "monotonic", side_effect=lambda: clock[0]), \
                mock.patch.object(receiver.time, "sleep", side_effect=sleep), \
                mock.patch.object(receiver, "local_pc_host", side_effect=[ValueError("offline"), "192.168.42.21"]), \
                mock.patch.object(receiver, "refresh_network_adapters") as refresh, \
                mock.patch.object(receiver, "discover_paired_host", return_value="192.168.42.245") as discover, \
                mock.patch.object(receiver, "reverse_exchange", side_effect=KeyboardInterrupt):
            with self.assertRaises(KeyboardInterrupt):
                receiver.reverse_loop("auto", 38763, None, auto_pc_host=True)
        refresh.assert_called_once_with("192.168.42.21")
        discover.assert_called_once_with("192.168.42.21", 38763, "a" * 64, None)


if __name__ == "__main__":
    unittest.main()

