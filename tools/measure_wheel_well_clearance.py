"""Measure the first tyre-to-body compression contact in a rigged vehicle blend."""

import argparse
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree


WHEELS = ("WheelFL", "WheelFR", "WheelRL", "WheelRR")


def arguments():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--report", required=True)
	parser.add_argument("--steer-max", type=float, default=30.0)
	parser.add_argument("--steer-step", type=float, default=1.0)
	parser.add_argument("--max-travel", type=float, default=18.0)
	parser.add_argument("--safety", type=float, default=0.5)
	parser.add_argument("--top-band", type=float, default=0.70)
	parser.add_argument("--expect-open-wheels", action="store_true")
	parser.add_argument("--covered-rear", action="store_true")
	parser.add_argument("--expected-front-cap", type=float)
	parser.add_argument("--linkage-compression", type=float)
	parser.add_argument("--linkage-droop", type=float)
	return parser.parse_args(values)


def evaluated_geometry(obj):
	depsgraph = bpy.context.evaluated_depsgraph_get()
	evaluated = obj.evaluated_get(depsgraph)
	mesh = evaluated.to_mesh()
	try:
		mesh.calc_loop_triangles()
		vertices = [evaluated.matrix_world @ vertex.co for vertex in mesh.vertices]
		faces = [tuple(triangle.vertices) for triangle in mesh.loop_triangles]
		return vertices, faces
	finally:
		evaluated.to_mesh_clear()


def body_tree():
	vertices = []
	faces = []
	parts = []
	face_parts = []
	for obj in bpy.context.scene.objects:
		if obj.type != "MESH" or obj.hide_render:
			continue
		if not obj.parent or obj.parent.type != "ARMATURE":
			continue
		if any(group.name in WHEELS for group in obj.vertex_groups):
			continue
		part_vertices, part_faces = evaluated_geometry(obj)
		base = len(vertices)
		vertices.extend(part_vertices)
		faces.extend(tuple(base + index for index in face) for face in part_faces)
		parts.append(obj.name)
		face_parts.extend([obj.name] * len(part_faces))
	if not faces:
		raise RuntimeError("no rendered body geometry found")
	return BVHTree.FromPolygons(vertices, faces, all_triangles=True), parts, face_parts


def tyre_geometry(obj):
	vertices, faces = evaluated_geometry(obj)
	minimum = Vector((min(vertex.x for vertex in vertices),
		min(vertex.y for vertex in vertices), min(vertex.z for vertex in vertices)))
	maximum = Vector((max(vertex.x for vertex in vertices),
		max(vertex.y for vertex in vertices), max(vertex.z for vertex in vertices)))
	centre = (minimum + maximum) * 0.5
	radius = max(math.hypot(vertex.x - centre.x, vertex.z - centre.z)
		for vertex in vertices)
	threshold = radius * 0.90
	tyre_faces = [face for face in faces if max(
		math.hypot(vertices[index].x - centre.x, vertices[index].z - centre.z)
		for index in face) >= threshold]
	if not tyre_faces:
		raise RuntimeError(f"{obj.name} has no outer tyre faces")
	return vertices, tyre_faces, centre, radius


def wheel_object(name):
	for obj in bpy.context.scene.objects:
		if obj.type == "MESH" and obj.vertex_groups.get(name):
			return obj
	return None


def wheel_assembly_skinning(name):
	objects = []
	fully_rigid = True
	for obj in sorted(bpy.context.scene.objects, key=lambda item: item.name):
		if obj.type != "MESH" or not obj.vertex_groups.get(name):
			continue
		group_names = {group.index: group.name for group in obj.vertex_groups}
		used_groups = set()
		minimum_weight = 1.0
		maximum_error = 0.0
		object_rigid = True
		for vertex in obj.data.vertices:
			weights = [(group_names.get(item.group), item.weight)
				for item in vertex.groups if item.weight > 1.0e-6]
			used_groups.update(group for group, _ in weights if group)
			target = next((weight for group, weight in weights if group == name), 0.0)
			minimum_weight = min(minimum_weight, target)
			maximum_error = max(maximum_error, abs(1.0 - target))
			if len(weights) != 1 or weights[0][0] != name or abs(target - 1.0) > 1.0e-4:
				object_rigid = False
		fully_rigid = fully_rigid and object_rigid
		objects.append({
			"name": obj.name,
			"vertices": len(obj.data.vertices),
			"used_bones": sorted(used_groups),
			"minimum_target_weight": minimum_weight,
			"maximum_target_weight_error": maximum_error,
			"single_bone_rigid": object_rigid,
		})
	if not objects:
		raise RuntimeError(f"{name} has no skinned wheel assembly")
	return objects, fully_rigid


def upper_tread_clearance(body, geometry, steer, top_band, maximum):
	vertices, faces, centre, radius = geometry
	outer = {index for face in faces for index in face}
	rotation = (Matrix.Translation(centre) @ Matrix.Rotation(steer, 4, "Z")
		@ Matrix.Translation(-centre))
	minimum = None
	limiting_point = None
	limiting_hit = None
	limiting_face = None
	rays = 0
	for index in outer:
		vertex = vertices[index]
		if vertex.z - centre.z < radius * top_band:
			continue
		point = rotation @ vertex
		hit, _, face, _ = body.ray_cast(point + Vector((0, 0, 0.01)),
			Vector((0, 0, 1)), maximum)
		if hit is None:
			continue
		rays += 1
		clearance = hit.z - point.z
		if minimum is None or clearance < minimum:
			minimum = clearance
			limiting_point = point
			limiting_hit = hit
			limiting_face = face
	return minimum, limiting_point, limiting_hit, limiting_face, rays


def conservative_cap(clearance, safety):
	return max(0.0, math.floor((clearance - safety) * 4.0) / 4.0)


def main():
	args = arguments()
	if (args.steer_step <= 0 or args.max_travel <= 0
		or args.top_band <= 0 or args.top_band >= 1):
		raise ValueError("measurement steps and maximum travel must be positive")
	if (args.linkage_compression is None) != (args.linkage_droop is None):
		raise ValueError("linkage compression and droop must be authored together")
	if args.expect_open_wheels and (args.covered_rear or args.expected_front_cap is not None):
		raise ValueError("covered wheel checks cannot be combined with open wheels")
	if args.expected_front_cap is not None and args.expected_front_cap < 0:
		raise ValueError("expected front cap cannot be negative")
	if (args.linkage_compression is not None
		and (args.linkage_compression <= 0 or args.linkage_droop <= 0)):
		raise ValueError("linkage compression and droop must be positive")
	body, body_parts, face_parts = body_tree()
	results = {}
	assemblies = {}
	all_rigid = True
	global_limit = None
	limiting = None
	open_wheels = []
	for name in WHEELS:
		assembly, rigid = wheel_assembly_skinning(name)
		assemblies[name] = {
			"objects": assembly,
			"single_bone_rigid": rigid,
		}
		all_rigid = all_rigid and rigid
		obj = wheel_object(name)
		if not obj:
			raise RuntimeError(f"{name} mesh is missing")
		geometry = tyre_geometry(obj)
		angles = [0.0] if name[5] == "R" else [
			-args.steer_max + index * args.steer_step
			for index in range(int(round(args.steer_max * 2.0 / args.steer_step)) + 1)]
		wheel_limit = None
		wheel_angle = 0.0
		wheel_point = None
		wheel_hit = None
		wheel_face = None
		wheel_rays = 0
		for angle in angles:
			clearance, point, hit, face, rays = upper_tread_clearance(body, geometry,
				math.radians(angle), args.top_band, args.max_travel + geometry[3] * 2.0)
			wheel_rays += rays
			if clearance is not None and (wheel_limit is None or clearance < wheel_limit):
				wheel_limit = clearance
				wheel_angle = angle
				wheel_point = point
				wheel_hit = hit
				wheel_face = face
		if wheel_limit is None:
			if not args.expect_open_wheels:
				raise RuntimeError(f"{name} has no upper-tread arch rays")
			open_wheels.append(name)
			results[name] = {
				"radius": geometry[3],
				"open_wheel": True,
				"minimum_upper_tread_gap": None,
				"recommended_conservative_cap": None,
				"accepted_rays": wheel_rays,
				"steer_samples": len(angles),
			}
			continue
		if args.expect_open_wheels:
			raise RuntimeError(
				f"{name} expected an open wheel but hit body geometry at {wheel_limit}")
		if global_limit is None or wheel_limit < global_limit:
			global_limit = wheel_limit
			limiting = name
		results[name] = {
			"radius": geometry[3],
			"minimum_upper_tread_gap": wheel_limit,
			"recommended_conservative_cap": conservative_cap(wheel_limit, args.safety),
			"limiting_steer_degrees": wheel_angle,
			"limiting_body_part": face_parts[wheel_face],
			"limiting_tread_point": list(wheel_point),
			"limiting_arch_hit": list(wheel_hit),
			"accepted_rays": wheel_rays,
			"steer_samples": len(angles),
		}
	front_limit = None if args.expect_open_wheels else min(
		results[name]["minimum_upper_tread_gap"] for name in WHEELS[:2])
	rear_limit = None if args.expect_open_wheels else min(
		results[name]["minimum_upper_tread_gap"] for name in WHEELS[2:])
	front_cap = None if front_limit is None else conservative_cap(front_limit, args.safety)
	recommended = None if args.expect_open_wheels else conservative_cap(global_limit, args.safety)
	open_passed = len(open_wheels) == len(WHEELS) if args.expect_open_wheels \
		else front_limit is not None and front_limit > args.safety \
			and (args.covered_rear or rear_limit > args.safety)
	front_cap_passed = args.expected_front_cap is None \
		or abs(front_cap - args.expected_front_cap) <= 0.001
	linkage_envelope = None
	if args.linkage_compression is not None:
		linkage_envelope = {
			"compression": args.linkage_compression,
			"droop": args.linkage_droop,
			"role": "reviewed hard render/contact envelope; not a tyre-body collision result",
		}
	report = {
		"passed": open_passed and front_cap_passed
			and (linkage_envelope is None or all_rigid),
		"blend": bpy.data.filepath,
		"body_parts": body_parts,
		"steer_range_degrees": [-args.steer_max, args.steer_max],
		"steer_step_degrees": args.steer_step,
		"maximum_tested_travel": args.max_travel,
		"measurement": "vertical upper-tread ray to rendered body",
		"measurement_role": "open-wheel classification; no soft bump-stop onset"
			if args.expect_open_wheels
			else "steering-aware upper-tread clearance bound"
			if args.expected_front_cap is not None
			else "soft bump-stop onset, not a hard render or support limit",
		"expected_open_wheels": args.expect_open_wheels,
		"covered_rear": args.covered_rear,
		"expected_front_cap": args.expected_front_cap,
		"front_cap_passed": front_cap_passed,
		"open_wheels": open_wheels,
		"top_band_radius_fraction": args.top_band,
		"safety": args.safety,
		"limiting_wheel": limiting,
		"minimum_upper_tread_gap": global_limit,
		"recommended_conservative_cap": recommended,
		"recommended_axle_caps": {
			"front": front_cap,
			"rear": None if rear_limit is None else conservative_cap(rear_limit, args.safety),
		},
		"droop_measurement": None,
		"droop_status": "not geometrically measured; reviewed linkage/contact envelope is authored separately"
			if linkage_envelope is not None
			else "not geometrically measured; no hard droop cap is recommended",
		"linkage_measurement": "single-bone wheel-corner skin ownership",
		"linkage_status": "the hub, control-arm and shock geometry translates rigidly with each wheel; nonzero travel is a reviewed presentation approximation",
		"wheel_assemblies": assemblies,
		"reviewed_linkage_envelope": linkage_envelope,
		"wheels": results,
	}
	with Path(args.report).open("w", encoding="utf-8", newline="\n") as report_file:
		report_file.write(json.dumps(report, indent=2) + "\n")
	print(json.dumps(report, indent=2))
	if not report["passed"]:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
