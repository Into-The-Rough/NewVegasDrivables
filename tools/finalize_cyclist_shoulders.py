import math
from pathlib import Path

from pyffi.formats.nif import NifFormat


SHOULDERS = (b"Bip01 L Clavicle", b"Bip01 R Clavicle")


def load(path):
    data = NifFormat.Data()
    with Path(path).open("rb") as stream:
        data.read(stream)
    return data


def values(q):
    return q.w, q.x, q.y, q.z


def normalized(q):
    length = math.sqrt(sum(v * v for v in q))
    if not math.isfinite(length) or length < 1e-8:
        raise ValueError("invalid shoulder quaternion")
    return tuple(v / length for v in q)


def multiply(a, b):
    w, x, y, z = a
    v, i, j, k = b
    return normalized((w*v-x*i-y*j-z*k, w*i+x*v+y*k-z*j,
                       w*j-x*k+y*v+z*i, w*k+x*j-y*i+z*v))


def shoulder_corrections(skeleton_path, reference_path):
    skeleton = load(skeleton_path)
    bones = {node.name: node for node in skeleton.get_global_iterator()
             if isinstance(node, NifFormat.NiNode)}
    reference = load(reference_path).roots[0]
    tracks = {block.get_node_name(): block.interpolator for block in reference.controlled_blocks}
    corrections = {}
    for name in SHOULDERS:
        track = tracks[name]
        if not track.data or track.data.rotation_type != 2 or not track.data.num_rotation_keys:
            raise ValueError(f"missing idle shoulder reference: {name!r}")
        neutral = normalized(values(track.data.quaternion_keys[0].value))
        for key in track.data.quaternion_keys:
            q = normalized(values(key.value))
            if abs(sum(a*b for a, b in zip(neutral, q))) < 1 - 1e-6:
                raise ValueError(f"idle shoulder reference is not stationary: {name!r}")
        _, bind = bones[name].rotation.get_scale_quat()
        corrections[name] = multiply(values(bind), (neutral[0], -neutral[1], -neutral[2], -neutral[3]))
    return corrections


def rebase_shoulders(path, corrections):
    animation = load(path)
    sequence = animation.roots[0]
    tracks = {block.get_node_name(): block.interpolator for block in sequence.controlled_blocks}
    for name, correction in corrections.items():
        track = tracks[name]
        data = track.data
        if not data or data.rotation_type != 2 or not data.num_rotation_keys:
            raise ValueError(f"missing shoulder rotation keys: {name!r}")
        #remove the donor's fixed braced pose, retaining motion around that reference
        for key in data.quaternion_keys:
            key.value.w, key.value.x, key.value.y, key.value.z = multiply(correction, values(key.value))
        track.rotation.w, track.rotation.x, track.rotation.y, track.rotation.z = values(data.quaternion_keys[0].value)
    with Path(path).open("wb") as stream:
        animation.write(stream)
