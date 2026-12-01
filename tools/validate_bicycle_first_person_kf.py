import argparse
import math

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


def vector_values(vector):
    return vector.x, vector.y, vector.z


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--skeleton", required=True)
    parser.add_argument("--kf", required=True)
    args = parser.parse_args()

    animation = load_nif(args.kf)
    failures = []
    if animation.version != 0x14020007:
        failures.append(f"unexpected KF version {animation.version:#x}")
    if len(animation.roots) != 1 or not isinstance(animation.roots[0], NifFormat.NiControllerSequence):
        failures.append("first-person KF must contain one NiControllerSequence root")
    if failures:
        raise SystemExit("\n".join(failures))

    sequence = animation.roots[0]
    if sequence.name != b"SpecialIdle_DrvBicycleHandlebars":
        failures.append(f"unexpected sequence name {sequence.name!r}")
    if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
        failures.append("first-person handlebar sequence is not looping")
    if abs(sequence.start_time) > 0.001 or not 1.9 <= sequence.stop_time <= 2.1:
        failures.append(f"unexpected sequence range {sequence.start_time:.3f}-{sequence.stop_time:.3f}")

    skeleton = load_nif(args.skeleton)
    bones = {
        block.name: block
        for block in skeleton.get_global_iterator()
        if isinstance(block, NifFormat.NiAVObject) and block.name
    }
    controlled = [link.get_node_name() for link in sequence.controlled_blocks]
    if set(controlled) != ARM_CONTROLS or len(controlled) != len(ARM_CONTROLS):
        failures.append("KF must contain exactly the six upper-arm, forearm, and hand controls")

    for link in sequence.controlled_blocks:
        name = link.get_node_name()
        if link.priority != 90:
            failures.append(f"{name.decode('ascii')} priority is {link.priority}, expected 90")
        interpolator = link.interpolator
        if not isinstance(interpolator, NifFormat.NiTransformInterpolator):
            failures.append(f"{name!r} has an unsupported interpolator")
            continue
        data = interpolator.data
        if not data or data.num_rotation_keys < 2:
            failures.append(f"{name.decode('ascii')} has no pose rotation")
        if data and (data.translations.num_keys or data.scales.num_keys):
            failures.append(f"{name.decode('ascii')} retains translation or scale keys")
        if name not in bones:
            failures.append(f"{name.decode('ascii')} is absent from the first-person skeleton")
            continue
        translation = vector_values(interpolator.translation)
        bind_translation = vector_values(bones[name].translation)
        if not all(math.isfinite(value) for value in translation):
            failures.append(f"{name.decode('ascii')} has a non-finite translation")
        elif any(abs(a - b) > 0.001 for a, b in zip(translation, bind_translation)):
            failures.append(f"{name.decode('ascii')} does not use the first-person bind translation")
        if abs(interpolator.scale - bones[name].scale) > 0.001:
            failures.append(f"{name.decode('ascii')} does not use the first-person bind scale")

    if failures:
        raise SystemExit("\n".join(failures))
    print("first-person bicycle KF valid: 6 arm controls, 2.00s loop")


if __name__ == "__main__":
    main()
