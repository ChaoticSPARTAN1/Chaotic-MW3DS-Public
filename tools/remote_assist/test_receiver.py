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
from unittest import mock
import zlib

import receiver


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
        receiver.local()
        receiver.SECRET.write_text("a" * 64)
        receiver.CONFIG.write_text("session=on\n")
        receiver.live_frame = b""
        receiver.live_version = 0
        receiver.live_audio = b""
        receiver.live_audio_version = 0
        receiver.live_audio_chunks.clear()
        receiver.pad_payload = ""
        receiver.pad_revision = receiver.pad_delivered = 0
        receiver.pad_updated = 0.0
        receiver.stream_pending = False
        receiver.stream_requested = 0.0
        receiver.last_aux = ""
        receiver.link_enabled = True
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

    def test_recover_sd_pairing_preserves_key_and_arms_pc_only(self):
        sd = Path(self.temp.name) / "sd-receiver.cfg"
        sd.write_text("host=192.168.86.21\nport=38763\ntoken=" + "a" * 64
                      + "\nsession=off\nmode=reverse\n", encoding="ascii")
        receiver.recover_sd(sd)
        self.assertEqual(receiver.SECRET.read_text(encoding="ascii"), "a" * 64)
        self.assertIn("session=on", receiver.CONFIG.read_text(encoding="ascii"))
        self.assertIn("session=off", sd.read_text(encoding="ascii"))
        self.assertTrue(receiver.receiver_on())
        sd.write_text(sd.read_text(encoding="ascii").replace("a" * 64, "b" * 64), encoding="ascii")
        with self.assertRaisesRegex(ValueError, "different 3DS"):
            receiver.recover_sd(sd)
        self.assertEqual(receiver.SECRET.read_text(encoding="ascii"), "a" * 64)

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
        status, body = self.view("POST", "/api/console", command, **{"X-MW3DS-Viewer": "1", "Origin": "http://evil.invalid"})
        self.assertEqual(status, 403)
        status, body = self.view("POST", "/api/console", command, **{"X-MW3DS-Viewer": "1"})
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body)["id"], 1)
        self.assertEqual(self.call("GET", "/next")[1], b"1\nconsole\ngetcell\n")
        bad_input = json.dumps({"buttons": "HOME", "frames": 1}).encode()
        self.assertEqual(self.view("POST", "/api/input", bad_input, **{"X-MW3DS-Viewer": "1"})[0], 400)

    def test_live_preview_and_coalesced_gamepad(self):
        headers = {"X-MW3DS-Viewer": "1"}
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
        headers = {"X-MW3DS-Viewer": "1"}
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
        # The 3DS may report "queued for PC" before the file arrives.
        with closing(receiver.database()) as db, db:
            db.execute("UPDATE tasks SET result=? WHERE id=?", ("screenshot saved on SD, queued for PC", ident))
        self.assertEqual(self.reverse_fake(response), "shot")
        with closing(receiver.database()) as db:
            self.assertEqual(db.execute("SELECT result FROM tasks WHERE id=?", (ident,)).fetchone(),
                             ("screenshot saved on SD and PC",))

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


if __name__ == "__main__":
    unittest.main()
