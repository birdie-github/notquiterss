#!/usr/bin/env python3
"""Package the verified Windows deployment without modifying the ZIP payload."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


def manifest(stage, project):
    records = []
    exe = project['executable'] + '.exe'
    if not (stage / exe).is_file():
        raise ValueError(f'Missing {exe}')
    for path in sorted(stage.rglob('*')):
        if path.is_symlink() or getattr(path.lstat(), 'st_file_attributes', 0) & 0x400:
            raise ValueError(f'Reparse point in package: {path}')
        if path.is_dir():
            continue
        rel = str(path.relative_to(stage)).replace('/', '\\')
        # Keep this allowlist in sync with ManagedPath in the installer.
        if not (rel == exe or rel.lower().endswith('.dll') or
                rel.startswith(project['root'] + '\\') or rel == 'qt.conf'):
            raise ValueError(f'Unexpected deployment file: {rel}')
        records.append(hashlib.sha256(path.read_bytes()).hexdigest() + ' ' + rel + '\n')
    body = ''.join(records)
    checksum = hashlib.sha256(body.encode('utf-16le')).hexdigest()
    return ('NQR1 ' + checksum + '\n' + body).encode('utf-8-sig')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--stage', type=Path, default=Path('_build/release/target'))
    parser.add_argument('--output', type=Path, default=Path('_build/installer'))
    parser.add_argument('--iscc', default=shutil.which('iscc') or
                        r'C:\Program Files (x86)\Inno Setup 6\ISCC.exe')
    args = parser.parse_args()
    project = json.loads(Path('_build/generated/project-build.json').read_text(encoding='utf-8'))
    script = Path(__file__).resolve().parents[1] / 'packaging/windows/notquiterss.iss'
    args.output.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        Path(tmp, 'install.manifest').write_bytes(manifest(args.stage, project))
        Path(tmp, project['portableMarker']).touch()
        defines = {'Product': project['name'], 'Release': project['version'],
                   'NumericRelease': project['numericVersion'], 'BundleId': project['bundleId'],
                   'AppExe': project['executable'] + '.exe', 'ResourceRoot': project['root'],
                   'Database': project['database'], 'Marker': project['portableMarker'],
                   'Stage': args.stage.resolve(), 'Meta': tmp}
        subprocess.run([args.iscc, '/Qp', f'/O{args.output.resolve()}',
                        *(f'/D{k}={v}' for k, v in defines.items()), str(script)], check=True)


if __name__ == '__main__':
    main()
