"""Extract two small UI trims from a user's Morrowind.bsa for the private QA viewer."""

import argparse
import io
import os
from pathlib import Path
import sys

from PIL import Image


def build(archive: Path, destination: Path):
    os.environ.setdefault("MW3DS_MORROWIND_DIR", str(archive.parent.parent))
    sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "convert"))
    from mwfiles import BSA

    bsa = BSA(archive)

    def texture(name):
        return Image.open(io.BytesIO(bsa.read(f"textures\\{name}.dds"))).convert("RGBA")

    destination.mkdir(parents=True, exist_ok=True)
    edge = "menu_thin_border_"
    frame = Image.new("RGBA", (64, 64), (0, 0, 0, 0))
    for name, point in (("top_left_corner", (0, 0)), ("top_right_corner", (62, 0)),
                        ("bottom_left_corner", (0, 62)), ("bottom_right_corner", (62, 62))):
        frame.paste(texture(edge + name), point)
    for name, point, size in (("top", (2, 0), (60, 2)), ("bottom", (2, 62), (60, 2)),
                              ("left", (0, 2), (2, 60)), ("right", (62, 2), (2, 60))):
        frame.paste(texture(edge + name).resize(size, Image.Resampling.LANCZOS), point)
    frame.save(destination / "menu-frame.png", optimize=True)
    texture("menu_head_block_middle").save(destination / "menu-head.png", optimize=True)
    print(f"Saved private Morrowind UI textures to {destination}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="path to your Morrowind.bsa")
    parser.add_argument("--out", type=Path, default=Path(__file__).resolve().parent / "theme")
    args = parser.parse_args()
    build(args.archive, args.out)
