"""Compare bottom-HUD strips from matched Azahar replay runs."""
import argparse
import json
from pathlib import Path
import re

from PIL import Image, ImageChops


def read_run(folder):
    result = json.loads((folder / "result.json").read_text())
    if not result["passed"]:
        raise ValueError(f"Replay failed: {folder}")
    app = folder / "emu/user/sdmc/3ds" / result["app"]
    log = (app / "log.txt").read_text(errors="replace")
    match = re.search(r"hud: (\d+) cached frames, (\d+) full frames, (\d+) draws", log)
    if not match:
        raise ValueError(f"Missing HUD counters: {folder}")
    stats = dict(zip(("cached", "full", "draws"), map(int, match.groups())))
    return result, app, stats


def measure_difference(delta):
    channels = delta.split()
    # Count a pixel once even if several channels changed.
    changed = ImageChops.lighter(ImageChops.lighter(*channels[:2]), channels[2]).histogram()
    pixels = delta.width * delta.height
    return {
        "changedFraction": (pixels - changed[0]) / pixels,
        "meanChannelError": sum((i % 256) * count for i, count in enumerate(delta.histogram())) / (pixels * 3),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cached", type=Path)
    parser.add_argument("reference", type=Path)
    parser.add_argument("--minimum-saving", type=float, default=0.15)
    args = parser.parse_args()
    candidate, cached_app, cached = read_run(args.cached)
    baseline, reference_app, reference = read_run(args.reference)
    assert candidate["case"] == baseline["case"]
    assert candidate["ciaSha256"] == baseline["ciaSha256"]
    assert candidate["expectPass"] == baseline["expectPass"]
    assert cached["cached"] > 0 and reference["cached"] == 0
    candidate_frames = cached["cached"] + cached["full"]
    candidate_avg = cached["draws"] / candidate_frames
    reference_avg = reference["draws"] / reference["full"]
    saving = 1 - candidate_avg / reference_avg
    shots = sorted(p.name for p in cached_app.glob("shot_step_*.bmp"))
    assert shots and shots == sorted(p.name for p in reference_app.glob("shot_step_*.bmp"))
    differences = {}
    pixel_pass = True
    for name in shots:
        with Image.open(cached_app / name) as a, Image.open(reference_app / name) as b:
            # BMP has a 400 px canvas, with the 320 px bottom screen centered below the top.
            delta = ImageChops.difference(a, b)
            heading = measure_difference(delta.crop((40, 240, 360, 262)))
            tabs = measure_difference(delta.crop((40, 448, 360, 476)))
            # Different GPU projections can choose neighboring texels at ornament edges.
            # Catch broad shifts, color changes, missing text and stale strips.
            for region in (heading, tabs):
                pixel_pass &= region["changedFraction"] <= 0.03 and region["meanChannelError"] <= 1.0
            differences[name] = {"heading": heading, "tabs": tabs}
    print(json.dumps(dict(case=candidate["case"], cached=cached, reference=reference,
                          drawsPerHudFrame=[candidate_avg, reference_avg], saving=saving,
                          screenshots=len(shots), pixelPass=pixel_pass, differences=differences), indent=2))
    return int(not pixel_pass or saving < args.minimum_saving)


if __name__ == "__main__":
    raise SystemExit(main())
