"""Join the walked human Bloodmoon cases without their per-quest setup commands."""

import argparse
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CASES = ROOT / "tools/test/cases"
STAGES = ["arrival", "morale-start", "morale", "smugglers", "skaal", "wind", "earth", "trees",
          "water", "sun", "buy-healing", "beasts", "trial", "strength", "attack", "cure", "ceremony",
          "ristaag", "karstaag", "hunt"]


def executable(text):
    return [line.strip() for line in text.splitlines() if line.strip() and not line.lstrip().startswith("#")]


def actions(line):
    fields = line.split(maxsplit=5)
    return fields[5].split("+") if len(fields) == 6 else []


def render():
    output = ["# start: Balmora",
              "# Continuous human Bloodmoon route from the accepted actual ARM Tribunal ending.",
              "# Inherited boosted character; one initial survival setting and seed, then player actions only.",
              "# No per-quest source loads, reseeds, stat/item grants or position changes.",
              "# Source flight charge is 997121; its final absolute check spans all component snapshots."]
    expected = []
    for stage_index, stage in enumerate(STAGES):
        source = executable((CASES / f"goty-main-bloodmoon-walked-{stage}.txt").read_text())
        boundary = next(i for i, line in enumerate(source) if "LEGIT" in actions(line))
        prefix, body = source[:boundary], source[boundary + 1:]
        expected.extend(line for line in source if "EXPECT:" in line)
        output.append(f"\n# {stage}")
        if stage_index == 0:
            assert [token for line in prefix for token in actions(line)] == [
                "LOAD:tribunal-walked-finale-end", "MSG", "GOD:2", "SEED:11"]
            output.extend(source[:boundary + 1])
        else:
            for line in prefix:
                tokens = actions(line)
                if tokens == ["MSG"]:
                    output.append(line)
                elif not tokens or any(token.split(":", 1)[0] not in {"LOAD", "GOD", "SEED"} for token in tokens):
                    raise ValueError(f"Unexpected setup in {stage}: {line}")
        for line in body:
            if any(token.split(":", 1)[0] in {"LOAD", "GOD", "SEED", "GOTO", "SETITEM", "BOOST", "JOURNALADD"}
                   for token in actions(line)):
                raise ValueError(f"State setup after LEGIT in {stage}: {line}")
        output.extend(body)
    assert [line for line in output if "EXPECT:" in line] == expected
    assert len(expected) == 361
    output.extend(["\n# Whole-route invariant, independent of each component's local snapshots.",
                   ".3 0 0 0 0 EXPECT:charge:uber_fly:eq:997121",
                   ".3 0 0 0 0 SAVE:bloodmoon-continuous-human-end"])
    tokens = [token for line in executable("\n".join(output)) for token in actions(line)]
    for setup in ("LOAD", "GOD", "SEED", "LEGIT"):
        assert sum(token.split(":", 1)[0] == setup for token in tokens) == 1
    return "\n".join(output) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Check that the committed continuous case matches its components")
    args = parser.parse_args()
    path = CASES / "goty-main-bloodmoon-walked-continuous.txt"
    text = render()
    if args.check:
        assert path.read_text() == text, "Regenerate the continuous Bloodmoon case"
    else:
        path.write_text(text, encoding="utf-8")
    print("Continuous Bloodmoon case: 361 original assertions + 1 whole-route charge invariant; 20 stages")


if __name__ == "__main__":
    main()
