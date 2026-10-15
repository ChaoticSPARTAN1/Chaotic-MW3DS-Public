"""Play source-selected movies: native rendered frames and actual DSP soundtrack."""
import copy
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

import imageio_ffmpeg
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/convert'))
import movies
from mwfiles import Archives


def clip(directory, name, color, frequency=440):
    file = directory / 'Video' / (name + '.bik')
    file.parent.mkdir(parents=True, exist_ok=True)
    frames = []
    for index in range(3):
        image = Image.new('RGB', (256, 192), color)
        ImageDraw.Draw(image).rectangle((index * 30, 20, index * 30 + 25, 70), fill='white')
        frames.append(image.tobytes())
    args = [imageio_ffmpeg.get_ffmpeg_exe(), '-v', 'error', '-y', '-f', 'rawvideo', '-pixel_format', 'rgb24',
            '-video_size', '256x192', '-framerate', '10', '-i', 'pipe:0']
    if frequency:
        args += ['-f', 'lavfi', '-i', f'sine=frequency={frequency}:sample_rate=22050:duration=0.3']
    args += ['-t', '0.3', '-c:v', 'rawvideo', '-pix_fmt', 'bgr24']
    args += ['-c:a', 'pcm_s16le'] if frequency else ['-an']
    args += ['-f', 'avi', str(file)]
    # ffmpeg detects containers from bytes. Short raw AVI fixtures exercise the
    # same decoder/texture/audio pipeline without storing Bethesda Bink files.
    subprocess.run(args, input=b''.join(frames), check=True, capture_output=True)


def encode(archive, output, modular):
    rows = [] if modular else None
    with patch.object(movies, 'OUT', output):
        catalog = movies.build_movies(archive.data_files, archive=archive, media_rows=rows)
    game = {'cell': 'Test', 'chargen': False, 'movies': catalog, 'movie_catalog_version': 1,
            'movie_media_count': len(rows or [])}
    (output / 'game.json').write_text(json.dumps(game), encoding='utf-8')
    rows = rows or []
    for index, part in enumerate((rows[:len(rows)//2], rows[len(rows)//2:])):
        (output / f'game_movie_media_{index}.json').write_text(json.dumps({'movie_media': part}), encoding='utf-8')
    return catalog, rows


def native(output, names, disabled=(), code=0):
    env = os.environ.copy()
    env.update(MW3DS_MOVIE_MEDIA_FIXTURE=str(output), MW3DS_DISABLED_ESP_IDS=','.join(disabled),
               MW3DS_MOVIE_LOGICAL_NAMES=','.join(names), NATIVE_AUDIO=str(output / 'capture.wav'),
               NATIVE_DRAW='all', NATIVE_SD=str(output / 'sd'))
    result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                            capture_output=True, text=True, timeout=60)
    assert result.returncode == code, result.stdout + result.stderr
    passes = [{}, {}, {}]
    for line in result.stdout.splitlines():
        if line.startswith('MOVIEMEDIA\t'):
            _, index, name, *values = line.split('\t')
            passes[int(index)][name] = values
    return passes


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-movie-media-') as temp:
        root = Path(temp).resolve()
        base, a, b, shared = (root / name for name in ('Data Files', 'a', 'b', 'shared'))
        for directory in (base, a, b, shared): directory.mkdir()
        for index, (directory, color) in enumerate(((base, 'red'), (a, 'green'), (b, 'blue'))):
            clip(directory, 'mw_intro', color, 250 + index * 250)
        clip(base, 'silent', 'gray', 300)
        clip(a, 'silent', 'yellow', None)
        clip(a, 'added', 'purple', 1050)
        clip(shared, 'shared', 'orange', 1150)
        clip(base, 'a-b', 'pink', 1250)
        clip(base, 'a_b', 'brown', 1350)
        clip(base, 'bethesda logo', 'cyan', None)
        clip(base, 'sub/clip', 'magenta', 1450)
        (root / 'asset-layers.json').write_text(json.dumps([
            {'path': str(a), 'sources': ['a']}, {'path': str(b), 'sources': ['b']},
            {'path': str(shared), 'sources': ['a', 'b']}]), encoding='utf-8')
        archive = Archives(data_files=base, overlays=[a, b, shared])
        output = root / 'modular'
        catalog, rows = encode(archive, output, True)
        assert len(rows) == 4, rows
        names = list(catalog) + ['bethesda_logo', 'Video\\sub\\clip.bik', 'a b', '../mw_intro']
        assert catalog['a-b']['file'] != catalog['a_b']['file']
        seen = []
        for disabled in ((), ('a',), ('b',), ('a', 'b')):
            actual = native(output, names, disabled)
            assert actual[0] == actual[2], (disabled, actual)
            reference = root / ('reference-' + ''.join(disabled))
            encode(archive.with_disabled(disabled), reference, False)
            expected = native(reference, names)[0]
            assert actual[1] == expected, (disabled, actual[1], expected)
            intro = actual[1]['mw_intro']
            assert intro[0] == '1' and intro[1] != intro[2] and intro[3:7] == ['3', '1000', '256', '192'], intro
            assert intro[7:9] == ['16384', '22050'] and intro[9] != '0', intro
            assert actual[1]['added'][0] == ('0' if 'a' in disabled else '1')
            assert actual[1]['shared'][0] == ('0' if len(disabled) == 2 else '1')
            assert actual[1]['silent'][7] == ('16384' if 'a' in disabled else '0')
            assert actual[1]['bethesda logo'] == actual[1]['bethesda_logo']
            assert actual[1]['sub/clip'] == actual[1]['Video\\sub\\clip.bik']
            assert actual[1]['a b'][0] == '0' and actual[1]['../mw_intro'][0] == '0'
            seen.append((intro[1], intro[9]))
        assert seen[0] == seen[1] and len(set(seen)) == 3, seen
        # The new catalog does not let an absent movie fall back to a stale file.
        assert (output / catalog['added']['file']).is_file()
        # A legacy pack without the new catalog keeps its original fixed path.
        legacy = root / 'legacy'
        legacy_catalog, _ = encode(archive.with_disabled(('a', 'b')), legacy, False)
        (legacy / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False}), encoding='utf-8')
        expected = native(output, ['mw_intro'], ('a', 'b'))[1]['mw_intro']
        assert native(legacy, ['mw_intro'])[0]['mw_intro'] == expected
        # A same-path replacement refreshes both the movie and soundtrack cache.
        before = catalog['mw_intro']
        clip(b, 'mw_intro', 'lime', 1850)
        changed, _ = encode(archive, root / 'changed', False)
        assert changed['mw_intro']['crc'] != before['crc'] and changed['mw_intro']['sound_crc'] != before['sound_crc']
        changed, _ = encode(archive, output, True)
        assert changed['mw_intro']['crc'] != before['crc']
        # Corrupt cached output is rebuilt from the still valid selected source.
        video = output / changed['mw_intro']['file']; correct = video.read_bytes()
        video.write_bytes(correct[:30] + b'X' + correct[31:])
        encode(archive, output, True); assert video.read_bytes() == correct
        # Restore a stable baseline for malformed metadata and use-time CRC checks.
        manifest = output / 'game.json'; manifest_text = manifest.read_text(encoding='utf-8')
        part = output / 'game_movie_media_0.json'; part_text = part.read_text(encoding='utf-8')
        for fault in ('missing', 'duplicate', 'id', 'file', 'frames', 'sound', 'profiles'):
            value = json.loads(part_text); row = value['movie_media'][0]
            entry = row['profiles'][0]['entry']
            if fault == 'missing': value['movie_media'].pop()
            elif fault == 'duplicate': value['movie_media'].append(copy.deepcopy(row))
            elif fault == 'id': row['id'] = '../escape'
            elif fault == 'file': entry['file'] = 'movies/../escape.mwv'
            elif fault == 'frames': entry['frames'] = -1
            elif fault == 'sound': entry['sound'] = '../escape.snd'
            elif fault == 'profiles': row['profiles'] = []
            part.write_text(json.dumps(value), encoding='utf-8'); native(output, names, code=2)
        part.write_text(part_text, encoding='utf-8')
        value = json.loads(manifest_text); value['movie_media_count'] += 1
        manifest.write_text(json.dumps(value), encoding='utf-8'); native(output, names, code=2)
        manifest.write_text(manifest_text, encoding='utf-8')
        value = json.loads(manifest_text); del value['movie_catalog_version']; del value['movie_media_count']
        manifest.write_text(json.dumps(value), encoding='utf-8'); native(output, names, code=2)
        manifest.write_text(manifest_text, encoding='utf-8')
        video.write_bytes(correct[:30] + b'X' + correct[31:])
        actual = native(output, names, ('a', 'b'))
        assert actual[0]['mw_intro'][0] == '0' and actual[1]['mw_intro'][0] == '1'
        video.write_bytes(correct)
        soundtrack = output / 'music' / changed['mw_intro']['sound']; sound_data = soundtrack.read_bytes()
        soundtrack.write_bytes(sound_data[:12] + bytes([sound_data[12] ^ 255]) + sound_data[13:])
        actual = native(output, names, ('a', 'b'))
        assert actual[0]['mw_intro'][0] == '0' and actual[1]['mw_intro'][0] == '1'
        soundtrack.write_bytes(sound_data)
        video.unlink(); native(output, names, code=2)
        video.write_bytes(b'bad'); native(output, names, code=2)
        video.write_bytes(correct)
        (a / 'Video/mw_intro.bik').write_bytes(b'broken earlier owned movie')
        try:
            encode(archive, root / 'broken', True)
            raise AssertionError('Invalid owned movie was accepted')
        except ValueError as error:
            assert 'Invalid owned movie' in str(error), error
    print('movie media: four source masks match independent native frames and DSP sound; silent/shared/additive sources, aliases, three reloads, caches, legacy packs and invalid inputs PASS')


if __name__ == '__main__':
    main()
