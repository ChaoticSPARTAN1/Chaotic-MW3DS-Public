"""Refresh a converted pack's VoV library without rebuilding cells or other assets."""
import argparse
import datetime
import hashlib
import json
from pathlib import Path
import shutil
import struct
import zlib

from audio_media import SoundSet, flush_audio_caches
from mwfiles import Archives
from textures import shard_dir

PART_BYTES = 400 * 1024


def read_json(path):
    raw = Path(path).read_bytes()
    if raw[:4] == b'MWZ1':
        decoded = zlib.decompress(raw[8:])
        if len(decoded) != struct.unpack_from('<I', raw, 4)[0]:
            raise ValueError(f'Wrong decoded size: {path}')
        raw = decoded
    return json.loads(raw)


def packed_json(value):
    raw = json.dumps(value, separators=(',', ':'), allow_nan=False).encode()
    return b'MWZ1' + struct.pack('<I', len(raw)) + zlib.compress(raw, 9)


def section(data, name):
    root = read_json(data / 'game.json')
    if name in root:
        return root[name]
    result = None
    files = [data / f'game_{name}.json']
    if not files[0].exists():
        files = []
        while (path := data / f'game_{name}_{len(files)}.json').exists():
            files.append(path)
    for path in files:
        value = read_json(path)[name]
        if result is None: result = {} if isinstance(value, dict) else []
        result.update(value) if isinstance(result, dict) else result.extend(value)
    return result if result is not None else ({} if name == 'voices' else [])


def chunks(name, value):
    """Keep decoded JSON parts within the 3DS loader's normal part size."""
    items = list(value.items()) if isinstance(value, dict) else value
    result, current, size = [], [], len(name) + 8
    for item in items:
        entry = json.dumps(dict([item]) if isinstance(value, dict) else [item], separators=(',', ':'))[1:-1]
        count = len(entry.encode()) + 1
        if current and size + count > PART_BYTES:
            result.append(dict(current) if isinstance(value, dict) else current)
            current, size = [], len(name) + 8
        current.append(item); size += count
    result.append(dict(current) if isinstance(value, dict) else current)
    return result


def refresh(data, archive, backup):
    data, backup = Path(data).resolve(), Path(backup).resolve()
    if backup == data or data in backup.parents:
        raise ValueError('Keep the metadata backup outside the converted pack')
    root = read_json(data / 'game.json')
    before = section(data, 'voices')
    audio = SoundSet(archive, data, modular=root.get('esp_switches_version') == 1)
    library = audio.voice_library()
    expected = {path[6:] for path in archive.names()
                if path.startswith('sound\\vo\\aiv\\') and path.endswith('.mp3')}
    if set(library) != expected:
        raise ValueError('Installed VoV clips are missing from the new index')
    voices = {**before, **library}
    for name in library.values():
        file = data / 'snd' / shard_dir(name) / name
        encoded = file.read_bytes()
        if len(encoded) < 12 or encoded[:4] != b'SND2':
            raise ValueError(f'Invalid voice output: {file}')
        rate, samples = struct.unpack_from('<II', encoded, 4)
        if rate != 16000 or samples <= 0 or len(encoded) != 12 + (samples + 1) // 2:
            raise ValueError(f'Invalid voice rate or payload: {file}')
    new_profiles = audio.build_profiles()
    flush_audio_caches()
    sections = {'voices': voices}
    if new_profiles:
        profiles = {row['id']: row for row in section(data, 'audio_media')}
        profiles.update((row['id'], row) for row in new_profiles)
        sections['audio_media'] = list(profiles.values())
        root['audio_media_count'] = len(profiles)
    originals = [data / 'game.json']
    for name in sections:
        originals += list(data.glob(f'game_{name}.json')) + list(data.glob(f'game_{name}_*.json'))
        root.pop(name, None)
    backup.mkdir(parents=True, exist_ok=False)
    for path in originals:
        shutil.copy2(path, backup / path.name)
    pending = {data / 'game.json': packed_json(root)}
    for name, value in sections.items():
        for index, part in enumerate(chunks(name, value)):
            encoded = packed_json({name: part})
            if struct.unpack_from('<I', encoded, 4)[0] > PART_BYTES:
                raise ValueError('Voice index part exceeds the loader budget')
            pending[data / f'game_{name}_{index}.json'] = encoded
    # Conversion and validation finish before publishing any metadata. The
    # pack must not be in use while its section files are being replaced.
    for path, encoded in pending.items():
        temporary = path.with_suffix('.json.voice-temp')
        temporary.write_bytes(encoded)
        temporary.replace(path)
    for path in originals:
        if path not in pending:
            path.unlink()
    loaded = section(data, 'voices')
    if loaded != voices:
        raise ValueError('Published voice metadata failed its read-back check')
    report = {'recorded_utc': datetime.datetime.now(datetime.timezone.utc).isoformat(),
              'installed_vov_clips': len(expected), 'indexed_before': len(before), 'indexed_after': len(voices),
              'previously_unindexed': len(expected - set(before)), 'missing_installed_clips': [],
              'metadata_backup': str(backup), 'new_audio_profiles': len(new_profiles),
              'index_sha256': hashlib.sha256(json.dumps(voices, sort_keys=True).encode()).hexdigest(),
              'all_vov_dialogue_coverage_claimed': False}
    (backup / 'refresh-receipt.json').write_text(json.dumps(report, indent=2))
    print(json.dumps(report, indent=2), flush=True)
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--data', type=Path, required=True)
    parser.add_argument('--data-files', type=Path, required=True)
    parser.add_argument('--overlay-manifest', type=Path, required=True)
    parser.add_argument('--backup', type=Path, required=True)
    args = parser.parse_args()
    overlays = [Path(path) for path in json.loads(args.overlay_manifest.read_text())]
    refresh(args.data, Archives(data_files=args.data_files, overlays=overlays), args.backup)
