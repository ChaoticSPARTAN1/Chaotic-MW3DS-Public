"""Pictures the original shows outside the world: loading-screen splashes (Data Files\\Splash, loose TGAs),
the level-up screen's art per class (textures\\levelup), and the pictures inside books (bookart\\).

Each becomes data/art/<kind>/<name>.t3x (RGB565, or RGBA4 with transparency), padded to powers of two;
game.json "art": {"splash": [{"file", "w", "h"}...], "levelup": {class: {...}}, "bookart": {name: {...}},
"book": {name: {...}}} with the picture's own size inside the padded texture. "book" is the reading screen's own
look: the open book (tx_menubook) and the scroll (scroll.dds), sized for the bottom screen, and their buttons
(tx_menubook_<take|close|next|prev>_<idle|over|pressed>).
"""
import io
import re
from pathlib import Path

from PIL import Image

from textures import OUT, encode_image

SPLASH_SIZE = (400, 240)          # the top screen
# The reading screen on the bottom screen: OpenMW's book window shows tx_menubook's middle (its 512 x 256 stretched
# to 728 wide, 584 of that in view: x 50 to 461) at 584 x 398, the scroll window scroll.dds at 512 x 372; both
# scaled to the screen's 320 width
BOOK_CROP = (50, 0, 461, 256)
BOOK_SIZE = (320, 218)
SCROLL_SIZE = (320, 232)
BOOK_BUTTONS = [f"{b}_{s}" for b in ("take", "close", "next", "prev") for s in ("idle", "over", "pressed")]


def pow2(v):
    p = 8
    while p < v:
        p *= 2
    return p


def encode(img, out_path, alpha):
    """Pads to powers of two (top-left), writes the texture; returns (w, h) of the picture."""
    w, h = img.size
    canvas = Image.new("RGBA" if alpha else "RGB", (pow2(w), pow2(h)), (0, 0, 0, 0) if alpha else (0, 0, 0))
    canvas.paste(img, (0, 0))
    out_path.parent.mkdir(parents=True, exist_ok=True)
    encode_image(canvas, out_path, "rgba4" if alpha else "rgb565")
    return w, h


def build_art(arch, data_files, recipes=None):
    from uiassets import read_image
    art = {"splash": [], "levelup": {}, "bookart": {}, "hud": {}, "book": {}}
    registered = {}

    def request(path, filename, transform, alpha=None):
        if filename in registered:
            return registered[filename]
        def build(view, file):
            img = read_image(view, path, mode=None)
            if img is None:
                return None
            has_alpha = img.mode in ("RGBA", "LA") or "transparency" in img.info
            img = transform(img)
            w, h = encode(img, OUT / file, has_alpha if alpha is None else alpha)
            return {"file": file, "w": w, "h": h}
        entry = build(arch, filename)
        registered[filename] = entry
        if recipes is not None:
            recipes.append({'kind': 'art', 'id': filename, 'entry': entry, 'build': build})
        return entry

    def title(img):
        img = img.convert('RGB')
        w, h = img.size
        crop_w = min(w, round(h * 5 / 3))
        return img.crop(((w - crop_w) // 2, 0, (w + crop_w) // 2, h)).resize(SPLASH_SIZE, Image.LANCZOS)

    if entry := request(r'interface\textures\menu_morrowind.dds', 'art/menu/title.t3x', title, False):
        art['menu'] = entry
    if entry := request(r'icons\k\stealth_sneak.dds', 'art/hud/sneak.t3x', lambda img: img.convert('RGBA'), True):
        art['hud']['sneak'] = entry
    for key, path, crop, size in (('book', r'textures\tx_menubook.dds', BOOK_CROP, BOOK_SIZE),
                                  ('scroll', r'textures\scroll.dds', None, SCROLL_SIZE)):
        def parchment(img, crop=crop, size=size):
            img = img.convert('RGBA')
            if crop:
                img = img.crop(crop)
            return Image.alpha_composite(Image.new('RGBA', size, (0, 0, 0, 255)),
                                         img.resize(size, Image.LANCZOS)).convert('RGB')
        if entry := request(path, f'art/book/{key}.t3x', parchment, False):
            art['book'][key] = entry
    for key in BOOK_BUTTONS:
        if entry := request(rf'textures\tx_menubook_{key}.dds', f'art/book/{key}.t3x',
                            lambda img: img.convert('RGBA'), True):
            art['book'][key] = entry
    for index in range(32):
        request(rf'textures\magicitem\caust{index:02d}.dds', f'art/magicitem/caust{index:02d}.t3x',
                lambda img: img.convert('RGB'), False)
    # Archive layers include loose Data Files/Splash pictures as well as owned overlays.
    # Keep every observed key; the output for one extension uses normal DDS/TGA fallback.
    for name in sorted(arch.names()):
        low = name.lower().replace('/', '\\')
        kind = ('splash' if low.startswith('splash\\') else 'levelup' if low.startswith('textures\\levelup\\')
                else 'bookart' if low.startswith('bookart\\') else None)
        if kind is None or not low.endswith(('.dds', '.tga', '.bmp', '.png', '.jpg', '.jpeg', '.gif', '.pcx')):
            continue
        stem = re.sub(r'[^a-z0-9_]', '_', low.rsplit('\\', 1)[-1].rsplit('.', 1)[0])
        if kind == 'bookart':
            import hashlib
            stem += '_' + hashlib.sha256(low.rsplit('.', 1)[0].encode()).hexdigest()[:12]
        def resize(img, kind=kind):
            if kind == 'splash':
                return img.convert('RGB').resize(SPLASH_SIZE, Image.LANCZOS)
            alpha = img.mode in ('RGBA', 'LA') or 'transparency' in img.info
            img = img.convert('RGBA' if alpha else 'RGB')
            scale = min(1.0, 300.0 / img.width, 200.0 / img.height) if kind == 'bookart' else min(1.0, 256.0 / img.width)
            return img.resize((max(1, int(img.width * scale)), max(1, int(img.height * scale))), Image.LANCZOS) if scale < 1 else img
        entry = request(low, f'art/{kind}/{stem}.t3x', resize, False if kind == 'splash' else None)
        if entry is None:
            continue
        if kind == 'splash':
            if entry not in art['splash']:
                art['splash'].append(entry)
        else:
            key = low.rsplit('\\', 1)[-1].rsplit('.', 1)[0] if kind == 'levelup' else low
            art[kind][key] = entry
    return art
