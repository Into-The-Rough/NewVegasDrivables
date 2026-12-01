"""Sample native KF tracks over the complete FNV skeleton, retaining uncontrolled bind transforms."""
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat
from scipy.spatial.transform import Rotation, Slerp

from finalize_cyclist_shoulders import load

root = Path(__file__).resolve().parents[1]
POSTURE = {'Seated': 20, 'Standing': 26, 'Rest': 14}
SPINE_SEGMENTS = [('Spine', 'Spine1'), ('Spine1', 'Spine2'), ('Spine2', 'Neck')]


def hierarchy(path):
    data = load(path)
    parents, pose = {}, {}

    def walk(node, parent):
        if not isinstance(node, NifFormat.NiAVObject):
            return
        name = node.name.decode()
        parents[name] = parent
        pose[name] = np.array(node.rotation.as_list()).T, np.array(node.translation.as_list())
        for child in getattr(node, 'children', []):
            if child:
                walk(child, name)

    for node in data.roots:
        walk(node, None)
    return parents, pose


parents, bind = hierarchy(root / 'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif')


def sample(path, count=121):
    sequence = load(path).roots[0]
    times = np.linspace(sequence.start_time, sequence.stop_time, count)
    local = {name: (np.repeat(rotation[None], count, axis=0), np.repeat(position[None], count, axis=0))
             for name, (rotation, position) in bind.items()}
    for block in sequence.controlled_blocks:
        name = block.get_node_name().decode()
        interpolator = block.interpolator
        data = interpolator.data
        rotation, position = local[name]
        if data and data.num_rotation_keys:
            keys = data.quaternion_keys
            rotation = Slerp([key.time for key in keys], Rotation.from_quat([
                [key.value.x, key.value.y, key.value.z, key.value.w] for key in keys]))(times).as_matrix()
        elif abs(interpolator.rotation.w) < 1e10:
            q = interpolator.rotation
            rotation = np.repeat(Rotation.from_quat([q.x, q.y, q.z, q.w]).as_matrix()[None], count, axis=0)
        if data and data.translations.num_keys:
            keys = data.translations.keys
            position = np.array([np.interp(times, [key.time for key in keys],
                                [getattr(key.value, axis) for key in keys]) for axis in 'xyz']).T
        elif max(abs(value) for value in interpolator.translation.as_list()) < 1e10:
            position = np.repeat(np.array(interpolator.translation.as_list())[None], count, axis=0)
        local[name] = rotation, position
    return local


def world(local):
    result = {}

    def visit(name):
        if name in result:
            return result[name]
        rotation, position = local[name]
        parent = parents[name]
        if parent in local:
            parent_rotation, parent_position = visit(parent)
            rotation, position = (parent_rotation @ rotation,
                                  parent_position + np.einsum('nij,nj->ni', parent_rotation, position))
        result[name] = rotation, position
        return result[name]

    for name in local:
        visit(name)
    return result


def apply_world_rotation(local, name, rotation):
    pose = world(local)
    parent = pose[parents[name]][0]
    local[name] = np.swapaxes(parent, 1, 2) @ rotation @ pose[name][0], local[name][1]


def presentation(local):
    import configparser
    config = configparser.ConfigParser(interpolation=None)
    config.read(root / 'config/NewVegasDrivables.ini')
    lean = config.getfloat('Vehicle3', 'fBicycleAnimLean') / 3
    head = config.getfloat('Vehicle3', 'fBicycleAnimHeadUp') / 2
    local = {name: (rotation.copy(), position.copy()) for name, (rotation, position) in local.items()}
    for name, angle in [('Bip01 Spine', lean), ('Bip01 Spine1', lean), ('Bip01 Spine2', lean),
                        ('Bip01 Neck', head), ('Bip01 Head', head)]:
        apply_world_rotation(local, name, Rotation.from_euler('x', angle, degrees=True).as_matrix())
    return local


def posture(local):
    pose = world(presentation(local))
    reference = world({name: (rotation[None], position[None]) for name, (rotation, position) in bind.items()})
    chest = pose['Bip01 Neck1'][1] - pose['Bip01 Spine'][1]
    gaze = pose['Bip01 Head'][0] @ reference['Bip01 Head'][0][0].T @ np.array([0, 1, 0])
    return (np.rad2deg(np.arctan2(chest[:, 1], chest[:, 2])),
            np.rad2deg(np.arctan2(gaze[:, 2], gaze[:, 1])))


def segment_angles(local):
    pose = world(presentation(local))
    result = {}
    for start, end in [*SPINE_SEGMENTS, ('Neck1', 'Head')]:
        direction = pose['Bip01 ' + end][1] - pose['Bip01 ' + start][1]
        result[start] = np.rad2deg(np.arctan2(direction[:, 1], direction[:, 2]))
    return result
