from pathlib import Path

from pyffi.formats.nif import NifFormat

from finalize_pogo_rider_kf import load_nif


NECK = b"Bip01 Neck"


def complete_neck(path, skeleton_path):
    animation = load_nif(str(path))
    sequence = animation.roots[0]
    if any(link.get_node_name() == NECK for link in sequence.controlled_blocks):
        return False
    skeleton = load_nif(str(skeleton_path))
    neck = next(node for node in skeleton.get_global_iterator()
        if isinstance(node, NifFormat.NiNode) and node.name == NECK)
    #both clavicles descend from this unretargeted bone, so the clip must own its fitted rest pose
    sequence.num_controlled_blocks += 1
    sequence.controlled_blocks.update_size()
    link = sequence.controlled_blocks[-1]
    link.set_node_name(NECK)
    link.set_controller_type(b"NiTransformController")
    link.priority = 90
    link.interpolator = NifFormat.NiTransformInterpolator()
    interpolator = link.interpolator
    interpolator.translation.x, interpolator.translation.y, interpolator.translation.z = neck.translation.as_list()
    _, rotation = neck.rotation.get_scale_quat()
    interpolator.rotation.w, interpolator.rotation.x, interpolator.rotation.y, interpolator.rotation.z = (
        rotation.w, rotation.x, rotation.y, rotation.z)
    interpolator.scale = neck.scale
    with Path(path).open("wb") as stream:
        animation.write(stream)
    return True
