import argparse
import json
import math
import sys

import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector


MESH_BONES = {
    "BicycleFrame": "Body",
    "Crank_Geometry": "Crank",
    "SteeringAssembly": "SteerFL",
    "WheelFL_Geometry": "WheelFL",
    "WheelRL_Geometry": "WheelRL",
    "RiderProxy": "Rider",
}


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", required=True)
    return parser.parse_args(args)


def close(left, right, tolerance=0.001):
    return abs(left - right) <= tolerance


def evaluated_vertex(obj, index):
    depsgraph = bpy.context.evaluated_depsgraph_get()
    evaluated = obj.evaluated_get(depsgraph)
    mesh = evaluated.to_mesh(preserve_all_data_layers=True, depsgraph=depsgraph)
    coordinate = evaluated.matrix_world @ mesh.vertices[index].co
    evaluated.to_mesh_clear()
    return coordinate


def farthest_vertex(obj, pivot):
    return max(
        obj.data.vertices,
        key=lambda vertex: (obj.matrix_world @ vertex.co - pivot).length,
    ).index


def connected_components(obj):
    adjacency = [set() for _ in obj.data.vertices]
    for edge in obj.data.edges:
        left, right = edge.vertices
        adjacency[left].add(right)
        adjacency[right].add(left)

    components = []
    seen = set()
    for start in range(len(obj.data.vertices)):
        if start in seen:
            continue
        pending = [start]
        seen.add(start)
        component = []
        while pending:
            vertex = pending.pop()
            component.append(vertex)
            for neighbour in adjacency[vertex]:
                if neighbour not in seen:
                    seen.add(neighbour)
                    pending.append(neighbour)
        components.append(component)
    return components


def set_nif_rotation(pose_bone, axis, angle, correction):
    pose_bone.matrix_basis = (
        correction
        @ Matrix.Rotation(angle, 4, axis)
        @ correction.inverted()
    )
    bpy.context.view_layer.update()


def reset_pose(armature):
    for pose_bone in armature.pose.bones:
        pose_bone.matrix_basis = Matrix.Identity(4)
    bpy.context.view_layer.update()


def main():
    args = parse_args()
    failures = []
    armature = bpy.data.objects.get("skeleton")
    if armature is None or armature.type != "ARMATURE":
        raise RuntimeError("skeleton armature is missing")

    expected_parents = {
        "Bip01": None,
        "Base": "Bip01",
        "RotControl": "Base",
        "BodyAdjust": "RotControl",
        "Body": "BodyAdjust",
        "Crank": "RotControl",
        "SteerAlign": "RotControl",
        "SteerFL": "SteerAlign",
        "BicycleGripL": "SteerFL",
        "BicycleGripR": "SteerFL",
        "WheelFL": "SteerFL",
        "WheelRL": "RotControl",
        "Rider": "RotControl",
    }
    for name, parent_name in expected_parents.items():
        bone = armature.data.bones.get(name)
        if bone is None:
            failures.append(f"missing bone {name}")
            continue
        actual = bone.parent.name if bone.parent else None
        if actual != parent_name:
            failures.append(f"{name} parent is {actual}, expected {parent_name}")

    mesh_results = {}
    for name, bone_name in MESH_BONES.items():
        obj = bpy.data.objects.get(name)
        if obj is None or obj.type != "MESH":
            failures.append(f"missing mesh {name}")
            continue
        group = obj.vertex_groups.get(bone_name)
        weighted = 0
        if group:
            for vertex in obj.data.vertices:
                weights = [entry.weight for entry in vertex.groups if entry.group == group.index]
                if weights and close(weights[0], 1.0, 0.0001):
                    weighted += 1
        mesh_results[name] = {
            "bone": bone_name,
            "vertices": len(obj.data.vertices),
            "triangles": len(obj.data.polygons),
            "fully_weighted_vertices": weighted,
        }
        if obj.parent != armature:
            failures.append(f"{name} is not parented to the armature")
        if weighted != len(obj.data.vertices):
            failures.append(f"{name} is not rigidly weighted to {bone_name}")

    meshes = [bpy.data.objects[name] for name in MESH_BONES if name in bpy.data.objects]
    vertices = sum(len(obj.data.vertices) for obj in meshes)
    triangles = sum(len(obj.data.polygons) for obj in meshes)
    if vertices <= 3561 or triangles <= 4970:
        failures.append(f"geometry totals do not include the rider proxy: {vertices} vertices and {triangles} triangles")

    steering = bpy.data.objects.get("SteeringAssembly")
    handlebar_components = [
        component for component in connected_components(steering)
        if len(component) == 132
    ] if steering else []
    handlebar_bounds = None
    if len(handlebar_components) != 1:
        failures.append(f"found {len(handlebar_components)} handlebar components, expected one")
    else:
        points = [steering.matrix_world @ steering.data.vertices[index].co for index in handlebar_components[0]]
        minimum = [min(point[axis] for point in points) for axis in range(3)]
        maximum = [max(point[axis] for point in points) for axis in range(3)]
        handlebar_bounds = {"minimum": minimum, "maximum": maximum}
        expected_minimum = (-6.05, -15.0, 66.71)
        expected_maximum = (19.74, 15.0, 79.69)
        if any(not close(actual, expected, 0.05) for actual, expected in zip(minimum, expected_minimum)):
            failures.append(f"handlebar minimum is {minimum}, expected {expected_minimum}")
        if any(not close(actual, expected, 0.05) for actual, expected in zip(maximum, expected_maximum)):
            failures.append(f"handlebar maximum is {maximum}, expected {expected_maximum}")

    correction = axis_conversion(from_forward="X", from_up="Y").to_4x4()
    reset_pose(armature)
    frame = bpy.data.objects["BicycleFrame"]
    frame_index = 0
    frame_rest = evaluated_vertex(frame, frame_index)
    pose_tests = {}

    for label, bone_name, mesh_name, angle in (
        ("front_wheel", "WheelFL", "WheelFL_Geometry", math.radians(34.0)),
        ("rear_wheel", "WheelRL", "WheelRL_Geometry", math.radians(-31.0)),
        ("crank", "Crank", "Crank_Geometry", math.radians(38.0)),
    ):
        pose_bone = armature.pose.bones[bone_name]
        pivot = pose_bone.matrix.translation.copy()
        obj = bpy.data.objects[mesh_name]
        index = farthest_vertex(obj, pivot)
        before = evaluated_vertex(obj, index)
        radius_before = (before - pivot).length
        set_nif_rotation(pose_bone, "Y", angle, correction)
        after = evaluated_vertex(obj, index)
        pivot_after = pose_bone.matrix.translation.copy()
        radius_after = (after - pivot_after).length
        displacement = (after - before).length
        pose_tests[label] = {
            "displacement": displacement,
            "radius_before": radius_before,
            "radius_after": radius_after,
        }
        if displacement < 1.0 or not close(radius_before, radius_after, 0.002):
            failures.append(f"{label} pose test failed")
        reset_pose(armature)

    front_bone = armature.pose.bones["WheelFL"]
    steering_bone = armature.pose.bones["SteerFL"]
    front_before = front_bone.matrix.translation.copy()
    grip_before = {
        name: armature.pose.bones[name].matrix.translation.copy()
        for name in ("BicycleGripL", "BicycleGripR")
    }
    steer_origin = steering_bone.matrix.translation.copy()
    set_nif_rotation(steering_bone, "Z", math.radians(18.0), correction)
    front_after = front_bone.matrix.translation.copy()
    steering_test = {
        "front_wheel_displacement": (front_after - front_before).length,
        "radius_before": (front_before - steer_origin).length,
        "radius_after": (front_after - steer_origin).length,
        "grips": {},
    }
    if steering_test["front_wheel_displacement"] < 1.0:
        failures.append("steering pose did not move the front wheel")
    if not close(steering_test["radius_before"], steering_test["radius_after"], 0.002):
        failures.append("steering pose changed the wheel pivot radius")
    for name, before in grip_before.items():
        after = armature.pose.bones[name].matrix.translation.copy()
        result = {
            "displacement": (after - before).length,
            "radius_before": (before - steer_origin).length,
            "radius_after": (after - steer_origin).length,
        }
        steering_test["grips"][name] = result
        if result["displacement"] < 1.0:
            failures.append(f"steering pose did not move {name}")
        if not close(result["radius_before"], result["radius_after"], 0.002):
            failures.append(f"steering pose changed {name} pivot radius")
    reset_pose(armature)

    if (evaluated_vertex(frame, frame_index) - frame_rest).length > 0.001:
        failures.append("frame moved during wheel, steering, or crank pose tests")

    bound = bpy.data.objects.get("BicycleBound")
    if bound is None:
        failures.append("bicycle bound is missing")
    if bpy.data.objects.get("BicycleHitBox") is not None:
        failures.append("bicycle still contains a custom ragdoll hit box")

    report = {
        "passed": not failures,
        "failures": failures,
        "vertices": vertices,
        "triangles": triangles,
        "mesh_weights": mesh_results,
        "pose_tests": pose_tests,
        "steering_test": steering_test,
        "handlebar_bounds": handlebar_bounds,
        "collision": {
            "bound": bound is not None,
            "ragdoll": False,
        },
    }
    with open(args.report, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
    print(json.dumps(report, indent=2))
    if failures:
        raise RuntimeError("; ".join(failures))


if __name__ == "__main__":
    main()
