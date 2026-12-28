"""Check tracked source packaging and enforce repository policy before a push."""
import argparse
import io
import json
from pathlib import Path
import shutil
import subprocess
import sys

from privacy import content_issues, path_issue

ROOT = Path(__file__).resolve().parents[2]
DENIED = {'.iso','.rom','.nds','.3ds','.cia','.cxi','.3dsx','.elf','.smdh','.bsa',
          '.esm','.esp','.omwaddon','.omwscripts','.sav','.nif','.dds','.tga',
          '.png','.jpg','.jpeg','.bmp','.wav','.mp3','.ogg','.bnr','.zip','.7z',
          '.rar','.exe','.dll','.a','.o','.pem','.key','.p12','.pfx'}
DIRECTORIES = {'build','out','data','game-files','assets','.tools','.venv','local','internal','sd','bundled-mods'}


def run(*args):
    return subprocess.check_output(args,cwd=ROOT,text=True).strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pre-push',nargs=2,metavar=('REMOTE','URL'))
    parser.add_argument('--history', action='store_true', help='Audit historical blob contents offline too')
    args = parser.parse_args()
    policy = json.loads((ROOT/'REPOSITORY_POLICY.json').read_text())
    files = run('git','ls-files','-z').split('\0')
    # Read the index in one Git process, including staged bytes, rather than
    # starting a subprocess for every file on Windows.
    files = list(filter(None,files))
    batch = subprocess.run(['git','cat-file','--batch'],cwd=ROOT,
                           input=''.join(':'+name+'\n' for name in files).encode(),
                           stdout=subprocess.PIPE,check=True)
    stream = io.BytesIO(batch.stdout)
    blobs = {}
    for name in files:
        header=stream.readline().split()
        if len(header)!=3 or header[1]!=b'blob':
            raise ValueError('Cannot inspect staged file: '+name)
        blobs[name]=stream.read(int(header[2]))
        if stream.read(1)!=b'\n':raise ValueError('Invalid Git batch framing')
    errors = []
    for name in filter(None,files):
        p = Path(name)
        if issue := path_issue(name):errors.append(f'Forbidden private file: {name} ({issue})')
        if p.suffix.lower() in DENIED or p.parts[0] in DIRECTORIES or (p.parts[0]=='web-tool' and any(v in {'local','dist','build','__pycache__'} for v in p.parts[1:])) or (p.name.startswith('.env') and p.name!='.env.example'):
            errors.append(f'Forbidden tracked path: {name}')
            continue
        data = blobs[name]
        if b'\0' in data or len(data)>800000:
            errors.append(f'Binary or oversized tracked file: {name}')
        try:data.decode('utf-8-sig')
        except UnicodeDecodeError:errors.append(f'Non-text tracked file: {name}')
        for issue in content_issues(data):
            errors.append(f'Private content rejected: {name} ({issue}; value redacted)')
    for name in ('LICENSE','NOTICE.md','SECURITY.md','VISIBILITY_POLICY.md','AGENTS.md','third_party/LuaJIT-COPYRIGHT.txt'):
        if name not in files:errors.append(f'Missing license/policy: {name}')
    if args.history or args.pre_push:
        # Scan every reachable blob, including deleted files. Report object IDs
        # and categories only: diagnostics must not repeat a leaked value/path.
        objects = run('git','rev-list','--objects','--all').splitlines()
        ids = [line.split(' ', 1)[0] for line in objects if line]
        batch = subprocess.run(['git','cat-file','--batch'],cwd=ROOT,
                               input=('\n'.join(ids)+'\n').encode(),
                               stdout=subprocess.PIPE,check=True)
        history = io.BytesIO(batch.stdout)
        for oid in ids:
            header = history.readline().split()
            if len(header)!=3:raise ValueError('Cannot inspect historical object')
            data = history.read(int(header[2]))
            if history.read(1)!=b'\n':raise ValueError('Invalid history batch framing')
            if header[1]!=b'blob':continue
            if b'\0' in data or len(data)>800000:
                errors.append(f'Binary/oversized historical blob: {oid[:12]}')
                continue
            for issue in content_issues(data):
                errors.append(f'Private historical content: {oid[:12]} ({issue}; value redacted)')
    if args.pre_push:
        remote,url = args.pre_push
        repo = policy['github_repository']
        allowed = {f'https://github.com/{repo}',f'https://github.com/{repo}.git',f'git@github.com:{repo}.git'}
        if remote!='origin' or url not in allowed:errors.append('Push destination differs from the authorized repository')
        # Fail closed if gh cannot verify current visibility/ownership.
        try:
            state = json.loads(run('gh','repo','view',repo,'--json','visibility,owner'))
            required_visibility = policy.get('required_visibility')
            if required_visibility not in {'private', 'public'}:
                errors.append('Repository policy must require private or public visibility')
            elif state['visibility'] != required_visibility.upper() or state['owner']['login'] != policy['owner']:
                errors.append('Repository visibility or owner differs from its policy')
            if policy['permanently_private']:
                if required_visibility != 'private':
                    errors.append('Personal-only repository must remain private')
                collaborators=json.loads(run('gh','api',f'repos/{repo}/collaborators'))
                if any(c['login']!=policy['owner'] for c in collaborators):errors.append('Personal-only repository has additional collaborators')
        except (subprocess.SubprocessError,ValueError,KeyError):errors.append('Could not verify remote repository policy')
        scanner = shutil.which('gitleaks') or str(ROOT/'.tools/gitleaks.exe')
        if not Path(scanner).is_file():errors.append('Install Gitleaks locally before pushing')
        elif subprocess.run([scanner,'git','--no-banner','--redact','--log-level','error'],cwd=ROOT).returncode:
            errors.append('Gitleaks rejected this history')
    if errors:
        print('\n'.join(errors),file=sys.stderr)
        return 1
    print(f'Source-only policy PASS: {len(files)} tracked files; {policy["display_name"]}')
    return 0


if __name__=='__main__':
    raise SystemExit(main())
