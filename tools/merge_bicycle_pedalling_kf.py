import argparse
import math

from pyffi.formats.nif import NifFormat


PEDAL_CONTROLS = {
    b"Bip01 L Thigh",
    b"Bip01 L Calf",
    b"Bip01 L Foot",
    b"Bip01 R Thigh",
    b"Bip01 R Calf",
    b"Bip01 R Foot",
}


def load_nif(path):
    data = NifFormat.Data()
    with open(path, "rb") as stream:
        data.inspect(stream)
        stream.seek(0)
        data.read(stream)
    return data


def controlled_blocks(sequence):
    return {link.get_node_name(): link for link in sequence.controlled_blocks}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--base", required=True)
    parser.add_argument("--donor", required=True)
    parser.add_argument("--output", required=True)
    args = parser.parse_args()

    base = load_nif(args.base)
    donor = load_nif(args.donor)
    if len(base.roots) != 1 or len(donor.roots) != 1:
        raise RuntimeError("both KFs must contain one root")

    base_sequence = base.roots[0]
    donor_sequence = donor.roots[0]
    if not isinstance(base_sequence, NifFormat.NiControllerSequence):
        raise RuntimeError("base KF root is not a controller sequence")
    if not isinstance(donor_sequence, NifFormat.NiControllerSequence):
        raise RuntimeError("donor KF root is not a controller sequence")
    if not math.isclose(base_sequence.start_time, donor_sequence.start_time, abs_tol=0.0001):
        raise RuntimeError("sequence start times differ")
    if not math.isclose(base_sequence.stop_time, donor_sequence.stop_time, abs_tol=0.0001):
        raise RuntimeError("sequence stop times differ")

    base_links = controlled_blocks(base_sequence)
    donor_links = controlled_blocks(donor_sequence)
    for name in sorted(PEDAL_CONTROLS):
        if name not in base_links or name not in donor_links:
            raise RuntimeError(f"missing pedal control {name!r}")
        base_data = base_links[name].interpolator.data
        donor_data = donor_links[name].interpolator.data
        if not base_data or not donor_data:
            raise RuntimeError(f"missing transform data for {name!r}")
        if base_data.rotation_type != donor_data.rotation_type:
            raise RuntimeError(f"rotation types differ for {name!r}")
        if base_data.num_rotation_keys != donor_data.num_rotation_keys:
            raise RuntimeError(f"rotation key counts differ for {name!r}")

        for target, source in zip(base_data.quaternion_keys, donor_data.quaternion_keys):
            target.time = source.time
            target.value.w = source.value.w
            target.value.x = source.value.x
            target.value.y = source.value.y
            target.value.z = source.value.z

    with open(args.output, "wb") as stream:
        base.write(stream)
    print("transplanted pedal tracks: " + ", ".join(name.decode("ascii") for name in sorted(PEDAL_CONTROLS)))


if __name__ == "__main__":
    main()
