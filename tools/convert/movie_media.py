"""Source-owned video choices keep their converted frames and soundtrack together."""
import copy
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import zlib

from actor_media import build_actor_media


def _digest(path):
    sha = hashlib.sha256(); crc = 0; count = 0
    with path.open('rb') as file:
        while chunk := file.read(1024 * 1024):
            sha.update(chunk); crc = zlib.crc32(chunk, crc); count += len(chunk)
    return sha.hexdigest(), crc, count


def build_movie_media(archive, output, media_rows=None):
    from movies import convert, movie_name, FPS, SIZE, RATE
    output = Path(output)
    cache_file = output / 'movies-sources.json'
    try:
        cache = json.loads(cache_file.read_text(encoding='utf-8'))
        if not isinstance(cache, dict): cache = {}
    except (ValueError, OSError):
        cache = {}

    def save_cache():
        output.mkdir(parents=True, exist_ok=True)
        temporary = cache_file.with_suffix('.tmp')
        temporary.write_text(json.dumps(cache, separators=(',', ':')), encoding='utf-8')
        temporary.replace(cache_file)
    paths = sorted(path for path in archive.names() if path.startswith('video\\') and path.endswith('.bik'))
    if len(paths) > 1024:
        raise ValueError('Too many movies in the pack')
    catalog = {}; used_names = set(); owned = archive.owned_names('.bik')
    for path in paths:
        logical = path[6:-4].replace('\\', '/')
        if (not logical or len(logical) > 192 or any(part in ('', '.', '..') for part in logical.split('/'))
                or any(ord(char) < 32 or ord(char) > 126 for char in logical)):
            raise ValueError(f'Invalid movie name: {path}')
        name = movie_name(logical)
        if name in used_names or len(name) > 128:
            name = name[:96] + '_' + hashlib.sha256(logical.encode()).hexdigest()[:24]
        used_names.add(name)
        encoded = {}

        def encode(view, target):
            if not view.exists(path):
                return None
            raw = view.read(path)
            source = [hashlib.sha256(raw).hexdigest(), FPS, SIZE, RATE, 2]
            # JSON round-trip normalizes the tuple used for SIZE.
            source = json.loads(json.dumps(source))
            cached = cache.get(target, {})
            if not isinstance(cached, dict): cached = {}
            entry = cached.get('entry')
            if cached.get('source') == source and isinstance(entry, dict):
                try:
                    movie_hash = _digest(output / entry['file'])[0]
                    sound_hash = _digest(output / 'music' / entry['sound'])[0] if entry['sound'] else None
                    if movie_hash == cached.get('movie_hash') and sound_hash == cached.get('sound_hash'):
                        return copy.deepcopy(entry)
                except (OSError, KeyError):
                    pass
            print(f'  decoding movie {path}', flush=True)
            try:
                with tempfile.TemporaryDirectory(prefix='mw3ds-movie-source-') as directory:
                    source_file = Path(directory) / 'source.bik'
                    source_file.write_bytes(raw)
                    entry = convert(source_file, target, output)
            except Exception as error:
                if '' not in view.selected(path).sources:
                    raise ValueError(f'Invalid owned movie {path}: {error}') from error
                print(f'  could not decode movie {path}: {error}', flush=True)
                return None
            movie_hash, crc, count = _digest(output / entry['file'])
            header = (output / entry['file']).open('rb')
            with header:
                magic, frames, fps100, width, height = struct.unpack('<4sIIII', header.read(20))
            if magic != b'MWV1' or count > 512 * 1024 * 1024 or frames > 36000:
                raise ValueError(f'Movie exceeds the runtime bounds: {path}')
            entry.update(crc=crc, bytes=count, frames=frames, fps100=fps100, w=width, h=height)
            sound_hash, sound_crc, sound_bytes = (_digest(output / 'music' / entry['sound'])
                                                   if entry['sound'] else (None, None, 0))
            entry.update(sound_crc=sound_crc, sound_bytes=sound_bytes)
            cache[target] = {'source': source, 'entry': copy.deepcopy(entry),
                             'movie_hash': movie_hash, 'sound_hash': sound_hash}
            save_cache()  # A later corrupt movie must not discard earlier conversions.
            return entry

        def profile(choices, key):
            view = archive.with_versions(choices) if choices else archive
            target = name if key is None else 'media_' + key[6:]
            with view.capture_dependencies() as dependencies:
                entry = encode(view, target)
            signature = None if entry is None else (cache[target]['movie_hash'], cache[target]['sound_hash'])
            if signature in encoded:
                previous = encoded[signature]
                if target != name and entry and entry['file'] != previous['file']:
                    (output / entry['file']).unlink(missing_ok=True)
                    if entry['sound']: (output / 'music' / entry['sound']).unlink(missing_ok=True)
                entry = copy.deepcopy(previous)
            else:
                encoded[signature] = copy.deepcopy(entry)
            if entry is not None:
                cache[target]['entry'] = copy.deepcopy(entry)
                save_cache()
            return {'entry': entry}, dependencies

        if media_rows is not None and path in owned:
            row = build_actor_media(archive, logical, 0, profile, suffixes=('.bik',), max_assets=1024)
            # build_actor_media always evaluates the current conversion first.
            current = encode(archive, name)
            if row:
                row.pop('version'); media_rows.append(row)
        else:
            current = encode(archive, name)
        if current is not None:
            catalog[logical] = current
    entries = list(catalog.values()) + [profile['entry'] for row in (media_rows or [])
                                       for profile in row['profiles'] if profile['entry']]
    retained_video = {entry['file'] for entry in entries}
    retained_sound = {entry['sound'] for entry in entries if entry['sound']}
    for file in (output / 'movies').glob('media_*.mwv'):
        if file.relative_to(output).as_posix() not in retained_video:
            file.unlink()
    for file in (output / 'music').glob('movie_media_*.snd'):
        if file.name not in retained_sound:
            file.unlink()
    save_cache()
    return catalog
