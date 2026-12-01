"""Select matched source assets; deployment remains the project's full MSBuild step."""
import argparse
import hashlib
import json
from pathlib import Path

from horse_motion_sources import ROOT,SOURCE
from horse_motion_private_sources import sync


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest() if path.exists() else None


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('mode',choices=('candidate','baseline'))
    parser.add_argument('--check',action='store_true')
    args=parser.parse_args()
    package=ROOT/'assets/game/horse-motion-native-candidate'
    manifest=json.loads((package/'manifest.json').read_text())
    operations=[]
    for row in manifest['files']:
        relative=Path(row['path']);destination=ROOT/'mod'/relative
        assert digest(destination) in (row['sha256'],row['source_sha256']), f'changed outside this package: {destination}'
        source=(package if args.mode=='candidate' else SOURCE)/relative
        expected=row['sha256'] if args.mode=='candidate' else row['source_sha256']
        assert digest(source)==expected,f'missing or altered package input: {source}'
        operations.append((destination,source if expected else None))
    life=ROOT/'assets/game/horse-life'
    for row in json.loads((life/'manifest.json').read_text())['files']:
        source=life/row['path'];destination=ROOT/'mod'/row['path']
        assert digest(source)==row['sha256'],f'altered life package: {source}'
        assert digest(destination) in (None,row['sha256']),f'changed outside this package: {destination}'
        operations.append((destination,source))
    config=ROOT/'config/NewVegasDrivables.ini';text=config.read_text();lines=text.splitlines(keepends=True)
    count=life_count=inertia_count=0
    for i,line in enumerate(lines):
        if line.startswith('bMountContinuousCanter='):
            assert line.strip() in ('bMountContinuousCanter=0','bMountContinuousCanter=1')
            lines[i]='bMountContinuousCanter='+('1' if args.mode=='candidate' else '0')+'\n';count+=1
        if line.startswith('bMountLife='):
            assert line.strip() in ('bMountLife=0','bMountLife=1')
            lines[i]='bMountLife='+('1' if args.mode=='candidate' else '0')+'\n';life_count+=1
        if line.startswith('bMountRiderInertia='):
            assert line.strip() in ('bMountRiderInertia=0','bMountRiderInertia=1')
            lines[i]='bMountRiderInertia='+('1' if args.mode=='candidate' else '0')+'\n';inertia_count+=1
    assert count==life_count==inertia_count==12,'horse profile set changed; review selection first'
    if not args.check:
        for destination,source in operations:
            if source:
                destination.parent.mkdir(parents=True,exist_ok=True);destination.write_bytes(source.read_bytes())
            elif destination.exists():destination.unlink()
        config.write_text(''.join(lines))
    sync(ROOT/'mod', args.check)
    print(('checked' if args.check else 'selected'),args.mode,'for 152 assets and 12 profiles; run full Release/Win32 MSBuild to deploy')


if __name__=='__main__':main()
