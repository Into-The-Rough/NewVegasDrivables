"""Export pivot fitting as rotation-only changes and prove the native KF contract."""
import hashlib
import os
import sys
import subprocess
import json
from pathlib import Path

from validate_hap_rider_kf import load_nif
from validate_rider_weapon_tracks import exact, metadata
from expand_horse_motion_imports import expand

ROOT = Path(__file__).resolve().parents[1]
LEGS = {'Bip01 '+side+' '+part for side in ('L','R') for part in ('Thigh','Calf','Foot')}


def main():
    if os.environ.get('PYTHONHASHSEED') != '0':
        os.execve(sys.executable, [sys.executable, *sys.argv], dict(os.environ, PYTHONHASHSEED='0'))
    work = ROOT/'build/horse-pivot-return'
    relative = Path('meshes/characters/_male/idleanims/drivables/horse_pack')
    inputs = [(relative/('SpecialIdle_DrvHorse_Rider_'+gait+'.kf'), gait, 1)
              for gait in ('TurnLeft', 'TurnRight')]
    if '--prepare' in sys.argv:
        paths = [path for path, _, _ in inputs] + [relative/'SpecialIdle_DrvHorse_Rider_Idle.kf']
        paths += [Path('meshes/drivables/hap_horse')/name for name in
                  ('mtidle.kf', 'actions/turn_left.kf', 'actions/turn_right.kf', 'horse_creature.nif')]
        manifest = {'commit': '03f65580', 'files': []}
        for path in paths:
            blob = subprocess.check_output(['git', 'show', '03f65580:mod/'+path.as_posix()], cwd=ROOT)
            output = work/'source'/path
            output.parent.mkdir(parents=True, exist_ok=True)
            output.write_bytes(blob)
            if path.suffix == '.kf': expand(output)
            manifest['files'].append({'path': path.as_posix(), 'sha256': hashlib.sha256(blob).hexdigest()})
        (work/'source.json').write_text(json.dumps(manifest, indent=2)+'\n')
        return
    report = {}
    for path,gait,cycles in inputs:
        rows = json.loads((work/(gait+'.json')).read_text())
        assert (work/'source'/path).read_bytes() == subprocess.check_output(['git', 'show', '03f65580:mod/'+path.as_posix()], cwd=ROOT)
        before = load_nif(work/'source'/path)
        data = load_nif(work/'source'/path)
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
            before_sha256=hashlib.sha256((work/'source'/path).read_bytes()).hexdigest(),
            after_sha256=hashlib.sha256(output.read_bytes()).hexdigest())
    path = relative/'SpecialIdle_DrvHorse_Rider_Idle.kf'
    before, data = load_nif(work/'source'/path), load_nif(work/'source'/path)
    assert (work/'source'/path).read_bytes() == subprocess.check_output(['git', 'show', '03f65580:mod/'+path.as_posix()], cwd=ROOT)
    sequence = data.roots[0]
    keys = [(key.time, key.value) for key in sequence.text_keys.text_keys]
    assert not any(value.lower().startswith(b'blendin:') for _, value in keys)
    sequence.text_keys.num_text_keys = len(keys)+1
    sequence.text_keys.text_keys.update_size()
    for key, (time, value) in zip(sequence.text_keys.text_keys, [*keys[:1], (0, b'BlendIn: 20'), *keys[1:]]):
        key.time, key.value = time, value
    output = work/'staged'/path
    with output.open('wb') as stream: data.write(stream)
    decoded = load_nif(output)
    assert all(exact(a, before) == exact(b, decoded) for a, b in
               zip(before.roots[0].controlled_blocks, decoded.roots[0].controlled_blocks))
    restored = decoded.roots[0].text_keys
    restored.num_text_keys = len(keys)
    restored.text_keys.update_size()
    for key, (time, value) in zip(restored.text_keys, keys): key.time, key.value = time, value
    assert metadata(before.roots[0], before) == metadata(decoded.roots[0], decoded)
    expand(output)
    report[path.as_posix()] = dict(changed_tracks=[], added_text_key='BlendIn: 20',
        before_sha256=hashlib.sha256((work/'source'/path).read_bytes()).hexdigest(),
        after_sha256=hashlib.sha256(output.read_bytes()).hexdigest())
    (work/'contract.json').write_text(json.dumps(report,indent=2)+'\n')
    if '--select' in sys.argv:
        contacts = json.loads((work/'readback.json').read_text())
        package = ROOT/'assets/game/horse-motion-native-candidate'
        manifest = json.loads((package/'manifest.json').read_text())
        for gait in ('TurnLeft', 'TurnRight'):
            for name in (gait, gait+'_matched_return'):
                row = contacts[name]
                assert row['maximum_tread_gap'] < 1.25 and row['minimum_ring_distance'] > -.05
                assert min(v for n, v in row['clearance_by_bone'].items() if n != 'Bip01 Pelvis') > 0
        for path, row in report.items():
            assert contacts['rider_files'][path] == row['after_sha256']
            for base in (ROOT/'mod', package):
                destination = base/path
                assert hashlib.sha256(destination.read_bytes()).hexdigest() in (row['before_sha256'], row['after_sha256'])
                destination.write_bytes((work/'staged'/path).read_bytes())
            next(entry for entry in manifest['files'] if entry['path'] == path)['sha256'] = row['after_sha256']
        for name in ('contract', 'readback', 'source'):
            blob = (json.dumps(json.loads((work/(name+'.json')).read_text()), indent=2)+'\n').encode()
            file = 'pivot-return-'+name+'.json'
            (package/'evidence'/file).write_bytes(blob)
            manifest['evidence'][file] = hashlib.sha256(blob).hexdigest()
        (package/'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n')
    print('PIVOT CONTRACT PASS: two clips change only six leg rotations; idle adds only BlendIn: 20')


if __name__ == '__main__': main()
