"""Select real menu assets and compare rendered native output with fresh conversions."""
import copy
import io
import itertools
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from unittest.mock import patch

import numpy as np
from PIL import Image
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
import artassets
import uiassets
from mwfiles import Archives
from presentation_media import build_presentation_media
from test_mesh_geometry import layers

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / 'build/native/mw3ds-native.exe'


def image(color, size=(32, 32), format='TGA'):
    stream = io.BytesIO(); Image.new('RGBA', size, color).save(stream, format=format)
    return stream.getvalue()


def convert(archive, out, objects, modular):
    out.mkdir(parents=True, exist_ok=True)
    items = copy.deepcopy(objects); recipes = [] if modular else None
    with patch.object(uiassets, 'OUT', out), patch.object(uiassets, 'UI_DIR', out / 'ui'), patch.object(artassets, 'OUT', out):
        ui, _ = uiassets.build_ui(archive, {}, items, {}, recipes)
        art = artassets.build_art(archive, archive.data_files, recipes)
        rows = build_presentation_media(archive, recipes, out) if modular else []
    game = {'cell': 'Test', 'chargen': False, 'cells': [{'name': 'Test', 'file': 'test', 'interior': True}],
            'objects': items, 'ui': ui, 'art': art, 'presentation_media_count': len(rows)}
    (out / 'game.json').write_text(json.dumps(game), encoding='utf-8')
    (out / 'game_presentation_media.json').write_text(json.dumps({'presentation_media': rows}), encoding='utf-8')
    return rows


def native(out, disabled='', ok=True):
    env = os.environ.copy()
    env.update(MW3DS_PRESENTATION_FIXTURE=str(out), MW3DS_DISABLED_ESP_IDS=disabled,
               NATIVE_DRAW='all', NATIVE_SD=str(out / 'sd'))
    result = subprocess.run([EXE], cwd=ROOT, env=env, capture_output=True, text=True, timeout=45)
    assert (result.returncode == 0) == ok, result.stdout + result.stderr
    if not ok: return None
    states = [{}, {}, {}]
    for line in result.stdout.splitlines():
        row = line.split('\t')
        if row[0] in ('UIICON', 'UIPIECE', 'UIART'):
            states[int(row[1])][(row[0], row[2])] = row[3:]
        elif row[0] in ('UIFONT', 'UIMENU', 'UICAUST'):
            states[int(row[1])][(row[0], '')] = row[2:]
    assert states[0] and states[0] == states[2], states
    return states


def main():
    installed = Archives()
    fnt = installed.read(r'fonts/magic_cards_regular.fnt')
    font_name = fnt[12:uiassets.FNT_HEADER].split(b'\0')[0].decode('latin-1') or uiassets.FONT
    tex = installed.read(f'fonts/{font_name}.tex')
    alternate = bytearray(fnt)
    name = b'ui_media_alternate'
    alternate[12:uiassets.FNT_HEADER] = name + b'\0' * (uiassets.FNT_HEADER - 12 - len(name))
    offset = uiassets.FNT_HEADER + 65 * uiassets.FNT_GLYPH + 12 * 4
    struct.pack_into('<f', alternate, offset, struct.unpack_from('<f', alternate, offset)[0] + 2)
    texture = bytearray(tex)
    rgba = np.frombuffer(texture, dtype=np.uint8, offset=8).reshape(-1, 4)
    rgba[:, 3] = 255 - rgba[:, 3]
    objects = {key: {'type': 'MISC', 'name': key, 'icon': icon}
               for key, icon in [('ordinary', 'one.tga'), ('additive', 'additive.tga'),
                                 ('shared', 'shared.tga'), ('absent', 'does_not_exist.tga')]}
    with tempfile.TemporaryDirectory(prefix='mw3ds-presentation-') as temporary:
        root = Path(temporary)
        paths = [root / name for name in ('Data Files', 'a', 'b', 'shared')]
        base = {'icons/default icon.tga': image('#44aa66'), 'icons/one.tga': image('#ff3333'),
                'textures/menu_thin_border_top.tga': image('#ff5555', (16, 8)),
                'textures/menu_thin_border_left.tga': image('#aa5555', (8, 16)),
                'textures/scroll.tga': image('#eebb88', (64, 48)),
                'textures/magicitem/caust00.tga': image('#222222'),
                'interface/textures/menu_morrowind.tga': image('#113355', (80, 48)),
                'bookart/chapter.tga': image('#bb8844', (48, 32)),
                'fonts/magic_cards_regular.fnt': fnt, f'fonts/{font_name}.tex': tex,
                'fonts/ui_media_alternate.tex': tex}
        a = {'icons/one.tga': image('#3333ff'), 'icons/additive.tga': image('#ffff33'),
             'textures/menu_thin_border_top.tga': image('#3355ff', (24, 12)),
             'textures/menu_head_block_middle.tga': image('#3366aa'),
             'textures/scroll.tga': image('#8899dd', (96, 72)),
             'textures/magicitem/caust00.tga': image('#4444ff'),
             'interface/textures/menu_morrowind.tga': image('#663388', (80, 48)),
             'bookart/chapter.tga': image('#4444ff', (56, 40)),
             'splash/owned.tga': image('#3366bb', (40, 24)),
             'fonts/magic_cards_regular.fnt': bytes(alternate)}
        b = {'icons/one.dds': image('#33ff33', format='DDS'),
             'textures/menu_thin_border_top.dds': image('#33ff33', (12, 8), 'DDS'),
             'textures/magicitem/caust00.dds': image('#22ff22', format='DDS'),
             'fonts/ui_media_alternate.tex': bytes(texture), f'fonts/{font_name}.tex': bytes(texture)}
        shared = {'icons/shared.tga': image('#cc44cc'), 'textures/tx_menubook_next_idle.tga': image('#eecc44')}
        layers(root, paths, (base, a, b, shared))
        archive = Archives((), data_files=paths[0], overlays=paths[1:])
        out = root / 'pack'
        rows = convert(archive, out, objects, True)
        assert {row['kind'] for row in rows} == {'icons', 'atlas', 'font', 'art'}
        all_on = native(out)[0]
        outcomes = []
        for off_a, off_b in itertools.product((False, True), repeat=2):
            disabled = {source for source, off in [('a', off_a), ('b', off_b)] if off}
            selected = native(out, ','.join(sorted(disabled)))[1]
            reference = root / f'reference-{int(off_a)}{int(off_b)}'
            convert(archive.with_disabled(disabled), reference, objects, False)
            expected = native(reference)[0]
            assert selected == expected, (disabled, {key: (selected.get(key), expected.get(key))
                                                     for key in selected.keys() | expected.keys() if selected.get(key) != expected.get(key)})
            outcomes.append(selected)
        assert len({json.dumps(sorted(value.items())) for value in outcomes}) == 4
        assert archive._dependency_scopes == [] and archive._version_choices == {}
        original = (out / 'game_presentation_media.json').read_bytes()
        malformed = copy.deepcopy(rows); malformed.append(copy.deepcopy(rows[0]))
        (out / 'game_presentation_media.json').write_text(json.dumps({'presentation_media': malformed}))
        native(out, ok=False)
        (out / 'game_presentation_media.json').write_bytes(original)
        for fault in ('missing-profile', 'escape', 'font-size', 'atlas-rect', 'icon-index'):
            malformed = copy.deepcopy(rows)
            if fault == 'missing-profile':
                malformed[0]['profiles'] = malformed[0]['profiles'][1:]
            else:
                kind = {'escape': 'art', 'font-size': 'font', 'atlas-rect': 'atlas', 'icon-index': 'icons'}[fault]
                row = next(row for row in malformed if row['kind'] == kind)
                if fault == 'icon-index': row['index'] = -1
                for profile in row['profiles']:
                    if not profile['entry']: continue
                    if fault == 'escape': profile['entry']['file'] = 'art/../escape.t3x'
                    elif fault == 'font-size': profile['entry']['line'] = -1
                    elif fault == 'atlas-rect': next(iter(profile['entry']['pieces'].values()))[0] = 1025
            (out / 'game_presentation_media.json').write_text(json.dumps({'presentation_media': malformed}))
            native(out, ok=False)
        (out / 'game_presentation_media.json').unlink()
        native(out, ok=False)
        (out / 'game_presentation_media.json').write_bytes(original)
        changed = next(profile for row in rows for profile in row['profiles']
                       if profile['entry'] and '/media_' in profile['entry']['file'])
        file = out / changed['entry']['file']; content = file.read_bytes(); file.write_bytes(b'broken')
        # One or more disabled masks select this alternative; all must reject it when selected.
        rejected = False
        for disabled in ('a', 'b', 'a,b'):
            try: native(out, disabled)
            except AssertionError: rejected = True
        assert rejected
        file.write_bytes(content)
        assert native(out)[0] == all_on
        owned = paths[1] / 'icons/one.tga'; old = owned.read_bytes(); owned.write_bytes(b'corrupt-owned-image')
        with patch.object(uiassets, 'OUT', root / 'bad'), patch.object(uiassets, 'UI_DIR', root / 'bad/ui'):
            try: uiassets.build_ui(archive.with_disabled({'b'}), {}, copy.deepcopy(objects), {})
            except ValueError: pass
            else: raise AssertionError('Corrupt selected owned UI image was ignored')
        owned.write_bytes(old)
        assert archive._dependency_scopes == []
    print('Presentation sources: four DDS/TGA/font/atlas/art masks match independently converted native pixels and font metrics; icon fallback, shared/additive absence, caustic reloads and corrupt input PASS', flush=True)


if __name__ == '__main__': main()
