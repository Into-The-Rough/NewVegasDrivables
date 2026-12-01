"""Check the selected horse package and installed files against this checkout."""
import argparse
import hashlib
import json
import os
from pathlib import Path
from horse_motion_private_sources import FILES, sync

ROOT=Path(__file__).resolve().parents[1]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file() else None


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--installed-root',type=Path,default=Path(
        'D:/Modding/VNV/mods/New Vegas Drivables' if os.name=='nt' else '/mnt/d/Modding/VNV/mods/New Vegas Drivables'))
    parser.add_argument('--record',action='store_true',help='record matching file identities after a successful build')
    args=parser.parse_args()
    sync(ROOT/'mod', check=True)
    package=ROOT/'assets/game/horse-motion-native-candidate'
    errors=[]
    files=[('NVSE/Plugins/NewVegasDrivables.dll',ROOT/'Release/NewVegasDrivables.dll'),
           ('NVSE/Plugins/NewVegasDrivables.pdb',ROOT/'Release/NewVegasDrivables.pdb'),
           ('config/NewVegasDrivables.ini',ROOT/'config/NewVegasDrivables.ini'),
           ('meshes/drivables/effects/horse_hoof_dust.nif',ROOT/'mod/meshes/drivables/effects/horse_hoof_dust.nif')]
    for kind in ('snow','water','dust_fast','snow_fast','water_fast','dust_scuff','snow_scuff','water_scuff'):
        relative=f'meshes/drivables/effects/horse_hoof_{kind}.nif'
        files.append((relative,ROOT/'mod'/relative))
    for selected in (package,ROOT/'assets/game/horse-life'):
        content=json.loads((selected/'manifest.json').read_text())
        for row in content['files']:
            relative=row['path']
            for source in (selected/relative,ROOT/'mod'/relative):
                if digest(source)!=row['sha256']:errors.append('source mismatch: '+str(source))
            files.append((relative,selected/relative))
        for name,expected in content['evidence'].items():
            if digest(selected/'evidence'/name)!=expected:errors.append('evidence mismatch: '+name)
    for manifest in ('manifest.json', 'audio.json'):
        content=json.loads((ROOT/'assets/game/horse-reactions'/manifest).read_text())
        for row in content['files']:
            relative=row['path']
            source=ROOT/'mod'/relative
            if digest(source)!=row['sha256']:errors.append('reaction source mismatch: '+relative)
            files.append((relative,source))
    files.append(('docs/licenses/Horse Nicker.md',ROOT/'mod/docs/licenses/Horse Nicker.md'))
    rows=[]
    files.extend((private, ROOT/'mod'/private) for private, _ in FILES)
    for relative,source in files:
        expected=digest(source);actual=digest(args.installed_root/relative)
        if expected is None or actual!=expected:errors.append('installed mismatch: '+relative)
        rows.append({'path':relative,'sha256':expected,'installed_matches':expected is not None and actual==expected})
    if errors:
        raise SystemExit('\n'.join(errors))
    if args.record:
        report={'build':'Release|Win32','verification':'file identities after full post-build deployment',
                'installed_root':str(args.installed_root),'files':rows}
        (package/'deployment.json').write_text(json.dumps(report,indent=2)+'\n')
        (ROOT/'assets/game/horse-life/deployment.json').write_text(json.dumps(report,indent=2)+'\n')
    print('MATCHED:',len(rows),'installed files; selected assets and package evidence match')


if __name__=='__main__':main()
