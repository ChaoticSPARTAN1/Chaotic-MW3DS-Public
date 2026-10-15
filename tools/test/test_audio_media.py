"""Compare actual native DSP PCM against independent selected audio conversions."""
import audioop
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
import wave

import imageio_ffmpeg
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools/convert'))
from audio_media import SoundSet, convert_sound, flush_audio_caches
from mwfiles import Archives
from textures import shard_dir
from stage_impact import stage as stage_impact

STREAM_TRACKS = ('Custom/a-b.mp3', 'Custom/a_b.mp3', 'CUSTOM\\theme.wav',
                 'Music/Custom/theme.wav', 'Nested/shared.ogg', 'Nested/added.flac',
                 'missing.mp3', '../escape.mp3')


def tone(directory, path, frequency, seconds=0.11, odd=False):
    rate = 22050
    count = int(rate * seconds) | int(odd)
    samples = (np.sin(np.arange(count) * (2 * np.pi * frequency / rate)) * 14000).astype('<i2')
    stream = io.BytesIO()
    with wave.open(stream, 'wb') as output:
        output.setnchannels(1); output.setsampwidth(2); output.setframerate(rate)
        output.writeframes(samples.tobytes())
    target = directory / Path(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    if target.suffix in ('.mp3', '.ogg', '.flac'):
        codec = {'.mp3': 'libmp3lame', '.ogg': 'libvorbis', '.flac': 'flac'}[target.suffix]
        subprocess.run([imageio_ffmpeg.get_ffmpeg_exe(), '-v', 'error', '-y', '-i', 'pipe:0',
                        '-codec:a', codec, str(target)], input=stream.getvalue(), check=True)
    else:
        target.write_bytes(stream.getvalue())


def encode(archive, output, modular, disabled=()):
    collection = SoundSet(archive, output, modular)
    effects = [collection.convert('Sound/Fx/' + name + '.wav') for name in
               ('over', 'other', 'added', 'shared', 'fallback')]
    collision = [collection.convert('Sound/Fx/' + name + '.wav') for name in ('a-b', 'a_b')]
    assert collision[0] != collision[1]
    voice = collection.convert('Sound/Vo/test.mp3', rate=16000)
    # A voice/effect request for one path must not overwrite the other's rate.
    voice_effect = collection.convert('Sound/Vo/test.mp3')
    music = collection.convert('Music/Explore/test.mp3', 'music')
    added_music = collection.convert('Music/Explore/added.mp3', 'music')
    collection.convert('Music/Special/morrowind title.mp3', 'music')
    metadata = collection.music_metadata(['Music/Explore/test.mp3'])
    tracks = metadata['music_tracks']
    assert metadata['music'] == list(filter(None, [music, added_music]))
    assert not metadata['music_battle']
    rows = collection.build_profiles()
    flush_audio_caches()
    entries = [{'file': effects[0], 'volume': .2, 'min': 1, 'max': 10},
               {'file': effects[1], 'volume': .4, 'min': 2, 'max': 20},
               {'file': voice_effect, 'volume': .6, 'min': 3, 'max': 30}]
    chosen = 2 if 'rb' not in disabled else 1 if 'ra' not in disabled else 0
    game = {'cell': 'Test', 'chargen': False, 'audio_media_count': len(rows),
            'sounds': {'test': entries[2 if modular else chosen]},
            'voices': {'vo\\test.mp3': voice}, **metadata}
    if modular:
        game['sound_variants'] = [{'id': 'test', 'versions': [
            {'source': source, 'entry': entry} for source, entry in zip(('', 'ra', 'rb'), entries)]}]
    output.mkdir(parents=True, exist_ok=True)
    (output / 'game.json').write_text(json.dumps(game), encoding='utf-8')
    # Force the part-file reader rather than only testing an inline array.
    for index, part in enumerate((rows[:len(rows)//2], rows[len(rows)//2:])):
        (output / f'game_audio_media_{index}.json').write_text(json.dumps({'audio_media': part}), encoding='utf-8')
    return collection


def native(output, names, disabled=(), code=0):
    env = os.environ.copy()
    env.update(MW3DS_AUDIO_MEDIA_FIXTURE=str(output), MW3DS_DISABLED_ESP_IDS=','.join(disabled),
               MW3DS_AUDIO_LOGICAL_NAMES=','.join(names), NATIVE_AUDIO=str(output / 'capture.wav'),
               MW3DS_STREAM_MUSIC_NAMES=','.join(STREAM_TRACKS),
               NATIVE_SD=str(output / 'sd'))
    result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                            capture_output=True, text=True, timeout=40)
    assert result.returncode == code, result.stdout + result.stderr
    passes = [{}, {}, {}]
    for line in result.stdout.splitlines():
        if line.startswith(('AUDIOMEDIA\t', 'AUDIODEF\t', 'AUDIOVOICE\t', 'STREAMMUSIC\t')):
            kind, index, name, *values = line.split('\t')
            passes[int(index)][kind, name] = values
    return passes


def fnv(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-audio-media-') as temp:
        root = Path(temp).resolve()
        base, a, b, shared = (root / name for name in ('Data Files', 'a', 'b', 'shared'))
        for directory in (base, a, b, shared):
            directory.mkdir()
        for index, directory in enumerate((base, a, b)):
            tone(directory, 'Sound/Fx/over.wav', 200 + 250 * index, seconds=.09 + .01 * index, odd=True)
            tone(directory, 'Sound/Vo/test.mp3', 300 + 250 * index)
            tone(directory, 'Music/Explore/test.mp3', 400 + 250 * index)
            tone(directory, 'Music/Special/morrowind title.mp3', 500 + 250 * index, seconds=7.9)
            tone(directory, 'Music/Custom/theme.wav', 600 + 250 * index)
        tone(base, 'Music/Custom/a-b.mp3', 1730)
        tone(base, 'Music/Custom/a_b.mp3', 1830)
        tone(shared, 'Music/Nested/shared.ogg', 1930)
        tone(a, 'Music/Nested/added.flac', 2030)
        tone(base, 'Sound/Fx/other.wav', 1070)
        tone(base, 'Sound/Fx/a-b.wav', 1110)
        tone(base, 'Sound/Fx/a_b.wav', 1190)
        tone(base, 'Sound/Fx/fallback.mp3', 1170)
        tone(a, 'Sound/Fx/fallback.wav', 1270)
        tone(a, 'Sound/Fx/added.wav', 1370)
        tone(shared, 'Sound/Fx/shared.wav', 1470)
        tone(shared, 'Music/Explore/added.mp3', 1570)
        (root / 'asset-layers.json').write_text(json.dumps([
            {'path': str(a), 'sources': ['a']}, {'path': str(b), 'sources': ['b']},
            {'path': str(shared), 'sources': ['a', 'b']}]), encoding='utf-8')
        archive = Archives(data_files=base, overlays=[a, b, shared])
        output = root / 'modular'
        collection = encode(archive, output, True)
        names = list(collection.recipes)
        rows = collection.rows
        by_id = {row['id']: row for row in rows}
        assert len(rows) == 12, by_id.keys()
        assert len(collection.retained('snd')) > sum(logical.startswith('snd/') for logical in collection.recipes)
        states = []
        for bits in itertools.product((False, True), repeat=4):
            disabled = tuple(name for name, off in zip(('a', 'b', 'ra', 'rb'), bits) if off)
            passes = native(output, names, disabled)
            assert passes[0] == passes[2], (disabled, passes)
            reference = root / ('reference-' + ''.join(str(int(bit)) for bit in bits))
            independent = encode(archive.with_disabled(disabled), reference, False, disabled)
            expected = native(reference, names)[0]
            assert passes[1] == expected, (disabled, passes[1], expected)
            stream = lambda key: passes[1]['STREAMMUSIC', key]
            assert stream('Custom/a-b.mp3')[2] != stream('Custom/a_b.mp3')[2]
            assert stream('CUSTOM\\theme.wav') == stream('Music/Custom/theme.wav')
            assert (stream('Nested/shared.ogg')[0] != '0') == (not {'a', 'b'} <= set(disabled))
            assert (stream('Nested/added.flac')[0] != '0') == ('a' not in disabled)
            assert stream('missing.mp3') == stream('../escape.mp3') == ['0', '0', '0']
            # Independently decode an actual encoded effect: DSP receives the same
            # PCM samples, including the odd final sample and the declared rate.
            logical = 'snd/sound_fx_over.snd'
            file = reference / 'snd' / shard_dir(logical[4:]) / logical[4:]
            data = file.read_bytes(); rate, samples = struct.unpack_from('<II', data, 4)
            pcm, _ = audioop.adpcm2lin(data[12:], 2, None)
            values = passes[1]['AUDIOMEDIA', logical]
            assert values[:3] == [str(samples), str(rate), str(fnv(pcm[:samples * 2]))], values
            assert values[3] == f'{samples/rate:.6f}'
            assert passes[1]['AUDIOMEDIA', 'snd/sound_fx_added.snd'][0] == ('0' if 'a' in disabled else '2425')
            shared_on = not {'a', 'b'} <= set(disabled)
            assert (passes[1]['AUDIOMEDIA', 'snd/sound_fx_shared.snd'][0] != '0') == shared_on
            assert passes[1]['AUDIOMEDIA', 'snd/sound_vo_test_r16000.snd'][1] == '16000'
            assert passes[1]['AUDIOMEDIA', 'snd/sound_vo_test.snd'][1] == '22050'
            states.append(passes[1]['AUDIOMEDIA', logical][2])
        assert len(set(states)) == 3
        # Existing private packs have no source table and may have one missing
        # final ADPCM byte. Keep their former zero-filled final sample behavior.
        legacy = reference / 'snd' / shard_dir('sound_fx_over.snd') / 'sound_fx_over.snd'
        data = legacy.read_bytes(); samples = struct.unpack_from('<I', data, 8)[0]
        assert samples & 1
        legacy.write_bytes(data[:-1])
        old = native(reference, names)[0]['AUDIOMEDIA', 'snd/sound_fx_over.snd']
        pcm, _ = audioop.adpcm2lin(data[12:-1] + b'\0', 2, None)
        assert old[:3] == [str(samples), '22050', str(fnv(pcm[:samples * 2]))], old
        legacy.write_bytes(data)
        # Early Impact packs had the opposite issue: extra encoded payload after
        # an understated count. Existing packs still play that declared prefix.
        old_samples = samples // 2
        legacy.write_bytes(data[:8] + struct.pack('<I', old_samples) + data[12:])
        old = native(reference, names)[0]['AUDIOMEDIA', 'snd/sound_fx_over.snd']
        pcm, _ = audioop.adpcm2lin(data[12:], 2, None)
        assert old[:3] == [str(old_samples), '22050', str(fnv(pcm[:old_samples * 2]))], old
        legacy.write_bytes(data)
        # New Impact staging rewrites an old broken output and retains the full
        # source length; repeat staging tracks a same-path waveform replacement.
        impacts = root / 'Impact Files'; impact_out = root / 'impact-out'
        tone(impacts, 'Sound/Fx/impact/dmg1/clip.wav', 330, seconds=.13, odd=True)
        impact_name = 'impact_dmg1_01.snd'
        impact_file = impact_out / 'snd' / shard_dir(impact_name) / impact_name
        impact_file.parent.mkdir(parents=True)
        impact_file.write_bytes(data[:8] + struct.pack('<I', old_samples) + data[12:])
        assert stage_impact(impacts, impact_out)['dmg1'] == [impact_name]
        impact_data = impact_file.read_bytes(); expected_samples = int(22050 * .13) | 1
        assert struct.unpack_from('<I', impact_data, 8)[0] == expected_samples
        assert len(impact_data) == 12 + (expected_samples + 1) // 2
        tone(impacts, 'Sound/Fx/impact/dmg1/clip.wav', 880, seconds=.13, odd=True)
        stage_impact(impacts, impact_out)
        assert impact_file.read_bytes() != impact_data
        # Same virtual path and length, changed waveform: cached SND must change.
        cached = root / 'cache-check'
        first = convert_sound(archive, 'Sound/Fx/over.wav', cached, shard=True)
        path = cached / shard_dir(first) / first
        before = path.read_bytes()
        tone(b, 'Sound/Fx/over.wav', 1900, seconds=.11, odd=True)
        assert convert_sound(archive, 'Sound/Fx/over.wav', cached, shard=True) == first
        assert path.read_bytes() != before
        # Corrupt cached output is rebuilt even when the source signature is unchanged.
        correct = path.read_bytes(); path.write_bytes(correct[:20] + b'X' + correct[21:])
        convert_sound(archive, 'Sound/Fx/over.wav', cached, shard=True)
        assert path.read_bytes() == correct
        # Malformed profile sections and selected output names fail load.
        part = output / 'game_audio_media_0.json'; original = part.read_text(encoding='utf-8')
        for mutate in ('missing', 'duplicate', 'escape', 'bytes', 'crc', 'profiles'):
            value = json.loads(original)
            row = value['audio_media'][0]
            if mutate == 'missing': value['audio_media'].pop()
            elif mutate == 'duplicate': value['audio_media'].append(copy.deepcopy(row))
            elif mutate == 'escape': row['id'] = 'snd/../escape.snd'
            elif mutate == 'bytes': row['profiles'][0]['bytes'] = -1
            elif mutate == 'crc': row['profiles'][0]['crc'] = 'invalid'
            elif mutate == 'profiles': row['profiles'] = []
            part.write_text(json.dumps(value), encoding='utf-8')
            native(output, names, code=2)
        part.write_text(original, encoding='utf-8')
        manifest = output / 'game.json'; original_manifest = manifest.read_text(encoding='utf-8')
        value = json.loads(original_manifest); value['audio_media_count'] += 1
        manifest.write_text(json.dumps(value), encoding='utf-8'); native(output, names, code=2)
        manifest.write_text(original_manifest, encoding='utf-8')
        for mutate in ('missing-version', 'version', 'count', 'path', 'file', 'type', 'duplicate'):
            value = json.loads(original_manifest)
            if mutate == 'missing-version': value.pop('music_catalog_version')
            elif mutate == 'version': value['music_catalog_version'] = 2
            elif mutate == 'count': value['music_tracks_count'] += 1
            elif mutate == 'path': value['music_tracks']['../escape.mp3'] = 'music_escape.snd'
            elif mutate == 'file': value['music_tracks']['custom/a-b.mp3'] = '../escape.snd'
            elif mutate == 'type': value['music_tracks'] = []
            text = json.dumps(value)
            if mutate == 'duplicate':
                key = '"custom/a-b.mp3": "' + value['music_tracks']['custom/a-b.mp3'] + '"'
                text = text.replace(key, key + ', ' + key)
            manifest.write_text(text, encoding='utf-8'); native(output, names, code=2)
        # Old catalogs remain usable through the legacy generated-name path.
        value = json.loads(original_manifest)
        for key in ('music_tracks', 'music_catalog_version', 'music_tracks_count'):
            value.pop(key)
        manifest.write_text(json.dumps(value), encoding='utf-8')
        legacy_streams = native(output, names)[0]
        assert legacy_streams['STREAMMUSIC', 'CUSTOM\\theme.wav'][0] != '0'
        manifest.write_text(original_manifest, encoding='utf-8')
        row = by_id['snd/sound_fx_over.snd']
        earlier = next(profile for profile in row['profiles'] if profile['versions'] == (0,))
        earlier_file = output / 'snd' / shard_dir(earlier['file']) / earlier['file']
        earlier_data = earlier_file.read_bytes(); earlier_file.unlink()
        native(output, names)  # An unused missing alternative leaves the enabled choice intact.
        native(output, names, ('a', 'b'), code=2)
        earlier_file.write_bytes(earlier_data)
        # A payload byte can keep its valid SND header/length; playback CRC rejects
        # it before queuing PCM. The disabled, unused alternative still loads.
        latest = next(profile for profile in row['profiles'] if profile['file'] == 'sound_fx_over.snd')
        file = output / 'snd' / shard_dir(latest['file']) / latest['file']
        good = file.read_bytes(); file.write_bytes(good[:12] + bytes([good[12] ^ 255]) + good[13:])
        passes = native(output, names, ('a', 'b'))
        assert passes[0]['AUDIOMEDIA', row['id']][:3] == ['0', '0', '0']
        assert passes[1]['AUDIOMEDIA', row['id']][0] != '0'
        file.unlink(); native(output, names, code=2)
        file.write_bytes(b'bad'); native(output, names, code=2)
        file.write_bytes(good)
        music_name = 'music_explore_test.snd'
        music_file = output / 'music' / music_name
        music_data = music_file.read_bytes()
        music_file.write_bytes(music_data[:12] + bytes([music_data[12] ^ 255]) + music_data[13:])
        passes = native(output, names, ('a', 'b'))
        assert passes[0]['AUDIOMEDIA', 'music/' + music_name][:3] == ['0', '0', '0']
        assert passes[1]['AUDIOMEDIA', 'music/' + music_name][0] == '16384'
        music_file.write_bytes(music_data)
        custom_file = output / 'music/music_custom_theme.snd'
        custom_data = custom_file.read_bytes()
        custom_file.write_bytes(custom_data[:12] + bytes([custom_data[12] ^ 255]) + custom_data[13:])
        passes = native(output, names, ('a', 'b'))
        assert passes[0]['STREAMMUSIC', 'CUSTOM\\theme.wav'] == ['0', '0', '0']
        assert passes[1]['STREAMMUSIC', 'CUSTOM\\theme.wav'][0] != '0'
        custom_file.write_bytes(custom_data)
        # Bad earlier owned audio must not be hidden by the valid latest source.
        (a / 'Sound/Fx/over.wav').write_bytes(b'broken owned WAV')
        try:
            encode(archive, root / 'broken-owned', True)
            raise AssertionError('Corrupt owned source audio was accepted')
        except ValueError as error:
            assert 'Invalid owned audio' in str(error), error
    print('audio media: 16 record/asset states, independent DSP PCM, MP3/WAV/OGG/FLAC, script music catalog, filename collisions, shared/additive absence, three reloads, source/output caches and invalid files PASS')


def selected_music():
    """Exercise the owner's installed music through the real script entry point."""
    stage = ROOT / 'build/actor-clean-source-stage'
    archive = Archives(data_files=stage / 'Data Files', overlays=json.loads(
        (stage / 'asset-overlays.json').read_text(encoding='utf-8')))
    output = ROOT / 'build/music-catalog-selected'
    collection = SoundSet(archive, output, True)
    metadata = collection.music_metadata()
    tracks = metadata['music_tracks']
    rows = collection.build_profiles()
    flush_audio_caches()
    game = {'cell': 'Test', 'chargen': False, **metadata, 'audio_media_count': len(rows), 'audio_media': rows}
    output.mkdir(exist_ok=True)
    (output / 'game.json').write_text(json.dumps(game), encoding='utf-8')
    env = os.environ.copy()
    env.update(MW3DS_AUDIO_MEDIA_FIXTURE=str(output), MW3DS_AUDIO_LOGICAL_NAMES=','.join(collection.recipes),
               MW3DS_STREAM_MUSIC_NAMES=','.join(tracks), MW3DS_DISABLED_ESP_IDS='',
               NATIVE_SD=str(output / 'sd'), NATIVE_AUDIO=str(output / 'capture.wav'))
    result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                            capture_output=True, text=True, timeout=60)
    assert result.returncode == 0, result.stdout + result.stderr
    streams = [line.split('\t') for line in result.stdout.splitlines() if line.startswith('STREAMMUSIC\t')]
    assert tracks and len(streams) == len(tracks) * 3
    assert all(int(line[3]) > 0 and int(line[4]) == 22050 for line in streams)
    assert [line[2:] for line in streams if line[1] == '0'] == [line[2:] for line in streams if line[1] == '2']
    print(result.stdout)
    print('Installed music:', len(tracks), 'tracks,', len(rows), 'source profiles; native StreamMusic PCM and three reloads PASS')


if __name__ == '__main__':
    selected_music() if '--selected-music' in sys.argv else main()
