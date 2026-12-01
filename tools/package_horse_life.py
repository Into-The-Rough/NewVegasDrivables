"""Promote verified native clips and their readback evidence into the game package."""
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def main():
    work=ROOT/'build/horse-life'
    report=json.loads((work/'roundtrip.json').read_text())
    assert len(report)==71
    assert all(row['support_error']<.03 and row['horse_foot_error']<.03 and row['arm_local_error']<.003
               and row['hand_separation']<.05 and row['body_clearance']>0 for row in report.values())
    assert all(row['grip_error']<.1 for name,row in report.items() if not name.endswith('blends'))
    contract=json.loads((work/'asset-contract.json').read_text())
    assert contract['files']==104 and contract['max_quaternion_error']<.00001
    manifest=json.loads((work/'manifest.json').read_text())
    package=ROOT/'assets/game/horse-life'
    for row in manifest['files']:
        source=work/'staged'/row['path']
        assert hashlib.sha256(source.read_bytes()).hexdigest()==row['sha256']
        for root in (package,ROOT/'mod'):
            destination=root/row['path'];destination.parent.mkdir(parents=True,exist_ok=True)
            destination.write_bytes(source.read_bytes())
    manifest['evidence']={}
    for name in ('authoring.json','asset-contract.json','roundtrip.json'):
        source=work/name;destination=package/'evidence'/name
        destination.parent.mkdir(parents=True,exist_ok=True)
        destination.write_bytes((json.dumps(json.loads(source.read_text()),indent=2)+'\n').encode())
        manifest['evidence'][name]=hashlib.sha256(destination.read_bytes()).hexdigest()
    (package/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print('packaged 104 native life clips and three evidence reports')


if __name__=='__main__':main()
