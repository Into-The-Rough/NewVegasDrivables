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
EXPECTED_CONTROL_COUNT = 63
PEDAL_CONTROLS = {
    b"Bip01 L Thigh",
    b"Bip01 L Calf",
    b"Bip01 R Thigh",
    b"Bip01 R Calf",
}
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


def vector_values(vector):
    return vector.x, vector.y, vector.z


def vectors_close(left, right, tolerance=0.001):
    return all(abs(a - b) <= tolerance for a, b in zip(left, right))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--skeleton")
    parser.add_argument("--kf", required=True)
    args = parser.parse_args()

    animation = load_nif(args.kf)
    failures = []
    if animation.version != 0x14020007:
        failures.append(f"unexpected KF version {animation.version:#x}")
    if len(animation.roots) != 1 or not isinstance(animation.roots[0], NifFormat.NiControllerSequence):
        failures.append("KF must contain one NiControllerSequence root")
    if failures:
        raise SystemExit("\n".join(failures))

    sequence = animation.roots[0]
    if sequence.name != b"SpecialIdle_DrvBicycleRider":
        failures.append(f"unexpected sequence name {sequence.name!r}")
    if sequence.cycle_type != NifFormat.CycleType.CYCLELOOP:
        failures.append(f"rider sequence is not looping: {sequence.cycle_type}")
    if sequence.start_time != 0 or sequence.stop_time < 5.0:
        failures.append(f"unexpected sequence range {sequence.start_time:.3f}-{sequence.stop_time:.3f}")

    controlled = [link.get_node_name() for link in sequence.controlled_blocks]
    bones = None
    if args.skeleton:
        skeleton = load_nif(args.skeleton)
        bones = {
            block.name: block
            for block in skeleton.get_global_iterator()
            if isinstance(block, NifFormat.NiAVObject) and block.name
        }
        missing = sorted({name for name in controlled if name not in bones})
        if missing:
            failures.append("controls missing from vanilla skeleton: " + ", ".join(name.decode("ascii", errors="replace") for name in missing))
    if len(controlled) != EXPECTED_CONTROL_COUNT:
        failures.append(f"rider sequence has {len(controlled)} controls, expected {EXPECTED_CONTROL_COUNT}")
    excluded = sorted(set(controlled) & (AUTHORING_CONTROLS | CAMERA_CONTROLS | ROOT_CONTROLS))
    if excluded:
        failures.append("excluded controls remain: " + ", ".join(name.decode("ascii") for name in excluded))
    required = {
        b"Bip01 Pelvis",
        b"Bip01 L Thigh",
        b"Bip01 L Calf",
        b"Bip01 R Thigh",
        b"Bip01 R Calf",
        b"Bip01 L UpperArm",
        b"Bip01 L Forearm",
        b"Bip01 R UpperArm",
        b"Bip01 R Forearm",
    }
    absent = sorted(required - set(controlled))
    if absent:
        failures.append("required rider controls absent: " + ", ".join(name.decode("ascii") for name in absent))
    if len(controlled) != len(set(controlled)):
        failures.append("duplicate controlled bones")

    for link in sequence.controlled_blocks:
        name = link.get_node_name()
        expected_priority = 0 if name == NON_ACCUM else 90
        if link.priority != expected_priority:
            failures.append(
                f"{name.decode('ascii', errors='replace')} priority is {link.priority}, expected {expected_priority}"
            )
        interpolator = link.interpolator
        if not isinstance(interpolator, NifFormat.NiTransformInterpolator):
            failures.append(f"{name.decode('ascii', errors='replace')} has an unsupported interpolator")
            continue
        data = interpolator.data
        if data and data.translations.num_keys:
            failures.append(f"{name.decode('ascii', errors='replace')} retains animated translation keys")
        if data and data.scales.num_keys:
            failures.append(f"{name.decode('ascii', errors='replace')} retains animated scale keys")
        if name in HAND_CONTROLS and data:
            grip = interpolator.rotation
            for key in data.quaternion_keys:
                dot = abs(
                    grip.w * key.value.w
                    + grip.x * key.value.x
                    + grip.y * key.value.y
                    + grip.z * key.value.z
                )
                if dot < 0.99999:
                    failures.append(f"{name.decode('ascii')} does not retain the fixed handlebar grip rotation")
                    break

        translation = vector_values(interpolator.translation)
        if not all(math.isfinite(value) for value in translation):
            failures.append(f"{name.decode('ascii', errors='replace')} has a non-finite translation")
        elif name == NON_ACCUM:
            if abs(translation[0]) > 1.0 or abs(translation[1]) > 1.0 or not 20.0 <= translation[2] <= 150.0:
                failures.append(f"Bip01 NonAccum has an implausible seated translation {translation!r}")
            if bones and name in bones and abs(interpolator.scale - bones[name].scale) > 0.001:
                failures.append("Bip01 NonAccum scale does not match vanilla bind")
        elif bones and name in bones:
            bind_translation = vector_values(bones[name].translation)
            if not vectors_close(translation, bind_translation):
                failures.append(
                    f"{name.decode('ascii', errors='replace')} translation {translation!r} "
                    f"does not match vanilla bind {bind_translation!r}"
                )
            if abs(interpolator.scale - bones[name].scale) > 0.001:
                failures.append(f"{name.decode('ascii', errors='replace')} scale does not match vanilla bind")

        if link.get_node_name() not in required:
            continue
        if not data or data.num_rotation_keys < 2:
            failures.append(f"{link.get_node_name().decode('ascii')} has no animated rotation")
        elif link.get_node_name() in PEDAL_CONTROLS and data.num_rotation_keys < 30:
            failures.append(f"{link.get_node_name().decode('ascii')} has no pedal cycle")

    if failures:
        raise SystemExit("\n".join(failures))
    print(
        f"rider KF valid: {len(controlled)} vanilla controls, "
        f"{sequence.stop_time - sequence.start_time:.2f}s loop"
    )


if __name__ == "__main__":
    main()
