#!/usr/bin/env python3
"""Assemble the portable author kit from explicit public tool directories."""
import argparse
from pathlib import Path
import zipfile

ROOT = Path(__file__).resolve().parents[2]


def build(output):
    files = {ROOT / 'tools/drivables_author.py', ROOT / 'tools/build_phys_proxy.py', ROOT / 'tools/make_esp.py'}
    suffixes = {'.py', '.json', '.ini', '.nif', '.esp', '.dds', '.md', '.txt'}
    for path in (ROOT / 'tools/author_kit').rglob('*'):
        if path.is_file() and path.suffix.lower() in suffixes and '__pycache__' not in path.parts:
            if path.is_symlink():
                raise ValueError('symlink is not a kit resource: ' + str(path))
            files.add(path)
    for name in ('VEHICLE_ADDONS.html', 'VEHICLE_ADDON_DESIGN.html'):
        guide = ROOT / 'docs' / name
        if guide.is_file():
            files.add(guide)
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix(output.suffix + '.tmp')
    with zipfile.ZipFile(temporary, 'w', compression=zipfile.ZIP_DEFLATED) as archive:
        for path in sorted(files):
            relative = path.relative_to(ROOT).as_posix()
            if relative == 'docs/VEHICLE_ADDONS.html':
                text = path.read_text(encoding='utf-8').replace('<a href="../dist/DrivablesAuthorKit.zip">author kit</a>', '<a href="../README.md">author kit</a>')
                archive.writestr(relative, text)
            else:
                archive.write(path, relative)
        archive.write(ROOT / 'tools/author_kit/requirements.txt', 'requirements.txt')
        archive.write(ROOT / 'tools/author_kit/README.md', 'README.md')
        archive.write(ROOT / 'tools/author_kit/LICENSE.txt', 'LICENSE.txt')
    temporary.replace(output)
    print(f'Bundled {len(files) + 3} files: {output}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=ROOT / 'dist/DrivablesAuthorKit.zip')
    build(parser.parse_args().output)
