"""Export knee fitting as rotation-only changes and prove the native KF contract."""
import hashlib
import json
from pathlib import Path

from validate_hap_rider_kf import load_nif
from validate_rider_weapon_tracks import exact, metadata
from expand_horse_motion_imports import expand

ROOT = Path(__file__).resolve().parents[1]
LEGS = {'Bip01 '+side+' '+part for side in ('L','R') for part in ('Thigh','Calf','Foot')}


def main():
    work = ROOT/'build/horse-stance-inertia'
    relative = Path('meshes/characters/_male/idleanims/drivables/horse_pack')
    inputs = [(relative/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf'), gait, 1)
              for gait in json.loads((work/'stance-selection.json').read_text())]
    inputs += [(Path('meshes/drivables/hap_horse/life')/('rider_Idle_'+mode+'.kf'), 'Idle', 9)
               for mode in ('Neutral','Drive','Brake','Recovery')]
    report = {}
    for path,gait,cycles in inputs:
        rows = json.loads((work/(gait+'.json')).read_text())
        before = load_nif(work/'baseline'/path)
        data = load_nif(work/'baseline'/path)
        old,sequence = before.roots[0],data.roots[0]
        count = len(rows)-1
        for block in sequence.controlled_blocks:
            name = block.get_node_name().decode()
            if name not in LEGS: continue
            track = block.interpolator.data
            assert track is not None
            track.rotation_type = 1
            track.num_rotation_keys = count*cycles+1
            track.quaternion_keys.update_size()
            previous = None
            for index,key in enumerate(track.quaternion_keys):
                q = rows[index%count]['rider'][name]['q']
                if previous and sum(a*b for a,b in zip(previous,q)) < 0: q = [-v for v in q]
                key.time = sequence.start_time+(sequence.stop_time-sequence.start_time)*index/(count*cycles)
                key.value.w,key.value.x,key.value.y,key.value.z = q
                previous = q
        output = work/'staged'/path
        output.parent.mkdir(parents=True,exist_ok=True)
        with output.open('wb') as stream: data.write(stream)
        after = load_nif(output)
        new = after.roots[0]
        assert metadata(old,before) == metadata(new,after)
        assert old.num_controlled_blocks == new.num_controlled_blocks
        changed = []
        for a,b in zip(old.controlled_blocks,new.controlled_blocks):
            name = b.get_node_name().decode()
            assert a.get_node_name() == b.get_node_name() and a.priority == b.priority
            if name in LEGS:
                assert exact(a.interpolator.translation,before) == exact(b.interpolator.translation,after)
                assert a.interpolator.scale == b.interpolator.scale
                assert exact(a.interpolator.data.translations,before) == exact(b.interpolator.data.translations,after)
                assert exact(a.interpolator.data.scales,before) == exact(b.interpolator.data.scales,after)
            elif exact(a,before) != exact(b,after): raise AssertionError((path,name))
            if exact(a,before) != exact(b,after): changed.append(name)
        assert set(changed) == LEGS
        expand(output)
        report[path.as_posix()] = dict(changed_tracks=changed,
            before_sha256=hashlib.sha256((work/'baseline'/path).read_bytes()).hexdigest(),
            after_sha256=hashlib.sha256(output.read_bytes()).hexdigest())
    (work/'stance-contract.json').write_text(json.dumps(report,indent=2)+'\n')
    print('STANCE CONTRACT PASS:',len(report),'KFs; only six leg rotations changed')


if __name__ == '__main__': main()
