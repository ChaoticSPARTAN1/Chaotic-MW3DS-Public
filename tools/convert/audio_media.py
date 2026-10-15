"""Source-aware SND encoding and independent effects, voice and music profiles."""
import audioop
import hashlib
import json
import re
import struct
import zlib
from pathlib import Path

import miniaudio
import numpy as np

from actor_media import build_actor_media
from textures import shard_dir

RATE = 22050
SUFFIXES = ('.wav', '.mp3', '.ogg', '.flac')
_caches = {}


def snd_name(path):
    stem = re.sub(r"\.[^.]+$", "", path.lower().replace('/', '\\'))
    return re.sub(r'[^a-z0-9_]', '_', stem) + '.snd'


def _cache(directory):
    directory = Path(directory).resolve()
    if directory not in _caches:
        path = directory.parent / (directory.name + '-sources.json')
        try:
            value = json.loads(path.read_text(encoding='utf-8'))
            if not isinstance(value, dict):
                value = {}
        except (OSError, ValueError):
            value = {}
        _caches[directory] = (path, value)
    return _caches[directory][1]


def flush_audio_caches():
    for path, value in _caches.values():
        path.parent.mkdir(parents=True, exist_ok=True)
        temporary = path.with_suffix('.tmp')
        temporary.write_text(json.dumps(value, separators=(',', ':')), encoding='utf-8')
        temporary.replace(path)


def convert_sound(archive, path, out_dir, rate=RATE, shard=False, *, filename=None):
    """Encode selected bytes; a missing WAV can reveal an MP3 from another layer.

    Source hashes invalidate same-path replacements. Invalid explicitly owned
    files stop conversion; legacy damaged inputs retain their silent fallback.
    """
    candidates = list(dict.fromkeys([path, re.sub(r'\.wav$', '.mp3', path, flags=re.I)]))
    source = next((candidate for candidate in candidates if archive.exists(candidate)), None)
    if source is None:
        return None
    raw = archive.read(source)  # Always participates in dependency discovery, including cache hits.
    filename = filename or snd_name(source)
    output = Path(out_dir) / (shard_dir(filename) if shard else '') / filename
    title = source.replace('/', '\\').casefold() == 'music\\special\\morrowind title.mp3'
    signature = [hashlib.sha256(raw).hexdigest(), rate, 7.75 if title else 0, 2]
    cache = _cache(out_dir)
    previous = cache.get(filename, {})
    if not isinstance(previous, dict):
        previous = {}
    if previous.get('source') == signature and output.is_file():
        encoded = output.read_bytes()
        if hashlib.sha256(encoded).hexdigest() == previous.get('output'):
            return filename
    print(f'  decoding {source}', flush=True)
    try:
        decoded = miniaudio.decode(raw, output_format=miniaudio.SampleFormat.SIGNED16,
                                   nchannels=1, sample_rate=rate)
        samples = np.frombuffer(decoded.samples, dtype='<i2')
        if title:
            samples = samples[int(round(7.75 * rate)):]
        if not len(samples):
            raise ValueError('Audio contains no samples after the title trim')
        # audioop emits only complete ADPCM bytes. Pad one final sample so the
        # declared sample count can always be decoded without reading past EOF.
        pcm = samples.tobytes()
        if len(samples) & 1:
            pcm += pcm[-2:]
        adpcm, _ = audioop.lin2adpcm(pcm, 2, None)
        encoded = b'SND2' + struct.pack('<II', rate, len(samples)) + adpcm
    except Exception as error:
        if '' not in archive.selected(source).sources:
            raise ValueError(f'Invalid owned audio {source}: {error}') from error
        print(f'  could not decode {source}: {error}', flush=True)
        output.unlink(missing_ok=True)
        cache.pop(filename, None)
        return None
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(encoded)
    cache[filename] = {'source': signature, 'output': hashlib.sha256(encoded).hexdigest()}
    return filename


class SoundSet:
    def __init__(self, archive, output, modular=False):
        self.archive, self.output, self.modular = archive, Path(output), modular
        self.recipes = {}
        self.names = {}
        self.rows = []

    def voice_library(self, rate=16000):
        """Retain VoV's INFO-addressed clips, including ones absent from ESP Say commands."""
        voices = {}
        paths = sorted(path for path in self.archive.names()
                       if path.startswith('sound\\vo\\aiv\\') and path.endswith('.mp3'))
        for index, path in enumerate(paths):
            if index % 500 == 0:
                print(f'  VoV library {index}/{len(paths)}', flush=True)
                flush_audio_caches()
            name = self.convert(path, rate=rate)
            if not name:
                raise ValueError(f'Unable to convert installed VoV line: {path}')
            voices[path[6:]] = name
        return voices

    def music_library(self):
        """Retain script-addressable tracks as well as the normal playlists."""
        tracks = {}
        for path in sorted(self.archive.names()):
            if path.startswith('music\\') and Path(path).suffix in SUFFIXES:
                relative = path[6:].replace('\\', '/')
                if (len(relative) > 192 or any(ord(ch) < 32 or ord(ch) > 126 or ch == ':' for ch in relative)
                        or any(part in ('', '.', '..') for part in relative.split('/'))):
                    raise ValueError(f'Invalid music source path: {relative}')
                name = self.convert(path, 'music')
                if name:
                    tracks[relative] = name
        if len(tracks) > 16384:
            raise ValueError('Too many music tracks')
        return tracks

    def music_metadata(self, exploration=(), battle=()):
        playlists = [[name for name in (self.convert(path, 'music') for path in paths) if name]
                     for paths in (exploration, battle)]
        tracks = self.music_library()
        for folder, playlist in zip(('explore/', 'battle/'), playlists):
            playlist.extend(name for path, name in tracks.items() if path.startswith(folder) and name not in playlist)
        return {'music': playlists[0], 'music_battle': playlists[1], 'music_tracks': tracks,
                'music_catalog_version': 1, 'music_tracks_count': len(tracks)}

    def convert(self, path, folder='snd', rate=RATE):
        path = path.lower().replace('/', '\\')
        key = folder, path, rate
        if key in self.names:
            return self.names[key]
        name = snd_name(path)
        if rate != RATE:
            name = name[:-4] + f'_r{rate}.snd'
        logical = folder + '/' + name
        if logical in self.recipes or len(name) > 180:
            name = name[:-4][:128] + '_' + hashlib.sha256(repr(key).encode()).hexdigest()[:24] + '.snd'
            logical = folder + '/' + name
        entry = convert_sound(self.archive, path, self.output / folder, rate, folder == 'snd', filename=name)
        self.recipes[logical] = (path, rate, entry)
        self.names[key] = entry
        return entry

    def build_profiles(self):
        if not self.modular:
            return []
        owned = self.archive.owned_names()
        result = []
        for logical, (path, rate, original) in self.recipes.items():
            candidates = {path, re.sub(r'\.wav$', '.mp3', path)}
            if not candidates & owned:
                continue
            folder, name = logical.split('/')
            encoded = {}

            def convert(choices, key):
                view = self.archive.with_versions(choices) if choices else self.archive
                filename = name if key is None else 'media_' + key[6:] + '.snd'
                with view.capture_dependencies() as dependencies:
                    selected = convert_sound(view, path, self.output / folder, rate,
                                             folder == 'snd', filename=filename)
                file = self.output / folder / (shard_dir(filename) if folder == 'snd' else '') / filename
                data = file.read_bytes() if selected else b''
                signature = hashlib.sha256(data).digest() if selected else None
                if signature in encoded:
                    if filename != name:
                        file.unlink(missing_ok=True)
                    return dict(encoded[signature]), dependencies
                if key is None and selected != original:
                    raise ValueError(f'Audio baseline changed while collecting {logical}')
                media = {'file': selected or '', 'crc': zlib.crc32(data) if selected else None,
                         'bytes': len(data)}
                encoded[signature] = media
                return dict(media), dependencies

            row = build_actor_media(self.archive, logical, 0, convert, suffixes=SUFFIXES, max_assets=1024)
            if row:
                row.pop('version')
                result.append(row)
        if len(result) > 65536:
            raise ValueError('Too many audio source rows')
        self.rows = result
        return result

    def retained(self, folder):
        names = {entry for logical, (_, _, entry) in self.recipes.items()
                 if logical.startswith(folder + '/') and entry}
        names.update(profile['file'] for row in self.rows if row['id'].startswith(folder + '/')
                     for profile in row['profiles'] if profile['file'])
        return names
