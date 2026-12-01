"""Check the serialized driver poses against the approved seats and cabin contacts."""
import argparse
import json
import math
from pathlib import Path
import sys

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from car_driver_profiles import CAR_DRIVER_PROFILES
from finalize_horse_pet_kf import animation_pose, load_nif
from OldRustyDriverAssets import angle
from OldRustyInteriorAssets import points, support_height


def check(name):
    profile = CAR_DRIVER_PROFILES[name]
    seat = {"highwayman": (0, 38, 10), "patrol_car": (-15.5, 32, 20)}[name]
    assert tuple(profile["seat"]) == seat
    pelvis_x = {"highwayman": -10.65724, "patrol_car": .84276}[name]
    skeleton = load_nif(str(ROOT / "assets/work/wheelchair/rider_sources/vanilla_skeleton.nif"))
    folder = ROOT / "mod/meshes/characters/_male/idleanims/drivables/car_pack" / name
    files = sorted(folder.glob("*.kf"))
    assert len(files) == 17
    car = load_nif(str(ROOT / f"mod/meshes/drivables/{name}/{name}_onebody.nif")).roots[0]
    seat_mesh = b"HighwaymanBody1_Body" if name == "highwayman" else b"PatrolSeatFront"
    cushion = next(n for n in car.tree() if getattr(n, "name", b"") == seat_mesh)
    cushion_points = points(cushion, car)
    results = []
    for path in files:
        clip = load_nif(str(path)).roots[0]
        transition = "GetIn" in path.stem or "GetOut" in path.stem
        idle = path.stem.endswith("Driver_Idle")
        bends, elbows, knees, contacts, pedals = [], [], [], [], []
        for time in np.linspace(clip.start_time, clip.stop_time, 61):
            evaluate = animation_pose(skeleton, clip, float(time))

            def point(bone):
                v = evaluate(bone.encode())[1]
                value = np.array((v[1], -v[0], v[2])) + seat
                assert np.isfinite(value).all(), (path.name, time, bone)
                return value

            if idle:
                pelvis = point("Bip01 Pelvis")
                assert math.dist(pelvis[:2], (pelvis_x, seat[1])) < .01
                assert abs(pelvis[2] - (seat[2] + profile.get("body_up", 0.0) + 36.85)) < .15
                eye_height = point("Bip01 Head")[2] + 6
                assert eye_height - profile["wheel_component"]["maximum"][2] > 2.5, (name, eye_height)
                if time == clip.start_time:
                    height = support_height(cushion_points, cushion.data.get_triangles(), pelvis)
                    assert 4 < pelvis[2] - height < 10, (name, pelvis, height)
            for side in "LR":
                shoulder, elbow, wrist = [point(f"Bip01 {side} {bone}")
                    for bone in ("UpperArm", "Forearm", "Hand")]
                fingers = [point(f"Bip01 {side} Finger{i}") for i in range(1, 5)]
                bend = angle(wrist - elbow, np.mean(fingers, axis=0) - wrist)
                seated = not transition or (
                    "GetIn" in path.stem and time == clip.stop_time
                    or "GetOut" in path.stem and time == clip.start_time)
                if seated:
                    assert bend < 25.2, (path.name, time, side, bend)
                    bends.append(bend)
                hip, knee, foot = [point(f"Bip01 {side} {bone}")
                    for bone in ("Thigh", "Calf", "Foot")]
                point(f"Bip01 {side} Toe0")
                if idle:
                    joint = angle(shoulder - elbow, wrist - elbow)
                    leg = angle(hip - knee, foot - knee)
                    assert 60 < joint < 160, (name, time, side, joint)
                    assert 80 < leg < 155, (name, time, side, leg)
                    elbows.append(joint)
                    knees.append(leg)
                    contact = math.dist(fingers[0], profile["wheel_grips"][side])
                    pedal = math.dist(foot, np.array(profile["pedals"][side]) + (-13, 0, 3.5))
                    assert contact < .02, (name, time, side, contact)
                    assert pedal < .02, (name, time, side, pedal)
                    contacts.append(contact)
                    pedals.append(pedal)
        if path.stem.endswith("Loop") or idle:
            first = animation_pose(skeleton, clip, clip.start_time)
            last = animation_pose(skeleton, clip, clip.stop_time)
            for link in clip.controlled_blocks:
                bone = link.get_node_name()
                assert math.dist(first(bone)[1], last(bone)[1]) < .01, (path.name, bone)
                assert np.max(np.abs(np.array(first(bone)[0])-last(bone)[0])) < .001, (path.name, bone)
        results.append({"clip": path.name, "maximum_seated_wrist": max(bends),
            "idle_elbows": [min(elbows), max(elbows)] if elbows else None,
            "idle_knees": [min(knees), max(knees)] if knees else None,
            "maximum_idle_grip_error": max(contacts, default=0),
            "maximum_idle_pedal_error": max(pedals, default=0)})
    print(f"PASS {name}: 17 native clips, seats, wrists, idle elbows/knees, contacts and loop seams")
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    report = {name: check(name) for name in ("highwayman", "patrol_car")}
    if args.output:
        args.output.write_text(json.dumps(report, indent=2) + "\n")
