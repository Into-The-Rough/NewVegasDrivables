import argparse
import io
import math
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from finalize_horse_pet_kf import animation_pose, load_nif


def serialise(data):
    stream = io.BytesIO()
    data.write(stream)
    return stream.getvalue()


def check(profile, before):
    skeleton_path = ROOT / "assets/work/wheelchair/rider_sources/vanilla_skeleton.nif"
    skeleton = load_nif(str(skeleton_path))
    inherited = load_nif(str(skeleton_path))
    neck = next(node for node in inherited.get_global_iterator()
        if getattr(node, "name", b"") == b"Bip01 Neck")
    neck.rotation.set_identity()
    neck.rotation.m_11 = neck.rotation.m_22 = math.cos(.3)
    neck.rotation.m_12 = math.sin(.3)
    neck.rotation.m_21 = -math.sin(.3)
    folder = ROOT / "mod/meshes/characters/_male/idleanims/drivables/car_pack" / profile
    paths = sorted(folder.glob("*.kf"))
    assert len(paths) == 17
    bones = [f"Bip01 {side} {bone}".encode() for side in "LR"
        for bone in ("Clavicle", "UpperArm", "Forearm", "Hand", "Finger1")]
    for path in paths:
        data = load_nif(str(path))
        sequence = data.roots[0]
        links = [link for link in sequence.controlled_blocks if link.get_node_name() == b"Bip01 Neck"]
        assert len(links) == 1 and links[0].priority == 90, path
        for time in (sequence.start_time, (sequence.start_time + sequence.stop_time) / 2, sequence.stop_time):
            fitted = animation_pose(skeleton, sequence, time)
            played = animation_pose(inherited, sequence, time)
            for bone in bones:
                assert math.dist(fitted(bone)[1], played(bone)[1]) < .0001, (path, bone)
        if before:
            old = load_nif(str(before / profile / path.name))
            original = animation_pose(skeleton, old.roots[0], sequence.start_time)
            contaminated = animation_pose(inherited, old.roots[0], sequence.start_time)
            assert max(math.dist(original(bone)[1], contaminated(bone)[1]) for bone in bones) > 1
            for i, link in enumerate(sequence.controlled_blocks):
                if link.get_node_name() == b"Bip01 Neck":
                    sequence.controlled_blocks.pop(i)
                    break
            sequence.num_controlled_blocks = len(sequence.controlled_blocks)
            assert serialise(data) == serialise(old), f"existing tracks changed: {path}"
    print(f"PASS {profile}: 17 clips ignore inherited neck rotation, existing tracks preserved")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--profile", action="append")
    parser.add_argument("--before", type=Path)
    args = parser.parse_args()
    for profile in args.profile or ("highwayman", "death_car"):
        check(profile, args.before)
