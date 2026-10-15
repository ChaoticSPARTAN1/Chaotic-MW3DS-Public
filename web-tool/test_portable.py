"""Verify that the portable archive works after extraction away from the repository."""

import hashlib
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
from urllib.request import Request, urlopen
from zipfile import ZipFile

from build_portable import build


def get(url):
    with urlopen(url, timeout=2) as response:
        assert response.status == 200
        return response.read()


def main():
    with tempfile.TemporaryDirectory(prefix="remote-pilot-portable-") as temp:
        root = Path(temp)
        first, second = root / "one.zip", root / "two.zip"
        build(first)
        build(second)
        assert first.read_bytes() == second.read_bytes(), "bundle is not reproducible"
        with ZipFile(first) as archive:
            names = archive.namelist()
            assert names and all(name.startswith("RemotePilot/") for name in names)
            assert not any("/local/" in name or "__pycache__" in name or name.endswith(".pyc")
                           for name in names)
            manifest = json.loads(archive.read("RemotePilot/bundle-manifest.json"))
            assert manifest["presets"] == ["example", "morrowind", "halo"]
            assert set(names) == {"RemotePilot/" + name for name in manifest["files"]} \
                | {"RemotePilot/bundle-manifest.json"}
            for name, info in manifest["files"].items():
                content = archive.read("RemotePilot/" + name)
                assert len(content) == info["size"]
                assert hashlib.sha256(content).hexdigest() == info["sha256"]
            archive.extractall(root / "moved")
        app = root / "moved/RemotePilot"
        assert not (app / "local").exists(), "bundle copied private state"
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        env = os.environ.copy()
        env.pop("PYTHONPATH", None)
        # Force the extracted process to see no private LAN. The local viewer
        # must still start so a carried bundle works before Wi-Fi is connected.
        offline_launch = ("import runpy,socket,sys; "
                          "socket.gethostbyname_ex=lambda host:(host,[],['127.0.0.1']); "
                          "sys.path.insert(0,sys.argv[1]); script=sys.argv[2]; "
                          "sys.argv=sys.argv[2:]; runpy.run_path(script,run_name='__main__')")
        process = subprocess.Popen([sys.executable, "-c", offline_launch, str(app),
                                    str(app / "receiver.py"), "serve", "--viewer-port", str(port)], cwd=root, env=env,
                                   stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        base = f"http://127.0.0.1:{port}"
        try:
            deadline = time.monotonic() + 20
            while True:
                if process.poll() is not None:
                    raise AssertionError("extracted receiver exited: " + process.stdout.read())
                try:
                    state = json.loads(get(base + "/api/state"))
                    break
                except OSError:
                    if time.monotonic() >= deadline:
                        raise AssertionError("extracted receiver did not serve within 20 seconds")
                    time.sleep(0.1)
            assert not state["connected"]
            assert state["discovery"] == 'local example'
            presets = json.loads(get(base + "/api/presets"))
            assert [preset["id"] for preset in presets["presets"]] == ["example", "morrowind", "halo"]
            assert b"Remote Pilot" in get(base + "/")
            assert get(base + "/viewer.js") and get(base + "/viewer.css")
            assert get(base + "/presets/halo/theme.css")
            request = Request(base + "/api/preset", json.dumps({"id": "halo"}).encode(),
                              {"Content-Type": "application/json", "X-Remote-Pilot-Viewer": "1"},
                              method="POST")
            with urlopen(request, timeout=2) as response:
                assert json.load(response)["selected"] == "halo"
            assert json.loads(get(base + "/api/catalog"))
        finally:
            process.terminate()
            process.wait(timeout=5)
            process.stdout.close()
        print("portable archive: reproducible, private data excluded, offline extracted viewer PASS")


if __name__ == "__main__":
    main()
