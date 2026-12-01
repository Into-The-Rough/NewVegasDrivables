import argparse
import math

from pyffi.formats.nif import NifFormat


AUTHORING_CONTROLS = {
    b"Bip01 Weapon2",
    b"Bip01 Weapon2QT",
    b"HeadCont",
    b"Neck0Cont",
    b"Neck1Cont",
    b"PelCont",
    b"PlayerHeadTracking",
    b"PlayerSpineTracking",
    b"Spn0Cont",
    b"Spn1Cont",
    b"Spn2Cont",
}
CAMERA_CONTROLS = {
    b"Camera1st",
    b"Camera3rd",
}
ROOT_CONTROLS = {
    b"Bip01",
}
NON_ACCUM = b"Bip01 NonAccum"
HAND_CONTROLS = {
    b"Bip01 L Hand",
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


def vector_values(vector):
    return vector.x, vector.y, vector.z


def set_vector(vector, values):
    vector.x, vector.y, vector.z = values


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--skeleton", required=True)
    parser.add_argument("--kf", required=True)
    args = parser.parse_args()

    animation = load_nif(args.kf)
    if len(animation.roots) != 1 or not isinstance(animation.roots[0], NifFormat.NiControllerSequence):
        raise RuntimeError("rider KF must contain one NiControllerSequence root")

    skeleton = load_nif(args.skeleton)
    bones = {
        block.name: block
        for block in skeleton.get_global_iterator()
        if isinstance(block, NifFormat.NiAVObject) and block.name
    }
    sequence = animation.roots[0]

    def should_remove(name):
        if name == b"Weapon" or name in AUTHORING_CONTROLS or name in CAMERA_CONTROLS or name in ROOT_CONTROLS:
            return True
        return name not in bones

    removed = sorted({
        link.get_node_name().decode("ascii", errors="replace")
        for link in sequence.controlled_blocks
        if should_remove(link.get_node_name())
    })
    for index in range(len(sequence.controlled_blocks) - 1, -1, -1):
        name = sequence.controlled_blocks[index].get_node_name()
        if should_remove(name):
            sequence.controlled_blocks.pop(index)
    sequence.num_controlled_blocks = len(sequence.controlled_blocks)

    for link in sequence.controlled_blocks:
        name = link.get_node_name()
        link.priority = 0 if name == NON_ACCUM else 90
        interpolator = link.interpolator
        if not isinstance(interpolator, NifFormat.NiTransformInterpolator):
            raise RuntimeError(f"unsupported interpolator for {name!r}")

        transform_data = interpolator.data
        if name == NON_ACCUM:
            translation = vector_values(interpolator.translation)
            if transform_data and transform_data.translations.num_keys:
                translation = vector_values(transform_data.translations.keys[0].value)
            if not all(math.isfinite(value) for value in translation):
                raise RuntimeError("non-finite Bip01 NonAccum translation")
            if max(abs(value) for value in translation) > 300.0:
                translation = tuple(value * 0.1 for value in translation)
            if not 20.0 <= translation[2] <= 150.0:
                raise RuntimeError(f"unexpected Bip01 NonAccum translation {translation!r}")
        else:
            translation = vector_values(bones[name].translation)

        set_vector(interpolator.translation, translation)
        interpolator.scale = bones[name].scale
        if transform_data:
            if name in HAND_CONTROLS:
                grip = interpolator.rotation
                for key in transform_data.quaternion_keys:
                    key.value.w = grip.w
                    key.value.x = grip.x
                    key.value.y = grip.y
                    key.value.z = grip.z
            clear_keys(transform_data.translations)
            clear_keys(transform_data.scales)

    with open(args.kf, "wb") as stream:
        animation.write(stream)

    print(f"kept {len(sequence.controlled_blocks)} player controls")
    if removed:
        print("removed controls: " + ", ".join(removed))


if __name__ == "__main__":
    main()
