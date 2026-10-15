"""TES3 Latin-1 names must use the same lowercase form in conversion and native lookup."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    latin = ''.join(map(chr, range(256)))
    # Other UTF-8 sequences stay intact. An invalid C3 prefix must not swallow
    # the next ordinary ASCII letter, which still needs to be lowercased.
    raw = latin.encode('utf-8') + 'ЖA🛠É'.encode('utf-8') + b'\xc3A\xc3'
    expected = latin.lower().encode('utf-8') + 'Жa🛠é'.encode('utf-8') + b'\xc3a\xc3'
    with tempfile.TemporaryDirectory(prefix='mw3ds-case-fold-') as temporary:
        root = Path(temporary)
        (root / 'case.bin').write_bytes(raw)
        (root / 'queries.txt').write_text('ÉPÉE;épée;Épée;missing', encoding='utf-8')
        (root / 'game.json').write_text(json.dumps({'cell': 'Test', 'chargen': False,
            'objects': {'épée': {'id': 'épée', 'name': 'Épée de test', 'type': 'WEAP', 'weight': 1}}}), encoding='utf-8')
        env = os.environ.copy()
        env.update(MW3DS_CASE_FOLD_FIXTURE=str(root),
                   NATIVE_SD=str(root / 'sd'))
        result = subprocess.run([ROOT / 'build/native/mw3ds-native.exe'], cwd=ROOT, env=env,
                                capture_output=True, text=True, encoding='utf-8', timeout=30)
        assert result.returncode == 0, result.stdout + result.stderr
        folded = next(line.split('\t')[1] for line in result.stdout.splitlines() if line.startswith('CASEFOLD\t'))
        assert bytes.fromhex(folded) == expected
        lookups = dict(line.split('\t')[1:] for line in result.stdout.splitlines() if line.startswith('CASELOOKUP\t'))
        assert lookups == {'ÉPÉE': 'épée', 'épée': 'épée', 'Épée': 'épée', 'missing': ''}, lookups
    print('Latin-1 lowercase: all 256 codepoints match Python; actual accented object lookup, other UTF-8 bytes and invalid-prefix handling PASS')


if __name__ == '__main__':
    main()
