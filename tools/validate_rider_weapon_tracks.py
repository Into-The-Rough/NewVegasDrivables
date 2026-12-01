import argparse
import struct
from pathlib import Path

from pyffi.formats.nif import NifFormat
from finalize_pogo_rider_kf import load_nif


ROOT = Path(__file__).resolve().parents[1]
POSES = (
    "BicycleRider", "ChariotPassenger", "ChariotRider", "ChariotRiderLeft",
    "ChariotRiderRight", "Horse_Pet", "MotorcycleRider", "Pillion", "PogoRider",
    "SkateboardRider", "WheelchairRider",
)
ASSETS = tuple(Path("mod/meshes/characters/_male/idleanims/drivables") /
    f"SpecialIdle_Drv{name}.kf" for name in POSES) + (
    Path("assets/game/rusty-bicycle/meshes/characters/_male/idleanims/drivables/"
         "SpecialIdle_DrvBicycleRider.kf"),
)


def exact(value, data):
    if isinstance(value, float):
        return struct.pack("<d", value)
    if value is None or isinstance(value, (int, str, bytes)):
        return value
    if hasattr(value, "get_value"):
        return exact(value.get_value(), data)
    if hasattr(value, "_get_filtered_attribute_list"):
        return tuple((field.name, exact(getattr(value, field.name), data))
            for field in value._get_filtered_attribute_list(data))
    if isinstance(value, (list, tuple)):
        return tuple(exact(item, data) for item in value)
    raise TypeError(type(value))


def metadata(sequence, data):
    return tuple((field.name, exact(getattr(sequence, field.name), data))
        for field in sequence._get_filtered_attribute_list(data)
        if field.name not in ("controlled_blocks", "num_controlled_blocks"))


def validate(path, before=None):
    data = load_nif(path)
    if (data.version, data.user_version, data.user_version_2) != (0x14020007, 11, 34):
        raise RuntimeError(f"{path}: incorrect FNV KF version")
    if len(data.roots) != 1 or not isinstance(data.roots[0], NifFormat.NiControllerSequence):
        raise RuntimeError(f"{path}: expected one animation sequence")
    sequence = data.roots[0]
    names = [link.get_node_name() for link in sequence.controlled_blocks]
    if b"Weapon" in names or len(names) != len(set(names)):
        raise RuntimeError(f"{path}: weapon override or duplicate binding")
    if sequence.num_controlled_blocks != len(names):
        raise RuntimeError(f"{path}: invalid binding count")
    if before:
        original = load_nif(before)
        old = original.roots[0]
        retained = [link for link in old.controlled_blocks if link.get_node_name() != b"Weapon"]
        if metadata(sequence, data) != metadata(old, original):
            raise RuntimeError(f"{path}: sequence timing, text keys or metadata changed")
        if len(retained) != len(names):
            raise RuntimeError(f"{path}: a body control was added or removed")
        for previous, current in zip(retained, sequence.controlled_blocks):
            if exact(previous, original) != exact(current, data):
                raise RuntimeError(f"{path}: body track changed: {current.get_node_name()!r}")
    return len(names)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--before-root", type=Path)
    args = parser.parse_args()
    for relative in ASSETS:
        count = validate(ROOT / relative, args.before_root / relative if args.before_root else None)
        print(f"{relative}: {count} body controls, native weapon ownership")
    print(f"validated {len(ASSETS)} rider assets")


if __name__ == "__main__":
    main()
