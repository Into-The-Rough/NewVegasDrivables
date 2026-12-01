import argparse
from pathlib import Path
import sys

import numpy as np
from scipy.spatial.transform import Rotation

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from build_bicycle_hand_grip import native_grip
from finalize_horse_pet_kf import animation_pose, load_nif
from validate_rider_weapon_tracks import exact, metadata


def quat(value):
    return np.array((value.x, value.y, value.z, value.w))


def check(profile, before):
    folder = ROOT / "mod/meshes/characters/_male/idleanims/drivables/car_pack" / profile
    native, _ = native_grip()
    paths = sorted(folder.glob("*.kf"))
    assert len(paths) == 17
    for path in paths:
        data = load_nif(str(path))
        old_data = load_nif(str(before / path.name))
        clip, old = data.roots[0], old_data.roots[0]
        assert metadata(clip, data) == metadata(old, old_data)
        links = {b.get_node_name(): b for b in clip.controlled_blocks}
        previous = {b.get_node_name(): b for b in old.controlled_blocks}
        assert links.keys() == previous.keys()
        changed = 0
        for name, link in links.items():
            if b"Thumb" not in name:
                assert exact(link, data) == exact(previous[name], old_data), (path, name)
                continue
            changed += 1
            keys = link.interpolator.data.quaternion_keys
            old_keys = previous[name].interpolator.data.quaternion_keys
            assert [k.time for k in keys] == [k.time for k in old_keys]
            values = np.array([quat(k.value) for k in keys])
            assert np.allclose(np.linalg.norm(values, axis=1), 1, atol=1e-6)
            assert np.all(np.sum(values[:-1] * values[1:], axis=1) >= 0)
            if "GetIn" in path.name or "GetOut" in path.name:
                standing, seated = (0, -1) if "GetIn" in path.name else (-1, 0)
                assert abs(np.dot(values[standing], quat(old_keys[standing].value))) > 1 - 1e-6
                assert np.allclose(Rotation.from_quat(values[seated]).as_matrix(),
                    native[name.decode()], atol=1e-5)
            else:
                turns = Rotation.from_quat(values) * Rotation.from_quat(
                    [quat(k.value) for k in old_keys]).inv()
                assert np.max((turns[0].inv() * turns).magnitude()) < 1e-5
            if path.name.endswith("Driver_Idle.kf"):
                assert np.allclose(Rotation.from_quat(values[0]).as_matrix(), native[name.decode()], atol=1e-5)
        assert changed == 6
    skeleton = load_nif(str(ROOT / "assets/work/wheelchair/rider_sources/vanilla_skeleton.nif"))
    idle = load_nif(str(folder / "SpecialIdle_DrvCar_Driver_Idle.kf")).roots[0]
    for time in np.linspace(idle.start_time, idle.stop_time, 31):
        pose = animation_pose(skeleton, idle, time)
        for side in "LR":
            point = lambda bone: np.array(pose(f"Bip01 {side} {bone}".encode())[1])
            wrist, index, little = point("Hand"), point("Finger1"), point("Finger4")
            forward = (index + little) / 2 - wrist
            forward /= np.linalg.norm(forward)
            across = index - little
            across -= forward * np.dot(across, forward)
            across /= np.linalg.norm(across)
            for bone in ("Thumb11", "Thumb12"):
                assert np.dot(point(bone) - wrist, across) > 0, (time, side, bone)
    print("PASS: 17 clips, six thumb tracks only; native curl, gesture motion, standing ends and hand spacing preserved")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--profile", default="highwayman")
    parser.add_argument("--before", type=Path, required=True)
    args = parser.parse_args()
    check(args.profile, args.before)
