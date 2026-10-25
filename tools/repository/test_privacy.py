"""Verify the upload gate inspects staged bytes and deleted historical secrets."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent


class PrivacyGateTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="converter-policy-")
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.git("init", "-q")
        self.git("config", "user.name", "Policy Test")
        self.git("config", "user.email", "policy@example.invalid")
        target = self.root / "tools/repository"
        target.mkdir(parents=True)
        for name in ("check_source.py", "privacy.py"):
            shutil.copyfile(HERE / name, target / name)
        for name in ("LICENSE", "NOTICE.md", "SECURITY.md", "VISIBILITY_POLICY.md", "AGENTS.md",
                     "third_party/LuaJIT-COPYRIGHT.txt"):
            path = self.root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text("Synthetic policy fixture.\n", encoding="utf-8")
        (self.root / "REPOSITORY_POLICY.json").write_text(json.dumps({"display_name": "Policy test"}), encoding="utf-8")
        self.git("add", ".")
        self.assertEqual(self.audit().returncode, 0)
        self.git("commit", "-qm", "Clean fixture")

    def git(self, *args):
        return subprocess.run(["git", *args], cwd=self.root, check=True, capture_output=True)

    def audit(self, *args):
        return subprocess.run([sys.executable, "tools/repository/check_source.py", *args],
                              cwd=self.root, text=True, capture_output=True)

    def test_staged_personal_path_is_rejected_even_when_worktree_is_clean(self):
        secret = "C:" + "\\Users\\" + "Example Person\\private"
        note = self.root / "note.txt"
        note.write_text(secret, encoding="utf-8")
        self.git("add", "note.txt")
        note.write_text("Clean working copy.\n", encoding="utf-8")
        result = self.audit()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("personal Windows path", result.stderr)
        self.assertNotIn(secret, result.stderr)

    def test_forced_private_settings_are_rejected(self):
        (self.root / ".gitignore").write_text("settings.json\n", encoding="utf-8")
        (self.root / "settings.json").write_text("{}", encoding="utf-8")
        self.git("add", "-f", "settings.json")
        self.assertNotEqual(self.audit().returncode, 0)

    def test_deleted_historical_credential_is_still_rejected(self):
        secret = "ghp_" + "a" * 36
        note = self.root / "note.txt"
        note.write_text(secret, encoding="utf-8")
        self.git("add", "note.txt")
        self.git("commit", "-qm", "Synthetic secret fixture")
        self.git("rm", "note.txt")
        self.git("commit", "-qm", "Remove fixture")
        self.assertEqual(self.audit().returncode, 0)
        result = self.audit("--history")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Private historical content", result.stderr)
        self.assertNotIn(secret, result.stderr)


if __name__ == "__main__":
    unittest.main()
