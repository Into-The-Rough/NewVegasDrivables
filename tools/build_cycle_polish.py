"""Retarget the seated, standing and resting bicycle donor through the FNV pipeline."""
import argparse
import json
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys

import numpy as np
from scipy.ndimage import gaussian_filter1d
from scipy.spatial.transform import Rotation, Slerp

from build_cyclist_animation_pack import BLENDER, ROOT, RETARGETER, RETARGET_ROOT, SKELETON, BODY, windows_path

CLIPS = {
    'Seated': ('Bike_Anim_Character_Cycling_FRW', 29 / 30, 1.0),
    'Standing': ('Bike_Anim_Character_Cycling_FRW_Standing', 29 / 30, 1.0),
    'Rest': ('Bike_Anim_Character_Cycling_Idle', 149 / 30, 149 / 30),
}
DESTINATION = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/cyclist_pack'


def polish(path, source_duration, duration):
    from finalize_cyclist_shoulders import load
    data = load(path)
    sequence = data.roots[0]
    count = round(duration * 120)
    source_times = np.linspace(0, source_duration, count, endpoint=False)
    times = np.linspace(0, duration, count + 1)
    for block in sequence.controlled_blocks:
        interpolator = block.interpolator
        track = interpolator.data
        if not track:
            continue
        keys = list(track.quaternion_keys)
        if len(keys) > 1:
            rotations = Slerp([key.time for key in keys], Rotation.from_quat([
                [key.value.x, key.value.y, key.value.z, key.value.w] for key in keys]))(source_times)
            quaternions = rotations.as_quat()
            for index in range(1, len(quaternions)):
                if quaternions[index] @ quaternions[index - 1] < 0:
                    quaternions[index] *= -1
            if quaternions[0] @ quaternions[-1] < 0:
                raise ValueError(f'non-periodic rotation: {block.get_node_name()}')
            quaternions = Rotation.from_quat(gaussian_filter1d(
                quaternions, 1.2, axis=0, mode='wrap')).as_quat()
            track.rotation_type = 1
            track.num_rotation_keys = count + 1
            track.quaternion_keys.update_size()
            for key, time, q in zip(track.quaternion_keys, times, np.vstack((quaternions, quaternions[0]))):
                key.time = time
                key.value.x, key.value.y, key.value.z, key.value.w = q
            q = track.quaternion_keys[0].value
            interpolator.rotation.w, interpolator.rotation.x, interpolator.rotation.y, interpolator.rotation.z = q.w, q.x, q.y, q.z
        keys = list(track.translations.keys)
        if len(keys) > 1:
            positions = np.array([np.interp(source_times, [key.time for key in keys],
                [getattr(key.value, axis) for key in keys]) for axis in 'xyz']).T
            positions = gaussian_filter1d(positions, 1.2, axis=0, mode='wrap')
            track.translations.interpolation = 1
            track.translations.num_keys = count + 1
            track.translations.keys.update_size()
            for key, time, point in zip(track.translations.keys, times, np.vstack((positions, positions[0]))):
                key.time = time
                key.value.x, key.value.y, key.value.z = point
    sequence.start_time = 0
    sequence.stop_time = duration
    sequence.frequency = 1
    sequence.cycle_type = 0
    sequence.text_keys.num_text_keys = 2
    sequence.text_keys.text_keys.update_size()
    for key, time, name in zip(sequence.text_keys.text_keys, (0, duration), (b'start', b'end')):
        key.time, key.value = time, name
    with path.open('wb') as stream:
        data.write(stream)


def fit_rest(path):
    from finalize_cyclist_shoulders import load
    data = load(path)
    for block in data.roots[0].controlled_blocks:
        track = block.interpolator.data
        if not track or not track.num_rotation_keys:
            continue
        name = block.get_node_name().decode()
        if name not in ('Bip01 Neck1', 'Bip01 Head'):
            continue
        rotation = Rotation.from_quat([[key.value.x, key.value.y, key.value.z, key.value.w]
                                      for key in track.quaternion_keys])
        mean = rotation.mean()
        rotation = mean * Rotation.from_rotvec((mean.inv() * rotation).as_rotvec() * .5)
        for key, q in zip(track.quaternion_keys, rotation.as_quat()):
            key.value.x, key.value.y, key.value.z, key.value.w = q
    with path.open('wb') as stream:
        data.write(stream)


def rotate_track(path, name, degrees):
    from finalize_cyclist_shoulders import load
    from cycle_polish_geometry import parents, sample, world
    data = load(path)
    block = next(block for block in data.roots[0].controlled_blocks if block.get_node_name().decode() == name)
    keys = block.interpolator.data.quaternion_keys
    local = sample(path, len(keys))
    parent = world(local)[parents[name]][0]
    delta = Rotation.from_euler('x', degrees, degrees=True).as_matrix()
    quaternions = Rotation.from_matrix(np.swapaxes(parent, 1, 2) @ delta @ parent @ local[name][0]).as_quat()
    for index in range(1, len(quaternions)):
        if quaternions[index] @ quaternions[index - 1] < 0:
            quaternions[index] *= -1
    quaternions[-1] = quaternions[0]
    for key, q in zip(keys, quaternions):
        key.value.x, key.value.y, key.value.z, key.value.w = q
    q = quaternions[0]
    block.interpolator.rotation.x, block.interpolator.rotation.y, block.interpolator.rotation.z, block.interpolator.rotation.w = q
    with path.open('wb') as stream:
        data.write(stream)


def fit_posture(path, name):
    from cycle_polish_geometry import POSTURE, SPINE_SEGMENTS, posture, sample, segment_angles
    for (start, _), offset in zip(SPINE_SEGMENTS, (-10, -2, 6)):
        angle = segment_angles(sample(path))[start]
        rotate_track(path, 'Bip01 ' + start, float(angle.mean()) - POSTURE[name] - offset)
    chest, _ = posture(sample(path))
    rotate_track(path, 'Bip01 Spine', float(chest.mean()) - POSTURE[name])
    neck = segment_angles(sample(path))['Neck1']
    rotate_track(path, 'Bip01 Neck1', float(neck.mean()) - (POSTURE[name] * .5 + 5))
    _, gaze = posture(sample(path))
    rotate_track(path, 'Bip01 Head', -2 - float(gaze.mean()))


def lower_body(path):
    from finalize_cyclist_shoulders import load
    data = load(path)
    for block in data.roots[0].controlled_blocks:
        if block.get_node_name() in (b'Bip01 Pelvis', b'Bip01 Spine'):
            for key in block.interpolator.data.translations.keys:
                key.value.z -= 1
    with path.open('wb') as stream:
        data.write(stream)


def main():
    if os.environ.get('PYTHONHASHSEED') != '0':
        subprocess.run([sys.executable, *sys.argv], env={**os.environ, 'PYTHONHASHSEED': '0'}, check=True)
        return
    parser = argparse.ArgumentParser()
    parser.add_argument('--source-dir', type=Path, default=ROOT / 'assets/work/cyclist-animation-pack/polish/source')
    parser.add_argument('--work-dir', type=Path, default=ROOT / 'assets/work/cyclist-animation-pack/polish')
    parser.add_argument('--force', action='store_true')
    args = parser.parse_args()
    sys.path.insert(0, str(RETARGET_ROOT / 'tools'))
    from finalize_fnv_kf import finalize
    from validate_fnv_kf_pack import validate
    dependencies = [SKELETON, BODY, *sorted((RETARGET_ROOT / 'tools').rglob('*.py'))]
    shared = {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in dependencies}
    reports, outputs = [], []
    for name, (source, source_duration, duration) in CLIPS.items():
        work = args.work_dir / name.lower()
        work.mkdir(parents=True, exist_ok=True)
        sequence = 'SpecialIdle_DrvCy_' + name
        raw = work / 'raw.kf'
        source_path = args.source_dir / (source + '.fbx')
        command = [str(BLENDER), '-b', '--python', windows_path(RETARGETER), '--',
            '--source-animation', windows_path(source_path),
            '--fnv-skeleton', windows_path(SKELETON), '--fnv-body', windows_path(BODY),
            '--blend', windows_path(work / 'retarget.blend'), '--raw-kf', windows_path(raw),
            '--preview', windows_path(work / 'preview.png'), '--report', windows_path(work / 'report.json'),
            '--sequence', sequence, '--cycle-type', 'CYCLE_LOOP', '--ground-mode', 'none',
            '--arm-source-ik', '--leg-source-ik', '--recentre-mode', 'pelvis',
            '--pin-root-horizontal', '--body-yaw', '0']
        inputs = json.dumps({'command': command, 'shared': shared,
                             'source_sha256': hashlib.sha256(source_path.read_bytes()).hexdigest()}, indent=2)
        cached = work / 'raw-inputs.json'
        if args.force or not raw.exists() or not cached.exists() or cached.read_text() != inputs:
            with (work / 'build.log').open('w') as log:
                subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
            cached.write_text(inputs)
        output = work / (sequence + '.kf')
        finalize(SKELETON, raw, output, visual_root_to_body=True)
        polish(output, source_duration, duration)
        if name == 'Rest':
            fit_rest(output)
        if name in ('Rest', 'Standing'):
            lower_body(output)
        fit_posture(output, name)
        report = validate(output, 53)
        if report['errors']:
            raise ValueError(report)
        reports.append(report)
        outputs.append(output)
        print(name, 'validated', flush=True)
    (args.work_dir / 'validation.json').write_text(json.dumps(reports, indent=2))
    from validate_cycle_polish import measure
    contacts = [measure(path) for path in outputs]
    (args.work_dir / 'contacts.json').write_text(json.dumps(contacts, indent=2))
    if any(check['errors'] for check in contacts):
        raise ValueError('contact validation failed')
    DESTINATION.mkdir(parents=True, exist_ok=True)
    for output in outputs:
        shutil.copyfile(output, DESTINATION / output.name)
    manifest = [{'source': source + '.fbx',
                 'source_sha256': hashlib.sha256((args.source_dir / (source + '.fbx')).read_bytes()).hexdigest(),
                 'output': output.name, 'output_sha256': hashlib.sha256(output.read_bytes()).hexdigest()}
                for (_, (source, _, _)), output in zip(CLIPS.items(), outputs)]
    (args.work_dir / 'manifest.json').write_text(json.dumps(manifest, indent=2))


if __name__ == '__main__':
    main()
