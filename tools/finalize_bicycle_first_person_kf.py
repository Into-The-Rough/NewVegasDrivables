import argparse

from pyffi.formats.nif import NifFormat


ARM_CONTROLS = {
    b"Bip01 L UpperArm",
    b"Bip01 L Forearm",
    b"Bip01 L Hand",
    b"Bip01 R UpperArm",
    b"Bip01 R Forearm",
    b"Bip01 R Hand",
}


def load_nif(path):
    data = NifFormat.Data()
    with open(path, "rb") as stream:
        data.inspect(stream)
        stream.seek(0)
        data.read(stream)
    return data


def clear_keys(group):
    group.num_keys = 0
    group.keys.update_size()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--skeleton", required=True)
    parser.add_argument("--kf", required=True)
    args = parser.parse_args()

    animation = load_nif(args.kf)
    if len(animation.roots) != 1 or not isinstance(animation.roots[0], NifFormat.NiControllerSequence):
        raise RuntimeError("first-person KF must contain one NiControllerSequence root")

    skeleton = load_nif(args.skeleton)
    bones = {
        block.name: block
        for block in skeleton.get_global_iterator()
        if isinstance(block, NifFormat.NiAVObject) and block.name
    }
    sequence = animation.roots[0]
    for index in range(len(sequence.controlled_blocks) - 1, -1, -1):
        if sequence.controlled_blocks[index].get_node_name() not in ARM_CONTROLS:
            sequence.controlled_blocks.pop(index)
    sequence.num_controlled_blocks = len(sequence.controlled_blocks)

    for link in sequence.controlled_blocks:
        name = link.get_node_name()
        link.priority = 90
        interpolator = link.interpolator
        if not isinstance(interpolator, NifFormat.NiTransformInterpolator):
            raise RuntimeError(f"unsupported interpolator for {name!r}")
        bone = bones[name]
        interpolator.translation.x = bone.translation.x
        interpolator.translation.y = bone.translation.y
        interpolator.translation.z = bone.translation.z
        interpolator.scale = bone.scale
        if interpolator.data:
            clear_keys(interpolator.data.translations)
            clear_keys(interpolator.data.scales)

    with open(args.kf, "wb") as stream:
        animation.write(stream)
    print(f"kept {len(sequence.controlled_blocks)} first-person arm controls")


if __name__ == "__main__":
    main()
