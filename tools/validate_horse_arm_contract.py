"""Verify the arm repair preserves native KF metadata and every unrelated track."""
import json
import hashlib
from pathlib import Path

from validate_hap_rider_kf import load_nif
from validate_horse_motion_contract import validate_clip
from validate_rider_weapon_tracks import exact, metadata
from horse_motion_sources import SOURCE

ROOT=Path(__file__).resolve().parents[1]


def main():
    work=ROOT/'build/horse-motion-implementation'
    relative=Path('meshes/characters/_male/idleanims/drivables/horse_pack')
    arms={b'Bip01 '+side+b' '+part for side in (b'L',b'R') for part in (b'UpperArm',b'Forearm',b'Hand')}
    report={}
    for path in sorted((work/'arm-staged'/relative).glob('*.kf')):
        before=load_nif(work/'full-staged'/relative/path.name);after=load_nif(path)
        old,new=before.roots[0],after.roots[0]
        assert metadata(old,before)==metadata(new,after),(path,'metadata')
        assert old.num_controlled_blocks==new.num_controlled_blocks
        changed=[]
        for previous,current in zip(old.controlled_blocks,new.controlled_blocks):
            name=current.get_node_name()
            assert previous.get_node_name()==name and previous.priority==current.priority
            if exact(previous,before)!=exact(current,after):changed.append(name)
        assert set(changed)==arms,(path,changed)
        report[path.stem]=validate_clip(path,SOURCE/relative/path.name)
        report[path.stem]['changed_tracks']=[name.decode() for name in changed]
        report[path.stem]['before_sha256']=hashlib.sha256((work/'full-staged'/relative/path.name).read_bytes()).hexdigest()
        report[path.stem]['after_sha256']=hashlib.sha256(path.read_bytes()).hexdigest()
    assert len(report)==17
    (work/'arm-contract.json').write_text(json.dumps(report,indent=2)+'\n')
    print('ARM CONTRACT PASS: 17 clips; only six arm tracks changed; native proportions retained')


if __name__=='__main__':main()
