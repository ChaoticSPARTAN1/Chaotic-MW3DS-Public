"""Check private HOME audio and the installed ExeFS metadata, without game assets in Git."""
import argparse
import array
import hashlib
import json
import math
from pathlib import Path
import struct
import sys
import wave


def u32(data, offset):
    return struct.unpack_from('<I', data, offset)[0]


def cia_exefs(data):
    align = lambda n: (n + 63) & ~63
    header, _, _, cert, ticket, tmd, _, content_size = struct.unpack_from('<IHHIIIIQ', data)
    start = sum(map(align, [header, cert, ticket, tmd]))
    content = data[start:start + content_size]
    assert content[0x100:0x104] == b'NCCH', 'CIA application is not a readable NCCH'
    assert content[0x18F] & 4, 'CIA application must be unencrypted for this check'
    offset, size = u32(content, 0x1A0) * 512, u32(content, 0x1A4) * 512
    exefs = content[offset:offset + size]
    files = {}
    for index in range(10):
        entry = index * 16
        name = exefs[entry:entry + 8].rstrip(b'\0').decode('ascii')
        if not name:
            continue
        off, length = struct.unpack_from('<II', exefs, entry + 8)
        payload = exefs[512 + off:512 + off + length]
        assert len(payload) == length, f'Truncated ExeFS {name}'
        expected = exefs[0xC0 + (9 - index) * 32:0xE0 + (9 - index) * 32]
        assert hashlib.sha256(payload).digest() == expected, f'Invalid ExeFS hash: {name}'
        files[name] = payload
    return content, files


def verify(banner, icon, cia=None, source_wav=None):
    assert len(icon) == 0x36C0 and icon[:4] == b'SMDH', 'Invalid HOME icon'
    flags = u32(icon, 0x2028)
    assert flags & 0x20, 'HOME icon is missing the extended-banner flag (0x20)'
    assert banner[:4] == b'CBMD', 'Invalid banner'
    offset = u32(banner, 0x84)
    audio = banner[offset:]
    assert audio[:4] == b'CWAV' and audio[4:6] == b'\xff\xfe', 'Invalid little-endian CWAV'
    assert u32(audio, 12) == len(audio), 'Truncated CWAV'
    info_offset, data_offset = u32(audio, 0x18), u32(audio, 0x24)
    assert audio[info_offset:info_offset + 4] == b'INFO', 'Missing CWAV INFO'
    assert audio[data_offset:data_offset + 4] == b'DATA', 'Missing CWAV DATA'
    info = audio[info_offset:]
    encoding, loop = info[8:10]
    rate, loop_start, frames, _, channels = struct.unpack_from('<IIIII', info, 12)
    assert encoding == 1 and loop == 0, 'Expected non-looping PCM16 banner audio'
    assert channels == 2 and loop_start == 0, 'HOME requires stereo banner audio'
    assert rate == 22050 and 0 < frames and 2.8 < frames / rate <= 3, 'Invalid banner clip length'
    pcm = []
    info_size = u32(info, 4)
    data_size = u32(audio, data_offset + 4)
    for channel in range(channels):
        channel_offset = 0x1C + u32(info, 0x24 + channel * 8)
        assert channel_offset + 20 <= info_size, 'Invalid channel reference'
        sample_offset = u32(info, channel_offset + 4)
        assert sample_offset >= 0 and 8 + sample_offset + frames * 2 <= data_size, 'Invalid sample reference'
        start = data_offset + 8 + sample_offset
        samples = array.array('h', audio[start:start + frames * 2])
        if sys.byteorder != 'little':
            samples.byteswap()
        assert len(samples) == frames, 'Truncated PCM channel'
        pcm.append(samples)
    peak = max(abs(v) for channel in pcm for v in channel)
    rms = math.sqrt(sum(v * v for channel in pcm for v in channel) / (frames * channels))
    assert peak > 1000 and rms > 100, 'Banner audio is silent or too quiet'
    if source_wav:
        with wave.open(str(source_wav), 'rb') as wav:
            assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate(), wav.getnframes()) == (2, 2, rate, frames)
            samples = array.array('h', wav.readframes(frames))
            if sys.byteorder != 'little':
                samples.byteswap()
            assert all(samples[channel::2] == pcm[channel] for channel in range(2)), 'Embedded PCM differs from clip'
    if cia:
        _, files = cia_exefs(cia)
        assert files['icon'] == icon, 'Packaged icon differs'
        assert files['banner'] == banner, 'Packaged banner differs'
    return {'flags': hex(flags), 'rate': rate, 'channels': channels, 'frames': frames,
            'seconds': frames / rate, 'peak': peak, 'rms': round(rms, 2),
            'ciaVerified': cia is not None, 'sourcePcmVerified': source_wav is not None}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--banner', type=Path, required=True)
    parser.add_argument('--icon', type=Path, required=True)
    parser.add_argument('--cia', type=Path)
    parser.add_argument('--wav', type=Path)
    args = parser.parse_args()
    print(json.dumps(verify(args.banner.read_bytes(), args.icon.read_bytes(),
                            args.cia.read_bytes() if args.cia else None, args.wav), indent=2))
