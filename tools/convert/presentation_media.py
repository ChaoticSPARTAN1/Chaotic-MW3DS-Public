"""Independent source choices for menu pages, fonts and converted artwork."""
import copy
import hashlib
import json
import zlib

from actor_media import build_actor_media

SUFFIXES = ('.dds', '.tga', '.bmp', '.png', '.jpg', '.jpeg', '.gif', '.pcx', '.fnt', '.tex')


def build_presentation_media(archive, recipes, out):
    from uiassets import FRAMES, SINGLES
    prefixes = ('icons\\', 'fonts\\', 'bookart\\', 'splash\\', 'interface\\textures\\menu_morrowind.',
                'textures\\levelup\\', 'textures\\tx_menubook', 'textures\\scroll.', 'textures\\magicitem\\',
                *(f'textures\\{name}' for name in (*FRAMES, *SINGLES)))
    if not any(path.endswith(SUFFIXES) and path.startswith(prefixes) for path in archive.owned_names()):
        return []
    result = []
    seen = set()
    for recipe in recipes:
        logical = recipe['id']
        if logical in seen:
            raise ValueError(f'Duplicate presentation output: {logical}')
        seen.add(logical)
        encoded = {}

        def convert(choices, key):
            view = archive.with_versions(choices) if choices else archive
            prefix = logical.split('/')[0]
            filename = logical if key is None else f'{prefix}/media_{key[6:]}.t3x'
            with view.capture_dependencies() as dependencies:
                entry = recipe['build'](view, filename)
            data = (out / filename).read_bytes() if entry else b''
            normalized = copy.deepcopy(entry)
            if normalized:
                normalized['file'] = ''
            signature = hashlib.sha256(data + json.dumps(normalized, sort_keys=True).encode()).digest()
            if signature in encoded:
                if filename != logical and (out / filename).is_file():
                    (out / filename).unlink()
                return copy.deepcopy(encoded[signature]), dependencies
            if key is None and entry != recipe['entry']:
                raise ValueError(f'Presentation baseline changed while collecting {logical}')
            media = {'entry': entry, 'crc': zlib.crc32(data) if entry else None}
            encoded[signature] = copy.deepcopy(media)
            return media, dependencies

        row = build_actor_media(archive, logical, 0, convert, suffixes=SUFFIXES, max_assets=1024)
        if row:
            row.pop('version')
            row['kind'] = recipe['kind']
            if 'index' in recipe:
                row['index'] = recipe['index']
            result.append(row)
    if len(result) > 4096:
        raise ValueError('Too many presentation output profiles')
    return result
