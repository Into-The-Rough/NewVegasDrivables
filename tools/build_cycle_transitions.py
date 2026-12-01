"""Fit the bicycle leg-over clips to the accepted rider and native skeleton."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

import numpy as np
from scipy.spatial.transform import Rotation, Slerp

from build_cyclist_animation_pack import BLENDER, BODY, RETARGETER, RETARGET_ROOT, ROOT, SKELETON, windows_path
from cycle_polish_geometry import bind, parents, sample, world
from finalize_cyclist_shoulders import load

WORK = ROOT / 'assets/work/cyclist-animation-pack/transitions'
PACK = ROOT / 'mod/meshes/characters/_male/idleanims/drivables/cyclist_pack'
CLIPS = {'Mount': 'Idle_To_Cycling_Idle', 'Dismount': 'Cycling_Idle_To_Idle'}
DONOR_SECONDS = 1.3
HANDOFF_SECONDS = .4
SECONDS = DONOR_SECONDS + HANDOFF_SECONDS


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def smooth(value):
    value = np.clip(value, 0, 1)
    return value * value * value * (10 + value * (-15 + value * 6))


def resample(path, times):
    sequence = load(path).roots[0]
    sampled = sample(path, round(sequence.stop_time * 120) + 1)
    source_times = np.linspace(sequence.start_time, sequence.stop_time, len(next(iter(sampled.values()))[0]))
    return {name: (Slerp(source_times, Rotation.from_matrix(rotation))(times).as_matrix(),
                   np.array([np.interp(times, source_times, position[:, axis]) for axis in range(3)]).T)
            for name, (rotation, position) in sampled.items()}


def blend_pose(local, target, weight):
    for name, (rotation, position) in local.items():
        target_rotation, target_position = target[name]
        a = Rotation.from_matrix(rotation)
        delta = a.inv() * Rotation.from_matrix(target_rotation)
        local[name] = ((a * Rotation.from_rotvec(delta.as_rotvec() * weight[:, None])).as_matrix(),
                       position + (target_position - position) * weight[:, None])


def write_pose(data, local, times, output):
    sequence = data.roots[0]
    for block in sequence.controlled_blocks:
        name = block.get_node_name().decode()
        interpolator = block.interpolator
        track = interpolator.data
        if not track:
            continue
        rotation, position = local[name]
        quaternions = Rotation.from_matrix(rotation).as_quat()
        for index in range(1, len(quaternions)):
            if quaternions[index] @ quaternions[index - 1] < 0:
                quaternions[index] *= -1
        track.rotation_type = 1
        track.num_rotation_keys = len(times)
        track.quaternion_keys.update_size()
        for key, time, q in zip(track.quaternion_keys, times, quaternions):
            key.time = time
            key.value.x, key.value.y, key.value.z, key.value.w = q
        q = quaternions[0]
        interpolator.rotation.x, interpolator.rotation.y, interpolator.rotation.z, interpolator.rotation.w = q
        if name in ('Bip01 Pelvis', 'Bip01 Spine'):
            track.translations.interpolation = 1
            track.translations.num_keys = len(times)
            track.translations.keys.update_size()
            for key, time, point in zip(track.translations.keys, times, position):
                key.time = time
                key.value.x, key.value.y, key.value.z = point
            interpolator.translation.x, interpolator.translation.y, interpolator.translation.z = position[0]
    sequence.start_time, sequence.stop_time = 0, float(times[-1])
    sequence.frequency, sequence.cycle_type = 1, 2
    sequence.text_keys.num_text_keys = 2
    sequence.text_keys.text_keys.update_size()
    for key, time, label in zip(sequence.text_keys.text_keys, (0, times[-1]), (b'start', b'end')):
        key.time, key.value = time, label
    with output.open('wb') as stream:
        data.write(stream)


def fit(path, name, output):
    times = np.linspace(0, SECONDS, round(SECONDS * 120) + 1)
    source_times = np.clip(times if name == 'Mount' else times - HANDOFF_SECONDS, 0, DONOR_SECONDS)
    local = resample(path, source_times)
    endpoint = resample(path, np.array([DONOR_SECONDS if name == 'Mount' else 0]))
    seated = sample(PACK / 'SpecialIdle_DrvCy_Rest.kf', len(times))
    seated = {bone: (np.repeat(r[:1], len(times), axis=0), np.repeat(p[:1], len(times), axis=0))
              for bone, (r, p) in seated.items()}
    anchor = world(endpoint)['Bip01 Pelvis'][1][0].copy()
    anchor[2] = 0
    for bone in ('Bip01 Pelvis', 'Bip01 Spine'):
        parent_rotation = world(local)[parents[bone]][0]
        offset = np.repeat((anchor + np.array([0, 0, 6]))[None], len(times), axis=0)
        rotation, position = local[bone]
        local[bone] = rotation, position - np.einsum('nij,nj->ni', np.swapaxes(parent_rotation, 1, 2), offset)
    weight = smooth((times - DONOR_SECONDS) / HANDOFF_SECONDS if name == 'Mount'
                    else 1 - times / HANDOFF_SECONDS)
    blend_pose(local, seated, weight)
    write_pose(load(path), local, times, output)
    return local, times


def mirror_mount(source, output):
    times = np.linspace(0, SECONDS, round(SECONDS * 120) + 1)
    local = sample(source, len(times))
    pose = world(local)
    reference = world({name: (r[None], p[None]) for name, (r, p) in bind.items()})
    reflect = np.diag([-1., 1., 1.])
    mirrored = {}
    for name in local:
        other = name.replace(' L ', ' R ') if ' L ' in name else name.replace(' R ', ' L ')
        if other not in pose:
            other = name
        rotation, position = pose[other]
        mirrored[name] = (reflect @ rotation @ reference[other][0][0].T @ reflect @ reference[name][0][0],
                          position @ reflect)
    for name, (rotation, position) in mirrored.items():
        parent = parents[name]
        if parent in mirrored:
            parent_rotation, parent_position = mirrored[parent]
            inverse = np.swapaxes(parent_rotation, 1, 2)
            rotation, position = inverse @ rotation, np.einsum('nij,nj->ni', inverse, position - parent_position)
        local[name] = rotation, position
    seated = sample(PACK / 'SpecialIdle_DrvCy_Rest.kf', len(times))
    seated = {name: (np.repeat(r[:1], len(times), axis=0), np.repeat(p[:1], len(times), axis=0))
              for name, (r, p) in seated.items()}
    blend_pose(local, seated, smooth((times - DONOR_SECONDS) / HANDOFF_SECONDS))
    data = load(source)
    data.roots[0].name = b'SpecialIdle_DrvCy_MountRight'
    write_pose(data, local, times, output)


def main():
    if os.environ.get('PYTHONHASHSEED') != '0':
        subprocess.run([sys.executable, *sys.argv], env={**os.environ, 'PYTHONHASHSEED': '0'}, check=True)
        return
    parser = argparse.ArgumentParser()
    parser.add_argument('--retarget', action='store_true')
    parser.add_argument('--install', action='store_true')
    parser.add_argument('--mirror-only', action='store_true')
    args = parser.parse_args()
    sys.path.insert(0, str(RETARGET_ROOT / 'tools'))
    from finalize_fnv_kf import finalize
    from validate_fnv_kf_pack import validate
    reports = []
    standing = []
    for name, stem in ([] if args.mirror_only else CLIPS.items()):
        work = WORK / name.lower()
        work.mkdir(parents=True, exist_ok=True)
        source = WORK / 'source' / ('Bike_Anim_Character_' + stem + '.fbx')
        raw = work / 'raw.kf'
        sequence = 'SpecialIdle_DrvCy_' + name
        command = [str(BLENDER), '-b', '--python', windows_path(RETARGETER), '--',
                   '--source-animation', windows_path(source), '--fnv-skeleton', windows_path(SKELETON),
                   '--fnv-body', windows_path(BODY), '--blend', windows_path(work / 'retarget.blend'),
                   '--raw-kf', windows_path(raw), '--preview', windows_path(work / 'preview.png'),
                   '--report', windows_path(work / 'retarget-report.json'), '--sequence', sequence,
                   '--cycle-type', 'CYCLE_CLAMP', '--ground-mode', 'none', '--arm-source-ik',
                   '--leg-source-ik', '--recentre-mode', 'none', '--body-yaw', '0']
        inputs = {str(path): digest(path) for path in (source, SKELETON, BODY, *sorted(RETARGETER.parent.glob('*.py')))}
        cache = work / 'cache.json'
        expected = {'inputs': inputs, 'command': command}
        cached = json.loads(cache.read_text()) if cache.exists() else {}
        if args.retarget or not raw.exists() or cached.get('inputs') != inputs or cached.get('command') != command or cached.get('raw_sha256') != digest(raw):
            with (work / 'build.log').open('w') as log:
                subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, check=True)
            cache.write_text(json.dumps({**expected, 'raw_sha256': digest(raw)}, indent=2))
        (work / 'command.json').write_text(json.dumps(command, indent=2))
        native = work / 'native.kf'
        finalize(SKELETON, raw, native, visual_root_to_body=True)
        output = work / (sequence + '.kf')
        local, times = fit(native, name, output)
        pose = world(local)['Bip01 Pelvis'][1]
        neutral = world({bone: (r[None], p[None]) for bone, (r, p) in bind.items()})['Bip01 Pelvis'][1][0]
        standing.append(pose[0 if name == 'Mount' else -1] - neutral)
        report = validate(output, 53)
        if report['errors']:
            raise ValueError(report)
        report.update(file=output.name, source=source.name, source_sha256=digest(source),
                      raw_sha256=digest(raw), output_sha256=digest(output),
                      seated_sha256=digest(PACK / 'SpecialIdle_DrvCy_Rest.kf'))
        reports.append(report)
        print(name, 'native format validated', output, flush=True)
    if standing:
        if np.linalg.norm(standing[0] - standing[1]) > .05:
            raise ValueError('mount and dismount standing points differ')
        point = np.mean(standing, axis=0)
        (ROOT / 'dynamics/CycleTransitionFit.h').write_text(
            '#pragma once\n\nnamespace CycleTransition {\n'
            + ''.join(f'\tconstexpr float kStanding{name} = {value:.8f}f;\n'
                      for name, value in zip(('Side', 'Forward', 'Height'), point)) + '}\n')
    source = (PACK if args.mirror_only else WORK / 'mount') / 'SpecialIdle_DrvCy_Mount.kf'
    right = WORK / 'mount_right' / 'SpecialIdle_DrvCy_MountRight.kf'
    right.parent.mkdir(parents=True, exist_ok=True)
    mirror_mount(source, right)
    report = validate(right, 53)
    if report['errors']:
        raise ValueError(report)
    report.update(file=right.name, source_sha256=digest(source), output_sha256=digest(right))
    reports.append(report)
    (WORK / 'validation.json').write_text(json.dumps(reports, indent=2) + '\n')
    if args.install:
        for name in ([] if args.mirror_only else CLIPS):
            filename = 'SpecialIdle_DrvCy_' + name + '.kf'
            shutil.copy2(WORK / name.lower() / filename, PACK / filename)
        shutil.copy2(right, PACK / right.name)


if __name__ == '__main__':
    main()
