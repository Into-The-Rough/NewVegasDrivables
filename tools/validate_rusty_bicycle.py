import argparse
import json
import math
import sys

import bpy
from mathutils import Vector


def parse_args():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", required=True)
    return parser.parse_args(args)


def close(left, right, tolerance=0.001):
    return abs(left - right) <= tolerance


def point_line_distance(point, origin, axis):
    delta = point - origin
    return (delta - axis * delta.dot(axis)).length


def far_vertex(obj):
    return max(obj.data.vertices, key=lambda vertex: vertex.co.length).co.copy()


def world_vertex(obj, coordinate):
    return obj.matrix_world @ coordinate


def main():
    args = parse_args()
    expected_parents = {
        "Base": None,
        "RotControl": "Base",
        "BicycleFrame": "RotControl",
        "Crank": "RotControl",
        "Crank_Geometry": "Crank",
        "SteerAlign": "RotControl",
        "SteerFL": "SteerAlign",
        "SteeringAssembly": "SteerFL",
        "WheelFL": "SteerFL",
        "WheelFL_Geometry": "WheelFL",
        "WheelRL": "RotControl",
        "WheelRL_Geometry": "WheelRL",
    }
    failures = []
    for name, parent_name in expected_parents.items():
        obj = bpy.data.objects.get(name)
        if obj is None:
            failures.append(f"missing object {name}")
            continue
        actual = obj.parent.name if obj.parent else None
        if actual != parent_name:
            failures.append(f"{name} parent is {actual}, expected {parent_name}")

    identity_controls = ["Base", "RotControl", "SteerFL"]
    for name in identity_controls:
        obj = bpy.data.objects[name]
        rotated = any(abs(angle) > 0.0001 for angle in obj.rotation_euler)
        scaled = any(abs(axis - 1.0) > 0.0001 for axis in obj.scale)
        if obj.location.length > 0.0001 or rotated or scaled:
            failures.append(f"{name} is not identity at rest")

    front = bpy.data.objects["WheelFL"]
    rear = bpy.data.objects["WheelRL"]
    front_geometry = bpy.data.objects["WheelFL_Geometry"]
    rear_geometry = bpy.data.objects["WheelRL_Geometry"]
    crank = bpy.data.objects["Crank"]
    crank_geometry = bpy.data.objects["Crank_Geometry"]
    steer = bpy.data.objects["SteerFL"]
    steer_align = bpy.data.objects["SteerAlign"]
    steering_geometry = bpy.data.objects["SteeringAssembly"]
    frame = bpy.data.objects["BicycleFrame"]

    front_centre = front.matrix_world.translation.copy()
    rear_centre = rear.matrix_world.translation.copy()
    if not close(front_centre.x, 43.029, 0.01) or not close(front_centre.z, 24.5, 0.01):
        failures.append(f"front wheel centre is {list(front_centre)}")
    if not close(rear_centre.x, -43.029, 0.01) or not close(rear_centre.z, 24.5, 0.01):
        failures.append(f"rear wheel centre is {list(rear_centre)}")

    radii = {}
    for name, geometry in (("front", front_geometry), ("rear", rear_geometry)):
        radius = max(math.hypot(vertex.co.x, vertex.co.z) for vertex in geometry.data.vertices)
        radii[name] = radius
        if not close(radius, 24.5, 0.05):
            failures.append(f"{name} wheel radius is {radius}")

    total_vertices = sum(len(obj.data.vertices) for obj in bpy.data.objects if obj.type == "MESH")
    total_polygons = sum(len(obj.data.polygons) for obj in bpy.data.objects if obj.type == "MESH")
    if total_vertices != 3561 or total_polygons != 4970:
        failures.append(f"geometry totals are {total_vertices} vertices and {total_polygons} polygons")

    frame_matrix = frame.matrix_world.copy()
    wheel_results = {}
    for name, control, geometry, angle in (
        ("front", front, front_geometry, math.radians(31)),
        ("rear", rear, rear_geometry, math.radians(-29)),
    ):
        coordinate = far_vertex(geometry)
        pivot = control.matrix_world.translation.copy()
        before = world_vertex(geometry, coordinate)
        distance_before = (before - pivot).length
        control.rotation_euler.y = angle
        bpy.context.view_layer.update()
        after = world_vertex(geometry, coordinate)
        pivot_after = control.matrix_world.translation.copy()
        distance_after = (after - pivot_after).length
        displacement = (after - before).length
        wheel_results[name] = {
            "displacement": displacement,
            "radius_before": distance_before,
            "radius_after": distance_after,
        }
        if displacement < 1.0 or not close(distance_before, distance_after, 0.001):
            failures.append(f"{name} wheel pivot test failed")
        control.rotation_euler.y = 0
        bpy.context.view_layer.update()

    steer_axis = (steer_align.matrix_world.to_3x3() @ Vector((0, 0, 1))).normalized()
    steer_origin = steer.matrix_world.translation.copy()
    wheel_before = front.matrix_world.translation.copy()
    wheel_radius_before = point_line_distance(wheel_before, steer_origin, steer_axis)
    fork_coordinate = far_vertex(steering_geometry)
    fork_before = world_vertex(steering_geometry, fork_coordinate)
    steer.rotation_euler.z = math.radians(18)
    bpy.context.view_layer.update()
    wheel_after = front.matrix_world.translation.copy()
    fork_after = world_vertex(steering_geometry, fork_coordinate)
    wheel_radius_after = point_line_distance(wheel_after, steer_origin, steer_axis)
    steering_result = {
        "wheel_centre_displacement": (wheel_after - wheel_before).length,
        "fork_displacement": (fork_after - fork_before).length,
        "axis_radius_before": wheel_radius_before,
        "axis_radius_after": wheel_radius_after,
    }
    if steering_result["wheel_centre_displacement"] < 1.0:
        failures.append("front wheel did not follow steering")
    if steering_result["fork_displacement"] < 1.0:
        failures.append("fork did not follow steering")
    if not close(wheel_radius_before, wheel_radius_after, 0.001):
        failures.append("steering pivot radius changed")
    steer.rotation_euler.z = 0
    bpy.context.view_layer.update()

    crank_coordinate = far_vertex(crank_geometry)
    crank_pivot = crank.matrix_world.translation.copy()
    crank_before = world_vertex(crank_geometry, crank_coordinate)
    crank_distance_before = (crank_before - crank_pivot).length
    crank.rotation_euler.y = math.radians(37)
    bpy.context.view_layer.update()
    crank_after = world_vertex(crank_geometry, crank_coordinate)
    crank_distance_after = (crank_after - crank.matrix_world.translation).length
    crank_result = {
        "displacement": (crank_after - crank_before).length,
        "radius_before": crank_distance_before,
        "radius_after": crank_distance_after,
    }
    if crank_result["displacement"] < 1.0 or not close(crank_distance_before, crank_distance_after, 0.001):
        failures.append("crank pivot test failed")
    if any(abs(frame.matrix_world[row][column] - frame_matrix[row][column]) > 0.0001 for row in range(4) for column in range(4)):
        failures.append("frame moved during control tests")

    report = {
        "passed": not failures,
        "failures": failures,
        "vertices": total_vertices,
        "polygons": total_polygons,
        "wheel_centres": {
            "front": list(front_centre),
            "rear": list(rear_centre),
        },
        "wheel_radii": radii,
        "wheel_spin_tests": wheel_results,
        "steering_test": steering_result,
        "crank_test": crank_result,
    }
    with open(args.report, "w", encoding="utf-8") as stream:
        json.dump(report, stream, indent=2)
    print(json.dumps(report, indent=2))
    if failures:
        raise RuntimeError("; ".join(failures))


if __name__ == "__main__":
    main()
