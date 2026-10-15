"""Create the neutral, asset-free HOME Menu banner used by code-only builds."""

from pathlib import Path
import subprocess
import wave

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
IMAGE = ROOT / "assets" / "mw3ds-share-banner.png"
ICON = ROOT / "assets" / "mw3ds-share-icon-48.png"
WAV = ROOT / "tools" / "build" / "banner.wav"
BNR = ROOT / "tools" / "build" / "banner.bnr"
TOOL = ROOT / ".tools" / "bannertool" / "windows-x86_64" / "bannertool.exe"


def main() -> None:
    if not TOOL.is_file():
        raise SystemExit(f"Banner compiler missing: {TOOL}")
    image = Image.new("RGB", (256, 128), "#131c29")
    draw = ImageDraw.Draw(image)
    draw.rounded_rectangle((8, 8, 247, 119), radius=14, outline="#42bdbe", width=3)
    draw.line((24, 93, 231, 93), fill="#42bdbe", width=2)
    title = ImageFont.load_default(size=43)
    subtitle = ImageFont.load_default(size=14)
    draw.text((128, 27), "MW3DS", font=title, anchor="mm", fill="#eef5ef")
    draw.text((128, 106), "COMMUNITY ENGINE", font=subtitle, anchor="mm", fill="#bacbce")
    image.save(IMAGE)
    icon = Image.new("RGB", (48, 48), "#131c29")
    icon_draw = ImageDraw.Draw(icon)
    icon_draw.rounded_rectangle((2, 2, 45, 45), radius=8, outline="#42bdbe", width=2)
    icon_draw.text((24, 16), "MW", font=ImageFont.load_default(size=18), anchor="mm", fill="#eef5ef")
    icon_draw.text((24, 34), "3DS", font=ImageFont.load_default(size=12), anchor="mm", fill="#bacbce")
    icon.save(ICON)
    with wave.open(str(WAV), "wb") as audio:
        audio.setnchannels(2)
        audio.setsampwidth(2)
        audio.setframerate(22050)
        audio.writeframes(b"\0" * (22050 * 2 * 2))
    subprocess.run([str(TOOL), "makebanner", "-i", str(IMAGE), "-a", str(WAV), "-o", str(BNR)], check=True)
    if BNR.read_bytes()[:4] != b"CBMD":
        raise SystemExit("Banner compiler did not produce CBMD data")
    print(f"Created game-asset-free banner: {BNR}")


if __name__ == "__main__":
    main()
