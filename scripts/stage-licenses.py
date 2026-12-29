#!/usr/bin/env python3
"""Stage redistribution notices after dependency collection and before packaging."""
import argparse
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]
LICENSES = ROOT / 'packaging/licenses'


def copy_notice(source, target):
    if not source.read_bytes().strip():
        raise ValueError(f'Empty license file: {source}')
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)


def stage_windows(deploy, prefix, dest):
    # Match the actual deployment, including DLLs copied by windeployqt.
    dlls = [p.name.lower() for p in deploy.rglob('*') if p.suffix.lower() == '.dll']
    packages = {
        ('libgcc_s_', 'libstdc++-'): ('gcc/COPYING3', 'gcc/COPYING.RUNTIME'),
        ('libwinpthread-',): ('libwinpthread/COPYING',),
        ('libiconv-',): ('libiconv/COPYING', 'libiconv/COPYING.LIB', 'libiconv/README',
                        'libiconv/libcharset/COPYING.LIB'),
        ('zlib1.',): ('zlib/LICENSE',),
        ('libxml2-',): ('libxml2/COPYING',),
    }
    for names, files in packages.items():
        if any(dll.startswith(names) for dll in dlls):
            for file in files:
                copy_notice(prefix / 'share/licenses' / file, dest / file)


def stage(dest, deps, qt_version):
    copy_notice(ROOT / 'COPYING', dest / 'COPYING')
    copy_notice(LICENSES / 'LGPL-3.0.txt', dest / 'Qt/LGPL-3.0.txt')
    if not qt_version.startswith(('5.', '6.')):
        raise ValueError('Missing or unsupported Qt version')
    (dest / 'Qt/NOTICE.txt').write_text(
        f'This distribution uses Qt {qt_version} under the GNU Lesser General Public License, version 3.\n'
        'See LGPL-3.0.txt and the GNU GPL version 3 in ../COPYING.\n'
        'Qt source releases: https://download.qt.io/archive/qt/\n'
        'Third-party components: https://doc.qt.io/qt-' + qt_version[0] + '/licenses-used-in-qt.html\n',
        encoding='utf-8')
    for prefix, name, license_file in [('install', 'qtsingleapplication', 'BSD-3-Clause.txt'),
                                      ('miniaudio', 'miniaudio', 'LICENSE')]:
        source = deps / prefix / 'share/licenses' / name
        for file in (license_file, 'SOURCE.txt'):
            copy_notice(source / file, dest / name / file)
    bsd = (dest / 'qtsingleapplication/BSD-3-Clause.txt').read_text(encoding='utf-8')
    if '<owner>' in bsd or '<year>' in bsd:
        raise ValueError('Unfilled QtSingleApplication copyright notice')
    # Keep standalone upstream notices even when a package manager only
    # provides a reference to a system-wide license directory.
    copy_notice(LICENSES / 'libxml2-Copyright', dest / 'libxml2/Copyright')
    copy_notice(LICENSES / 'libxml2-additional.txt', dest / 'libxml2/additional.txt')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--dest', type=Path, required=True)
    parser.add_argument('--deps', type=Path, required=True)
    parser.add_argument('--qt-version', required=True)
    parser.add_argument('--windows', nargs=2, type=Path, metavar=('DEPLOY', 'MINGW_PREFIX'))
    args = parser.parse_args()
    stage(args.dest, args.deps, args.qt_version)
    if args.windows:
        stage_windows(*args.windows, args.dest)
