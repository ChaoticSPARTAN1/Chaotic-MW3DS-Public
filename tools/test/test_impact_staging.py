"""Rebuilding a pack must preserve baseline first-person data when VFX part numbers move."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'convert'))
from stage_impact import _pack, _unpack, write_visuals


def main():
    with tempfile.TemporaryDirectory(prefix='mw3ds-impact-staging-') as temporary:
        out = Path(temporary)
        base = {'firstperson': {'weapons': {'sword': 'sword_piece'}, 'vfx': {'fire': 'fire_piece'}}}
        p0 = out / 'game_firstperson_0.json'
        _pack(p0, base)
        # Old metadata can point at a part now owned by a larger baseline conversion.
        assert write_visuals(out, {'impact_dust': 'dust_piece'}, 0) == 1
        assert _unpack(p0) == base
        assert write_visuals(out, {'impact_dust': 'new_dust'}, 1) == 1
        assert len(list(out.glob('game_firstperson_*.json'))) == 2
        assert _unpack(out / 'game_firstperson_1.json')['firstperson']['vfx']['impact_dust'] == 'new_dust'
        changed_base = {'firstperson': {'armor': {'cuirass': 'torso_piece'}}}
        _pack(out / 'game_firstperson_1.json', changed_base)
        assert write_visuals(out, {'impact_dust': 'dust_piece'}, 1) == 2
        assert _unpack(p0) == base and _unpack(out / 'game_firstperson_1.json') == changed_base
    with tempfile.TemporaryDirectory(prefix='mw3ds-impact-single-') as temporary:
        out = Path(temporary); path = out / 'game_firstperson.json'
        _pack(path, base)
        _pack(out / 'game_firstperson_media_0.json', {'firstperson_media': []})
        assert write_visuals(out, {'impact_dust': 'dust_piece'}, None) is None
        value = _unpack(path)
        assert value['firstperson']['weapons'] == base['firstperson']['weapons']
        assert value['firstperson']['vfx'] == {'fire': 'fire_piece', 'impact_dust': 'dust_piece'}
    print('Impact staging preserves baseline first-person data across part-number changes, repeated staging and single-file packs PASS')


if __name__ == '__main__':
    main()
