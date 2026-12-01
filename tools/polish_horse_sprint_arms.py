"""Retain sprint hand targets while keeping the elbows clear of full extension."""
import argparse
import gzip
import hashlib
import json
from pathlib import Path
import subprocess

import numpy as np
from scipy.ndimage import gaussian_filter1d
from scipy.spatial.transform import Rotation, Slerp

from validate_hap_rider_kf import load_nif

ROOT = Path(__file__).resolve().parents[1]
REVISION = '1a0f335a'
RELATIVE = Path('meshes/characters/_male/idleanims/drivables/horse_pack/SpecialIdle_DrvHorse_Rider_Sprint.kf')
BASELINE_SHA = 'c004aee45b3ab7e5b39da42f16301128832d31c4df4d10d2a923f48cf8d2e432'
WORK = ROOT / 'build/horse-rider-polish'
RATE = 960
RESERVE = .98
SMOOTH_SECONDS = .02
ARMS = {'Bip01 '+side+' '+part for side in ('L', 'R')
        for part in ('Clavicle', 'UpperArm', 'Forearm', 'Hand')}


def baseline():
    path = WORK / 'baseline' / RELATIVE
    content = subprocess.check_output(['git', 'show', REVISION+':assets/game/horse-motion-native-candidate/'+RELATIVE.as_posix()], cwd=ROOT)
    assert hashlib.sha256(content).hexdigest() == BASELINE_SHA
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(content)
    return path


def skeleton():
    #the native fixture retains the skeleton hierarchy and uncontrolled bind transforms.
    fixture = json.loads(gzip.decompress((ROOT/'tests/fixtures/horse-stance-native.json.gz').read_bytes()))[0]
    return fixture['parents'], fixture['pose']


def sample(sequence, times):
    _, reference = skeleton()
    local = {}
    for name, pose in reference.items():
        q = pose['q']
        rotation = Rotation.from_quat([q[1], q[2], q[3], q[0]]).as_matrix()
        local[name] = (np.repeat(rotation[None], len(times), axis=0),
                       np.repeat(np.array(pose['p'])[None], len(times), axis=0))
    for block in sequence.controlled_blocks:
        name = block.get_node_name().decode()
        assert name in local, name
        interpolator = block.interpolator
        data = interpolator.data
        assert data.rotation_type == data.translations.interpolation == 1
        assert not data.scales.num_keys and interpolator.scale == 1
        rotation, position = local[name]
        keys = data.quaternion_keys
        if len(keys):
            rotation = Slerp([key.time for key in keys], Rotation.from_quat([
                [key.value.x, key.value.y, key.value.z, key.value.w] for key in keys]))(times).as_matrix()
        else:
            q = interpolator.rotation
            value = np.array([q.x, q.y, q.z, q.w])
            if np.max(np.abs(value)) < 1e20:
                rotation = np.repeat(Rotation.from_quat(value).as_matrix()[None], len(times), axis=0)
        keys = data.translations.keys
        if len(keys):
            position = np.array([np.interp(times, [key.time for key in keys],
                [getattr(key.value, axis) for key in keys]) for axis in 'xyz']).T
        else:
            value = np.array([getattr(interpolator.translation, axis) for axis in 'xyz'])
            if np.max(np.abs(value)) < 1e20:
                position = np.repeat(value[None], len(times), axis=0)
        local[name] = rotation, position
    return local


def world(local):
    parents, _ = skeleton()
    result = {}
    def visit(name):
        if name in result:
            return result[name]
        rotation, position = local[name]
        parent = parents[name]
        if parent in local:
            parent_rotation, parent_position = visit(parent)
            rotation, position = parent_rotation @ rotation, parent_position + np.einsum('nij,nj->ni', parent_rotation, position)
        result[name] = rotation, position
        return result[name]
    for name in local:
        visit(name)
    return result


def unit(values):
    lengths = np.linalg.norm(values, axis=-1, keepdims=True)
    assert np.isfinite(values).all() and np.min(lengths) > 1e-8
    return values / lengths


def aim(source, destination):
    source, destination = unit(source), unit(destination)
    return Rotation.from_quat(unit(np.column_stack((np.cross(source, destination),
        1 + np.sum(source * destination, axis=1))))).as_matrix()


def smooth_rotation(matrices, sigma):
    quaternions = Rotation.from_matrix(matrices).as_quat()
    for i in range(1, len(quaternions)):
        if quaternions[i] @ quaternions[i-1] < 0:
            quaternions[i] *= -1
    assert quaternions[0] @ quaternions[-1] > 0
    return Rotation.from_quat(gaussian_filter1d(quaternions, sigma, axis=0, mode='wrap')).as_matrix()


def fit(local, sample_rate):
    parents, _ = skeleton()
    source = world(local)
    result = dict(local)
    sigma = SMOOTH_SECONDS * sample_rate
    for side in ('L', 'R'):
        clavicle, upper, forearm, wrist = ['Bip01 '+side+' '+part for part in ('Clavicle', 'UpperArm', 'Forearm', 'Hand')]
        origin = source[clavicle][1]
        old_shoulder, elbow, hand = [source[name][1] for name in (upper, forearm, wrist)]
        shoulder_vector, hand_vector = old_shoulder-origin, hand-origin
        length, distance = [np.linalg.norm(v, axis=1) for v in (shoulder_vector, hand_vector)]
        reach = np.linalg.norm(hand-old_shoulder, axis=1)
        upper_length, fore_length = [np.linalg.norm(local[name][1], axis=1) for name in (forearm, wrist)]
        limit = (upper_length+fore_length)*RESERVE
        #a smooth minimum approaches the reach reserve without a hard-clamp corner.
        target = limit - np.logaddexp(0, (limit-reach)/.3)*.3
        theta = np.arccos(np.clip(np.sum(unit(shoulder_vector)*unit(hand_vector), axis=1), -1, 1))
        wanted = np.arccos(np.clip((distance**2+length**2-target**2)/(2*distance*length), -1, 1))
        rotation_axis = unit(np.cross(shoulder_vector, hand_vector))
        clavicle_rotation = Rotation.from_rotvec(rotation_axis*(theta-wanted)[:, None]).as_matrix() @ source[clavicle][0]
        shoulder = origin + np.einsum('nij,nj->ni', clavicle_rotation, local[upper][1])
        axis = unit(hand-shoulder)
        distance = np.linalg.norm(hand-shoulder, axis=1)[:, None]
        projection = (distance**2+upper_length[:, None]**2-fore_length[:, None]**2)/(2*distance)
        radius_squared = upper_length[:, None]**2-projection**2
        assert np.min(radius_squared) > 0
        old_axis = unit(hand-old_shoulder)
        pole = elbow-old_shoulder
        pole -= np.sum(pole*old_axis, axis=1)[:, None]*old_axis
        pole = gaussian_filter1d(unit(pole), sigma, axis=0, mode='wrap')
        pole -= np.sum(pole*axis, axis=1)[:, None]*axis
        target_elbow = shoulder+axis*projection+unit(pole)*np.sqrt(radius_squared)
        upper_rotation = smooth_rotation(source[upper][0], sigma)
        fore_rotation = smooth_rotation(source[forearm][0], sigma)
        upper_rotation = aim(np.einsum('nij,nj->ni', upper_rotation, local[forearm][1]), target_elbow-shoulder) @ upper_rotation
        fore_rotation = aim(np.einsum('nij,nj->ni', fore_rotation, local[wrist][1]), hand-target_elbow) @ fore_rotation
        result[clavicle] = np.swapaxes(source[parents[clavicle]][0], 1, 2) @ clavicle_rotation, local[clavicle][1]
        result[upper] = np.swapaxes(clavicle_rotation, 1, 2) @ upper_rotation, local[upper][1]
        result[forearm] = np.swapaxes(upper_rotation, 1, 2) @ fore_rotation, local[forearm][1]
        result[wrist] = np.swapaxes(fore_rotation, 1, 2) @ source[wrist][0], local[wrist][1]
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', type=Path, default=WORK/'candidate'/RELATIVE)
    args = parser.parse_args()
    data = load_nif(baseline())
    sequence = data.roots[0]
    assert sequence.start_time == 0
    count = round(sequence.stop_time*RATE)
    times = np.arange(count)*sequence.stop_time/count
    result = fit(sample(sequence, times), count/sequence.stop_time)
    for block in sequence.controlled_blocks:
        name = block.get_node_name().decode()
        if name not in ARMS:
            continue
        quaternions = Rotation.from_matrix(result[name][0]).as_quat()
        quaternions = np.vstack((quaternions, quaternions[0]))
        for i in range(1, len(quaternions)):
            if quaternions[i] @ quaternions[i-1] < 0:
                quaternions[i] *= -1
        track = block.interpolator.data
        track.num_rotation_keys = count+1
        track.quaternion_keys.update_size()
        for i, (key, quaternion) in enumerate(zip(track.quaternion_keys, quaternions)):
            key.time = i*sequence.stop_time/count
            key.value.x, key.value.y, key.value.z, key.value.w = quaternion
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open('wb') as stream:
        data.write(stream)
    print('SPRINT ARM CANDIDATE:', args.output)


if __name__ == '__main__':
    main()
