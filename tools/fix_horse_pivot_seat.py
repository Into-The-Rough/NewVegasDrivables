"""Match native pivot seat height to the fitted idle, retaining both body branches."""
import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import statistics
import subprocess
import sys

from pyffi.formats.nif import NifFormat
from validate_hap_rider_kf import animation_pose, load_nif
from validate_rider_weapon_tracks import exact, metadata

ROOT = Path(__file__).resolve().parents[1]
SOURCE = 'd32924aa'
PACKAGE = ROOT / 'assets/game/horse-motion-native-candidate'
RELATIVE = Path('meshes/characters/_male/idleanims/drivables/horse_pack')
BRANCHES = {b'Bip01 Pelvis', b'Bip01 Spine'}


def digest(blob):
    return hashlib.sha256(blob).hexdigest()


def frozen(name):
    path = RELATIVE / f'SpecialIdle_DrvHorse_Rider_{name}.kf'
    blob = subprocess.check_output(['git', 'show', f'{SOURCE}:mod/{path.as_posix()}'], cwd=ROOT)
    data = NifFormat.Data()
    data.read(io.BytesIO(blob))
    return path, blob, data


def tracks(data):
    return {b.get_node_name(): b for b in data.roots[0].controlled_blocks}


def height(data):
    return statistics.mean(k.value.z for k in tracks(data)[b'Bip01 Pelvis'].interpolator.data.translations.keys)


def validate(before, after, skeleton, delta, target):
    old, new = before.roots[0], after.roots[0]
    assert metadata(old, before) == metadata(new, after)
    a, b = tracks(before), tracks(after)
    assert list(a) == list(b)
    assert abs(height(after) - target) < 0.00001
    times = set()
    for name in a:
        previous, current = a[name], b[name]
        if name not in BRANCHES:
            assert exact(previous, before) == exact(current, after), name
            continue
        previous_keys = previous.interpolator.data.translations.keys
        current_keys = current.interpolator.data.translations.keys
        assert len(previous_keys) == len(current_keys)
        for left, right in zip(previous_keys, current_keys):
            assert abs(right.value.z - left.value.z - delta) < 0.00001
            assert (left.time, left.value.x, left.value.y) == (right.time, right.value.x, right.value.y)
            times.add(left.time)
        #compare all other fields, including rotations, tangents, priorities and static fallback.
        saved = [key.value.z for key in current_keys]
        for left, right in zip(previous_keys, current_keys):
            right.value.z = left.value.z
        assert exact(previous, before) == exact(current, after), name
        for key, z in zip(current_keys, saved):
            key.value.z = z
    maximum_error = 0
    for time in sorted(times):
        old_pose, new_pose = animation_pose(skeleton, old, time), animation_pose(skeleton, new, time)
        for name in a:
            if name == b'Bip01 NonAccum':
                continue
            old_rotation, old_position = old_pose(name)
            new_rotation, new_position = new_pose(name)
            assert old_rotation == new_rotation, name
            error = max(abs(new_position[i] - old_position[i] - (delta if i == 2 else 0)) for i in range(3))
            maximum_error = max(maximum_error, error)
    assert maximum_error < 0.00001
    return {'keyframes_checked': len(times), 'maximum_whole_body_shift_error': maximum_error,
            'before_seat_z': height(before), 'after_seat_z': height(after),
            'lift': delta, 'metadata_rotations_and_other_tracks_unchanged': True}


def main():
    if os.environ.get('PYTHONHASHSEED') != '0':
        os.execve(sys.executable, [sys.executable, *sys.argv], dict(os.environ, PYTHONHASHSEED='0'))
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    idle_path, idle_blob, idle = frozen('Idle')
    assert (ROOT / 'mod' / idle_path).read_bytes() == idle_blob, 'idle baseline changed; reassess the fit'
    target = height(idle)
    skeleton_path = ROOT / 'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif'
    skeleton = load_nif(skeleton_path)
    parent = next(n for n in skeleton.get_global_iterator() if getattr(n, 'name', None) == b'Bip01 NonAccum')
    assert {child.name for child in parent.children if child} == BRANCHES
    manifest = json.loads((PACKAGE / 'manifest.json').read_text())
    report = {'source_commit': SOURCE, 'idle_sha256': digest(idle_blob),
              'skeleton_sha256': digest(skeleton_path.read_bytes()), 'target_seat_z': target, 'clips': {}}
    for name in ('TurnLeft', 'TurnRight'):
        relative, source_blob, before = frozen(name)
        _, _, candidate = frozen(name)
        delta = target - height(before)
        for bone in BRANCHES:
            track = tracks(candidate)[bone].interpolator.data.translations
            assert track.interpolation == 1
            for key in track.keys:
                key.value.z += delta
        stream = io.BytesIO()
        candidate.write(stream)
        blob = stream.getvalue()
        decoded = NifFormat.Data()
        decoded.read(io.BytesIO(blob))
        result = validate(before, decoded, skeleton, delta, target)
        result.update(source_sha256=digest(source_blob), sha256=digest(blob))
        report['clips'][name] = result
        for destination in (PACKAGE / relative, ROOT / 'mod' / relative):
            if args.check:
                assert destination.read_bytes() == blob, destination
            else:
                if destination.read_bytes() not in (source_blob, blob):
                    validate(before, load_nif(destination), skeleton, delta, target)
                destination.write_bytes(blob)
        entry = next(row for row in manifest['files'] if row['path'] == relative.as_posix())
        if args.check:
            assert entry['sha256'] == digest(blob)
        else:
            entry['sha256'] = digest(blob)
    report_blob = (json.dumps(report, indent=2) + '\n').encode()
    evidence = PACKAGE / 'evidence/pivot-seat.json'
    if args.check:
        assert evidence.read_bytes() == report_blob
        assert manifest['evidence'][evidence.name] == digest(report_blob)
    else:
        evidence.write_bytes(report_blob)
        manifest['evidence'][evidence.name] = digest(report_blob)
        (PACKAGE / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
