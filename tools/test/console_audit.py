"""Compare the console's implemented names with our OpenMW MWScript catalog.

This is a name-coverage audit, not a behavior-parity claim. Run it before saying
the GOTY console is complete; --require-complete is a future release gate.
"""

import argparse
import ast
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]


def catalog():
    tree = ast.parse((ROOT / "tools/convert/mwscript.py").read_text(encoding="utf-8"))
    values = {}
    for node in tree.body:
        if not isinstance(node, ast.Assign) or len(node.targets) != 1:
            continue
        target = node.targets[0]
        if isinstance(target, ast.Name) and target.id in {"FUNCS", "INSTRS", "_ATTRS", "_DYN", "_SKILLS"}:
            values[target.id] = ast.literal_eval(node.value)
    return values


def implemented():
    script = (ROOT / "source/script.cpp").read_text(encoding="utf-8")
    names = set(re.findall(r'X\(\w+,\s*"([^"]+)"\)', script.split("enum ScriptFunction")[0]))
    names.discard("")
    # Native stat-family dispatch in scriptConsoleCall.
    values = catalog()
    for stat in (*values["_ATTRS"], *values["_SKILLS"]):
        names.update({"get" + stat, "set" + stat, "mod" + stat})
    for stat in values["_DYN"]:
        names.update({"get" + stat, "set" + stat, "mod" + stat, "modcurrent" + stat})
    names.update({"getlevel", "setlevel", "getpccrimelevel", "setpccrimelevel", "modpccrimelevel"})
    session = (ROOT / "source/session.cpp").read_text(encoding="utf-8")
    body = session.split("void Session::executeConsole(", 1)[1].split("void Session::openScreen(", 1)[0]
    names.update(re.findall(r'cmd == "([a-z0-9]+)"', body))
    return names


def pc_debug_only():
    text = (ROOT / "source/console_pc_debug.inc").read_text(encoding="utf-8")
    return set(re.findall(r'"([a-z0-9]+)"', text))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--require-complete", action="store_true")
    args = parser.parse_args()
    values = catalog()
    reference = set(values["FUNCS"]) | set(values["INSTRS"])
    supported = implemented()
    exceptions = pc_debug_only() & reference
    missing = sorted(reference - supported - exceptions)
    print(f"OpenMW catalog names: {len(reference)}")
    print(f"Recognized by MW3DS: {len(reference & supported)}")
    print(f"PC-only diagnostics with explicit 3DS message: {len(exceptions)}")
    print(f"Names still missing: {len(missing)}")
    for name in missing:
        print("  " + name)
    print("Behavior and argument parity require separate gameplay tests.")
    if args.require_complete and missing:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
