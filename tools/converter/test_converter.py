"""Exercise packaging failure paths, CIA validation, and private-output boundaries."""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_job as job

spec = importlib.util.spec_from_file_location("repository_privacy", job.ROOT / "tools/repository/privacy.py")
privacy = importlib.util.module_from_spec(spec)
spec.loader.exec_module(privacy)


def fake_cia(path, title=job.MAIN_TITLE, real_icon=False):
    head, cert, ticket, tmd = 0x2020, 64, 64, 64
    exefs = bytearray(0x5000)
    for i, name in enumerate((".code", "icon", "banner")):
        payload = (name + "-fixture").encode()
        if name == 'icon' and real_icon:
            payload = bytearray(0x36C0)
            payload[:4] = b'SMDH'
            # A different solid color in each 8x8 tile catches tile-row mixups.
            for tile in range(36):
                color = (0xF800, 0x07E0, 0x001F)[tile % 3]
                for pixel in range(64):
                    struct.pack_into('<H', payload, 0x24C0 + (tile * 64 + pixel) * 2, color)
        off = (0, 512, 0x4000)[i]
        exefs[i * 16:i * 16 + 8] = name.encode().ljust(8, b"\0")
        struct.pack_into("<II", exefs, i * 16 + 8, off, len(payload))
        exefs[512 + off:512 + off + len(payload)] = payload
        exefs[0xC0 + (9 - i) * 32:0xE0 + (9 - i) * 32] = hashlib.sha256(payload).digest()
    ncch = bytearray(512)
    ncch[0x100:0x104] = b"NCCH"
    ncch[0x18F] = 4
    struct.pack_into("<Q", ncch, 0x118, int(title, 16))
    struct.pack_into("<II", ncch, 0x1A0, 1, len(exefs) // 512)
    content = ncch + exefs
    start = sum((n + 63) & ~63 for n in (head, cert, ticket, tmd))
    data = bytearray(start) + content
    struct.pack_into("<IHHIIIIQ", data, 0, head, 0, 0, cert, ticket, tmd, 0, len(content))
    path.write_bytes(data)


class ConverterTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.cia = self.root / "engine.cia"
        fake_cia(self.cia)
        self.data = self.root / "data"
        for name in ("READY.txt", "game.json", "load-order.json", "game_objects_0.json", "cells/skel_0.skl"):
            path = self.data / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("fixture", encoding="utf-8")

    def test_cia_artwork_and_exact_copy(self):
        info = job.cia_info(self.cia)
        self.assertEqual(info["title_id"], job.MAIN_TITLE)
        self.assertEqual(set(info["exefs_sha256"]), {".code", "icon", "banner"})
        output = self.root / "package"
        job.assemble(self.data, self.cia, output, info)
        self.assertEqual(self.cia.read_bytes(), (output / "cias/MW3DS-Latest.cia").read_bytes())
        self.assertTrue((output / "READY.txt").exists())
        self.assertFalse((output / "INCOMPLETE.txt").exists())
        receipt = (output / "package.json").read_text()
        self.assertNotIn(str(self.root), receipt)
        self.assertEqual(privacy.content_issues(receipt.encode()), [])
        with self.assertRaisesRegex(ValueError, "never overwritten"):
            job.assemble(self.data, self.cia, output, info)

    def test_truncated_and_wrong_title(self):
        self.cia.write_bytes(self.cia.read_bytes()[:-1])
        with self.assertRaisesRegex(ValueError, "Truncated"):
            job.cia_info(self.cia)

    def test_actual_home_icon_pixels(self):
        fake_cia(self.cia, real_icon=True)
        ppm = job.home_icon_ppm(self.cia)
        self.assertTrue(ppm.startswith(b'P6\n48 48\n255\n'))
        pixels = ppm.split(b'\n', 3)[3]
        self.assertEqual(len(pixels), 48 * 48 * 3)
        self.assertEqual(pixels[:3], bytes((255, 0, 0)))
        self.assertEqual(pixels[8 * 3:8 * 3 + 3], bytes((0, 255, 0)))
        self.assertEqual(pixels[16 * 3:16 * 3 + 3], bytes((0, 0, 255)))
        self.cia.write_bytes(self.cia.read_bytes()[:100])
        with self.assertRaises(ValueError):
            job.home_icon_ppm(self.cia)
        fake_cia(self.cia, "000400000F3D5100")
        with self.assertRaisesRegex(ValueError, "test title"):
            job.cia_info(self.cia)

    def test_corrupt_code_and_changed_cia(self):
        info = job.cia_info(self.cia)
        data = bytearray(self.cia.read_bytes())
        start = sum((n + 63) & ~63 for n in (0x2020, 64, 64, 64))
        data[start + 1024] ^= 1
        self.cia.write_bytes(data)
        with self.assertRaisesRegex(ValueError, "checksum"):
            job.cia_info(self.cia)
        with self.assertRaisesRegex(ValueError, "changed"):
            job.assemble(self.data, self.cia, self.root / "bad", info)
        self.assertFalse((self.root / "bad").exists())

    def test_incomplete_data_rejected(self):
        (self.data / "INCOMPLETE.txt").touch()
        with self.assertRaisesRegex(ValueError, "not completed"):
            job.assemble(self.data, self.cia, self.root / "bad", job.cia_info(self.cia))
        self.assertFalse((self.root / "bad").exists())

    def test_copy_failure_stays_incomplete(self):
        output = self.root / "partial"
        with patch.object(job.shutil, "copyfile", side_effect=OSError("disk full")):
            with self.assertRaises(OSError):
                job.assemble(self.data, self.cia, output, job.cia_info(self.cia))
        self.assertTrue((output / "INCOMPLETE.txt").exists())
        self.assertFalse((output / "READY.txt").exists())

    def test_state_and_output_cannot_be_in_git(self):
        checkout = self.root / "checkout"
        checkout.mkdir()
        (checkout / ".git").write_text("gitdir: fixture")
        with self.assertRaisesRegex(ValueError, "Git checkout"):
            job.validate_destination(checkout / "export")
        with patch.dict(os.environ, {"LOCALAPPDATA": str(checkout)}):
            with self.assertRaisesRegex(ValueError, "Git checkout"):
                job.state_dir()

    def test_fresh_pc_selection_reaches_goty_validation_without_env(self):
        # A child process avoids cached converter imports and inherited .env.
        code = (
            "import os, sys; from pathlib import Path; "
            "sys.path.insert(0, sys.argv[1]); "
            "os.environ.pop('MW3DS_MORROWIND_DIR', None); "
            "import build_job, envfile; envfile.load=lambda:None; "
            "build_job.run_job(Path(sys.argv[2]), None, Path('fixture.cia'), "
            "Path(sys.argv[2])/'new-output', [], True, print)"
        )
        # envfile lives beside the original converter and must import without
        # loading project-local settings for this fresh-PC check.
        environment = os.environ.copy()
        environment.pop('MW3DS_MORROWIND_DIR', None)
        environment['PYTHONPATH'] = str(job.ROOT / 'tools/convert')
        result = subprocess.run([sys.executable, '-c', code,
                                 str(Path(__file__).resolve().parent), str(self.root)],
                                env=environment, capture_output=True, text=True, timeout=20)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('Select the Morrowind GOTY installation folder', result.stderr)
        self.assertNotIn('MW3DS_MORROWIND_DIR is not set', result.stderr)

    def test_log_redaction(self):
        home = "C:" + "\\Users\\" + "Example Person"
        line = home + "\\Games\\Morrowind file https://example.invalid/?token=fixture"
        result = job.redact(line, {home: "<HOME>"})
        self.assertNotIn(home, result)
        self.assertNotIn("token=", result)

    def test_privacy_detects_without_echoing(self):
        fixtures = ["C:" + "\\Users\\" + "Example Person\\private",
                    "/home/" + "example/private", "\\\\" + "example-host\\share",
                    "ghp_" + "a" * 36, "sk-" + "a" * 30,
                    "-----BEGIN " + "PRIVATE KEY-----",
                    "https://" + "user:password@example.invalid"]
        for fixture in fixtures:
            issues = privacy.content_issues(fixture.encode())
            self.assertTrue(issues, fixture)
            self.assertNotIn(fixture, str(issues))
        self.assertIsNotNone(privacy.path_issue("quick.omwsave.meta.json"))
        self.assertIsNotNone(privacy.path_issue("tools/converter/settings.json"))
        self.assertFalse(privacy.content_issues(b"A generic game folder and your own installer."))


if __name__ == "__main__":
    unittest.main()
