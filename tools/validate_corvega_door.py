#!/usr/bin/env python3
"""validate the corvega visual doors and measured one-body wheels."""

import configparser
import json
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat


ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / "mod" / "meshes" / "drivables" / "corvega"
WORK = ROOT / "assets" / "work" / "corvega"


def load(name):
    data = NifFormat.Data()
    with (BASE / name).open("rb") as stream:
        data.read(stream)
    return data


def nodes(data, name):
    return [block for block in data.get_global_iterator()
        if isinstance(block, NifFormat.NiNode) and block.name == name.encode()]


def shape(data, name):
    hits = [block for block in data.get_global_iterator()
        if isinstance(block, NifFormat.NiTriShape) and block.name == name.encode()]
    assert len(hits) == 1, (name, len(hits))
    return hits[0]


def close(left, right, tolerance=0.02):
    return math.isclose(float(left), float(right), abs_tol=tolerance)


def translation(node):
    return tuple(float(getattr(node.translation, axis)) for axis in "xyz")


def main():
    from validate_car_door_repairs import validate
    validate('corvega')
    model = load("corvega.nif")
    skeleton = load("skeleton.nif")
    onebody = load("corvega_onebody.nif")
    build_report = json.loads((WORK / "build_report.json").read_text(encoding="utf-8"))
    validation_path = WORK / "validation_report.json"
    validation_report = json.loads(validation_path.read_text(encoding="utf-8"))
    config = configparser.ConfigParser()
    config.read(ROOT / "config" / "NewVegasDrivables.ini")
    profile = config["Vehicle10"]

    for data in (model, skeleton, onebody):
        for name, side in (("DoorFL", 1), ("DoorFR", -1)):
            door = nodes(data, name)
            assert len(door) == 1
            assert door[0].rotation.is_identity() and door[0].scale == 1.0
            assert 47.0 < door[0].translation.x < 49.0
            assert 89.0 < side * door[0].translation.y < 92.0
            assert door[0].collision_object is None

    body = shape(model, "CorvegaBodyBody")
    assert body.data.num_vertices == 4132 and body.data.num_triangles == 4646
    assert [bone.name.decode() for bone in body.skin_instance.bones] \
        == ["Body", "Hood", "DoorFL", "DoorFR"]
    assert body.skin_instance.data.bone_list[2].num_vertices == 78
    assert body.skin_instance.data.bone_list[3].num_vertices == 78

    glass = shape(model, "CorvegaBodyGlass")
    assert [bone.name.decode() for bone in glass.skin_instance.bones] \
        == ["Body", "DoorFL", "DoorFR"]
    assert glass.skin_instance.data.bone_list[1].num_vertices == 15
    assert glass.skin_instance.data.bone_list[2].num_vertices == 15

    onebody_body = shape(onebody, "CorvegaBodyBody")
    assert [bone.name.decode() for bone in onebody_body.skin_instance.bones] \
        == ["Body", "Hood", "DoorFL", "DoorFR"]
    for name in ("DoorFL", "DoorFR"):
        door = nodes(onebody, name)[0]
        door_shapes = [block.name.decode() for block in door.tree()
            if isinstance(block, NifFormat.NiTriShape)]
        assert door_shapes == [f"CorvegaBodyGlass_{name}"], door_shapes
    bodies = [block for block in onebody.get_global_iterator()
        if type(block).__name__.startswith("bhkRigidBody")]
    assert len(bodies) == 1

    all_nodes = {
        block.name.decode(): block for block in onebody.get_global_iterator()
        if isinstance(block, NifFormat.NiNode) and block.name
    }
    parents = {
        id(child): parent for parent in onebody.get_global_iterator()
        if hasattr(parent, "children") for child in parent.children if child
    }
    expected_parents = {
        "SteerFL": "RotControl", "SteerFR": "RotControl",
        "WheelFL": "SteerFL", "WheelFR": "SteerFR",
        "WheelRL": "RotControl", "WheelRR": "RotControl",
    }
    wheel_report = {}
    for name in ("WheelFL", "WheelFR", "WheelRL", "WheelRR"):
        wheel = all_nodes[name]
        parent = parents[id(wheel)]
        assert parent.name.decode() == expected_parents[name]
        assert wheel.rotation.is_identity() and close(wheel.scale, 1.0, 1e-5)
        visible = [child for child in wheel.children
            if isinstance(child, NifFormat.NiTriShape)]
        assert [item.name.decode() for item in visible] == [f"{name}Body"]
        tyre = visible[0]
        assert tyre.skin_instance is None
        assert tyre.rotation.is_identity() and close(tyre.scale, 1.0, 1e-5)
        points = [
            (float(vertex.x + tyre.translation.x),
                float(vertex.y + tyre.translation.y),
                float(vertex.z + tyre.translation.z))
            for vertex in tyre.data.vertices
        ]
        radii = [math.hypot(point[0], point[2]) for point in points]
        radius = max(radii)
        outer_y = [point[1] for point, value in zip(points, radii)
            if radius - value < 0.02]
        assert outer_y
        axial_min, axial_max = min(outer_y), max(outer_y)
        half_width = (axial_max - axial_min) * 0.5
        axial_offset = (axial_max + axial_min) * 0.5
        expected_centre = build_report["wheel_tire_centres"][name]
        if name in ("WheelFL", "WheelFR"):
            steer = all_nodes[f"Steer{name[5:]}"]
            assert all(close(actual, expected) for actual, expected
                in zip(translation(steer), expected_centre))
            assert max(abs(value) for value in translation(wheel)) < 0.02
        else:
            assert all(close(actual, expected) for actual, expected
                in zip(translation(wheel), expected_centre))
        assert abs(axial_offset) < 0.02, (name, axial_offset)
        assert close(radius, build_report["wheel_tire_radii"][name])
        assert close(half_width, build_report["wheel_half_widths"][name])
        wheel_report[name] = {
            "radius": radius,
            "half_width": half_width,
            "axial_offset": axial_offset,
            "visible_shape": tyre.name.decode(),
            "parent": parent.name.decode(),
        }

    front_width = sum(wheel_report[name]["half_width"]
        for name in ("WheelFL", "WheelFR")) * 0.5
    rear_width = sum(wheel_report[name]["half_width"]
        for name in ("WheelRL", "WheelRR")) * 0.5
    half_track = sum(abs(build_report["wheel_tire_centres"][name][1])
        for name in wheel_report) * 0.25
    assert close(profile.getfloat("wheelHalfWidthUnitF"), front_width)
    assert close(profile.getfloat("wheelHalfWidthUnitR"), rear_width)
    assert close(profile.getfloat("fDynamicsHalfTrack"), half_track)
    validation_report["onebody_wheels"] = wheel_report
    with validation_path.open("w", encoding="utf-8", newline="\n") as stream:
        json.dump(validation_report, stream, indent=2)
        stream.write("\n")
    print("corvega: source doors and measured one-body wheels PASS")


if __name__ == "__main__":
    main()
