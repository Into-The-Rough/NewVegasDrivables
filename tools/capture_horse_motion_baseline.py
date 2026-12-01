"""Capture the installed riding inputs before replacing a matched asset set."""
import configparser
import hashlib
import json
import subprocess
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
INSTALLED = Path('/mnt/d/Modding/VNV/mods/New Vegas Drivables')
OUTPUT = ROOT / 'build/horse-motion-implementation/baseline'


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    manifest = OUTPUT / 'manifest.json'
    if manifest.exists():
        raise SystemExit('baseline already exists; preserve it rather than recapturing changed inputs')
    paths = [INSTALLED / 'NVSE/Plugins' / ('NewVegasDrivables.'+ext) for ext in ('dll', 'pdb')]
    paths += list((INSTALLED / 'meshes/drivables/hap_horse').rglob('*'))
    paths += list((INSTALLED / 'meshes/characters/_male/idleanims/drivables/horse_pack').rglob('*'))
    paths += [INSTALLED / 'config/NewVegasDrivables.ini']
    config = configparser.ConfigParser(interpolation=None, strict=False)
    config.read(paths[-1])
    rows = []
    with zipfile.ZipFile(OUTPUT / 'installed.zip', 'x', zipfile.ZIP_DEFLATED) as archive:
        for path in sorted(set(paths)):
            if path.is_dir():
                continue
            content = path.read_bytes()
            relative = path.relative_to(INSTALLED)
            archive.writestr(relative.as_posix(), content)
            source = ROOT / ('Release' if path.suffix.lower() in ('.dll', '.pdb') else
                             'config' if relative.parts[0] == 'config' else 'mod')
            source = source / (path.name if relative.parts[0] in ('NVSE', 'config') else relative)
            rows.append({'path': relative.as_posix(), 'sha256': hashlib.sha256(content).hexdigest(),
                         'source_matches': source.is_file() and source.read_bytes() == content})
    report = {'source_commit': subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip(),
              'source_status': subprocess.check_output(['git', 'status', '--short'], cwd=ROOT, text=True),
              'installed_root': r'D:\Modding\VNV\mods\New Vegas Drivables', 'files': rows,
              'profiles': {section: dict(config[section]) for section in config if
                           config[section].get('blivingmount', '').lower() in ('1', 'true', 'yes')}}
    manifest.write_text(json.dumps(report, indent=2)+'\n')
    print(f'captured {len(rows)} files; {sum(not row["source_matches"] for row in rows)} source differences')


if __name__ == '__main__':
    main()
