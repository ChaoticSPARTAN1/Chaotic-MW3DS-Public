"""Reject private state and recognizable personal paths/secrets without echoing them."""
from pathlib import PurePosixPath
import re

PRIVATE_SUFFIXES = {".omwsave", ".ess", ".log", ".p12", ".pfx", ".sqlite", ".db"}
PRIVATE_NAMES = {"settings.json", "pairing.json", "paired-device.json", "credentials.json",
                 "secrets.json", "converter.log", "known_hosts", "id_rsa", "id_ed25519"}
PATTERNS = (
    ("personal Windows path", re.compile(r"(?i)\b[a-z]:[\\/]+(?:users|documents and settings)[\\/]+[^\s\"<>]+")),
    ("personal home path", re.compile(r"(?<![\w])/(?:home|Users)/[A-Za-z0-9_.-]+/[^\s\"<>]*")),
    ("network share path", re.compile(r"(?<![\\\w])\\\\[A-Za-z0-9][A-Za-z0-9_.-]*\\[^\s\\\"<>]+")),
    ("GitHub credential", re.compile(r"\b(?:gh[pousr]_[A-Za-z0-9]{20,}|github_pat_[A-Za-z0-9_]{25,})\b")),
    ("API credential", re.compile(r"\bsk-(?:proj-|svcacct-)?[A-Za-z0-9_-]{24,}\b")),
    ("AWS credential", re.compile(r"\b(?:AKIA|ASIA)[A-Z0-9]{16}\b")),
    ("private key", re.compile(r"-----BEGIN (?:[A-Z0-9]+ )?PRIVATE KEY-----")),
    ("URL with credentials", re.compile(r"https?://[^\s/:]+:[^\s/@]+@", re.I)),
    ("bearer credential", re.compile(r"\bBearer\s+[A-Za-z0-9_.-]{24,}", re.I)),
)


def path_issue(name: str) -> str | None:
    path = PurePosixPath(name.replace("\\", "/"))
    if path.suffix.casefold() in PRIVATE_SUFFIXES or path.name.casefold() in PRIVATE_NAMES:
        return "private settings, saves, logs or credentials"
    if ".omwsave." in path.name.casefold():
        return "OpenMW save sidecar"
    return None


def content_issues(data: bytes) -> list[str]:
    try:
        text = data.decode("utf-8-sig")
    except UnicodeDecodeError:
        return ["non-text content"]
    return [label for label, pattern in PATTERNS if pattern.search(text)]
