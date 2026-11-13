"""Bounded, non-executing OpenMW save reader.

Format definitions checked against OpenMW 4e718b500ffee6657db90297d7b8a08a57d439bc,
components/esm3 and components/lua/serialization.cpp (GPL-3.0-or-later).
This module reads data only; it never executes embedded Lua or edits its input.
Currently accepts FORM 27..34. Later numeric Lua script IDs require an additional
configuration mapping and are refused rather than silently misidentified.
"""
from __future__ import annotations
from dataclasses import dataclass
from pathlib import Path
import math
import struct


class FormatError(ValueError):
    pass


def unpack(fmt, data):
    if len(data) != struct.calcsize(fmt):
        raise FormatError(f"Expected {struct.calcsize(fmt)} bytes for {fmt}, got {len(data)}")
    values = struct.unpack(fmt, data)
    if any(isinstance(x, float) and not math.isfinite(x) for x in values):
        raise FormatError("Non-finite numeric value")
    return values[0] if len(values) == 1 else values


def text(data):
    return data.rstrip(b"\0").decode("utf-8", errors="strict")


def refid(data):
    if not data:
        raise FormatError("Empty serialized RefId")
    kind, value = data[0], data[1:]
    if kind == 0 and not value:
        return ""
    if kind == 1:
        if len(value) < 4:
            raise FormatError("Truncated sized RefId")
        size = unpack("<I", value[:4])
        if size != len(value) - 4:
            raise FormatError("Invalid sized RefId length")
        return text(value[4:]).lower()
    if kind == 2:
        return text(value).lower()
    if kind == 3:
        return ("form", *unpack("<Ii", value))
    if kind == 4:
        return f"generated:{unpack('<Q', value)}"
    if kind == 5:
        if len(value) != 8:
            raise FormatError("Invalid index RefId")
        return ("index", value[:4].decode("ascii"), unpack("<I", value[4:]))
    if kind == 6:
        return ("exterior", *unpack("<ii", value))
    raise FormatError(f"Unsupported RefId kind/size {kind}/{len(value)}")


@dataclass
class Record:
    tag: str
    subs: list[tuple[str, bytes]]
    flags: int = 0

    def first(self, tag, default=None):
        return next((b for t, b in self.subs if t == tag), default)

    def all(self, tag):
        return [b for t, b in self.subs if t == tag]


def records(path, wanted=None):
    """TES3 framing shared by content files and OpenMW saves, with strict sizes."""
    path = Path(path)
    size = path.stat().st_size
    if size > 512 * 1024 * 1024:
        raise FormatError("Input exceeds 512 MiB limit")
    with path.open("rb") as f:
        while f.tell() < size:
            header = f.read(16)
            if len(header) != 16:
                raise FormatError("Truncated record header")
            tag, n, _, flags = struct.unpack("<4sIII", header)
            tag = tag.decode("ascii")
            if n > 128 * 1024 * 1024 or n > size - f.tell():
                raise FormatError(f"Invalid {tag} record length")
            if wanted is not None and tag not in wanted:
                f.seek(n, 1)
                continue
            data, out, at = f.read(n), [], 0
            while at < len(data):
                if len(data) - at < 8:
                    raise FormatError(f"Truncated {tag} subrecord header")
                sub, count = struct.unpack_from("<4sI", data, at)
                at += 8
                if count > len(data) - at:
                    raise FormatError(f"Invalid {tag}/{sub!r} subrecord length")
                out.append((sub.decode("ascii"), data[at:at + count]))
                at += count
            yield Record(tag, out, flags)


class Cursor:
    def __init__(self, subs):
        self.subs, self.at = subs, 0

    def is_(self, tag):
        return self.at < len(self.subs) and self.subs[self.at][0] == tag

    def take(self, tag):
        if not self.is_(tag):
            got = self.subs[self.at][0] if self.at < len(self.subs) else "end"
            raise FormatError(f"Expected {tag}, got {got} at subrecord {self.at}")
        data = self.subs[self.at][1]
        self.at += 1
        return data

    def optional(self, tag, default=None):
        return self.take(tag) if self.is_(tag) else default

    def number(self, tag, fmt="<i", default=0):
        data = self.optional(tag)
        return default if data is None else unpack(fmt, data)

    def locals(self):
        out = {}
        while self.is_("LOCA"):
            name = text(self.take("LOCA")).lower()
            if name in out:
                raise FormatError("Duplicate local variable")
            if self.is_("INTV"):
                out[name] = unpack("<i", self.take("INTV"))
            elif self.is_("STTV"):
                out[name] = unpack("<h", self.take("STTV"))
            else:
                out[name] = unpack("<f", self.take("FLTV"))
        return out

    def lua(self):
        out = []
        while self.is_("LUAS"):
            item = {"path": text(self.take("LUAS")), "data": self.optional("LUAD", b""), "timers": []}
            while self.is_("LUAT"):
                timer = {"raw": self.take("LUAT"), "callback": text(self.take("LUAC")), "data": self.optional("LUAD", b"")}
                item["timers"].append(timer)
            out.append(item)
        return out

    def stat(self):
        return {"base": unpack("<f", self.take("STBA")), "mod": self.number("STMO", "<f"),
                "current": self.number("STCU", "<f"), "damage": self.number("STDF", "<f"),
                "progress": self.number("STPR", "<f")}


def object_state(c):
    """ObjectState prefix; actor/inventory-specific state remains in the cursor."""
    out = {"refnum": unpack("<Ii", c.take("FRMR")), "id": refid(c.take("NAME")),
           "enabled": 1, "count": 1, "locals": {}, "lua": []}
    scalar = {"XSCL": ("scale", "<f"), "INDX": ("faction_rank", "<i"), "XCHG": ("charge", "<f"),
              "INTV": ("condition", "<i"), "NAM9": ("count", "<i"), "FLTV": ("lock", "<i"),
              "UNAM": ("blocked", "<b")}
    ids = {"ANAM": "owner", "XSOL": "soul", "CNAM": "faction", "KNAM": "key", "TNAM": "trap"}
    while c.at < len(c.subs):
        t = c.subs[c.at][0]
        if t in scalar:
            key, fmt = scalar[t]; out[key] = unpack(fmt, c.take(t))
        elif t in ids:
            out[ids[t]] = refid(c.take(t))
        elif t in ("DATA", "DODT"):
            out["pos" if t == "DATA" else "door_dest"] = unpack("<6f", c.take(t))
        elif t in ("BNAM", "DNAM"):
            out[t] = text(c.take(t))
        elif t in ("DELE", "NAM0"):
            c.take(t); out["deleted"] = t == "DELE"
        else:
            break
    if c.number("HLOC", "<b"):
        out["locals"] = c.locals()
    out["lua"] = c.lua()
    out["enabled"] = c.number("ENAB", "<b", 1)
    if c.is_("COUN"): # legacy ObjectState count
        out["count"] = c.number("COUN")
    if c.is_("POS_"):
        out["pos"] = unpack("<6f", c.take("POS_"))
    out["flags"] = c.number("FLAG")
    while c.is_("ANIS"):
        c.take("ANIS"); c.optional("TIME"); c.optional("ABST"); c.take("COUN")
    out["custom"] = c.number("HCUS", "<b", 1)
    return out


def inventory(c):
    items = []
    while c.is_("IOBJ"):
        c.take("IOBJ"); items.append(object_state(c))
    count = c.number("ICNT", "<I")
    if count > 100000:
        raise FormatError("Excessive inventory count")
    for _ in range(count):
        items.append(object_state(c))
    # Old levelled map is retained in the report, never confused with worn rows.
    while c.is_("LEVM"):
        c.take("LEVM"); c.take("COUN"); c.take("LGRP")
    magnitudes = {}
    while c.is_("MAGI"):
        item, values = refid(c.take("MAGI")), []
        while c.is_("RAND"):
            values.append((unpack("<f", c.take("RAND")), unpack("<f", c.take("MULT"))))
        magnitudes[item] = values
    worn = {}
    while c.is_("EQUI"):
        ix, slot = unpack("<ii", c.take("EQUI"))
        if ix < 0 or ix >= len(items): raise FormatError("Equipment index outside inventory")
        worn[ix] = slot
    if c.is_("EQIP"):
        data = c.take("EQIP")
        if len(data) < 4 or len(data) != 4 + unpack("<I", data[:4]) * 8:
            raise FormatError("Invalid equipment table")
        for at in range(4, len(data), 8):
            ix, slot = struct.unpack_from("<ii", data, at)
            if ix < 0 or ix >= len(items):
                raise FormatError("Equipment index outside inventory")
            worn[ix] = slot
    selected = c.number("SELE", "<I", 0xffffffff)
    return items, worn, magnitudes, selected


def lua_value(data):
    """Decode LuaUtil data into inert Python values, preserving userdata as hex.

    Tables remain key/value pairs so numeric keys and duplicate keys are not lost.
    No Lua VM is used. Limits mirror OpenMW's maximum nesting.
    """
    if not data:
        return None
    if data[0] != 0:
        raise FormatError("Unknown Lua serialization version")
    at, nodes = 1, 0
    def take(n):
        nonlocal at
        if n < 0 or at + n > len(data): raise FormatError("Truncated Lua data")
        b = data[at:at+n]; at += n; return b
    def value(depth=0):
        nonlocal nodes
        nodes += 1
        if depth > 32 or nodes > 1000000: raise FormatError("Lua data limits exceeded")
        tag = take(1)[0]
        if tag == 0: return unpack("<d", take(8))
        if tag == 1: return text(take(unpack("<I", take(4))))
        if tag == 2: return bool(take(1)[0])
        if tag == 3:
            pairs = []
            while at < len(data) and data[at] != 4:
                key = value(depth+1); pairs.append([key, value(depth+1)])
            if take(1) != b"\x04": raise FormatError("Unterminated Lua table")
            return {"table": pairs}
        if 0x20 <= tag < 0x40: return text(take(tag & 31))
        if tag & 0x80:
            n, length = (tag >> 3) & 15, (tag & 7) + 1
            return {"userdata": text(take(length)), "hex": take(n).hex()}
        if tag & 0x40:
            n = unpack("<I", take(4)); return {"userdata": text(take((tag & 63)+1)), "hex": take(n).hex()}
        counts = {0x10:2, 0x11:3, 0x12:16, 0x13:4, 0x14:4, 0x15:4}
        if tag in counts:
            fmt = "f" if tag == 0x15 else "d"
            return {"type": tag, "values": list(unpack('<'+fmt*counts[tag], take(struct.calcsize(fmt)*counts[tag])))}
        raise FormatError(f"Unknown serialized Lua type {tag}")
    result = value()
    if at != len(data): raise FormatError("Trailing Lua data")
    return result
