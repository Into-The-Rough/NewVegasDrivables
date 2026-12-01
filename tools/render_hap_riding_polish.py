import argparse
import configparser
import hashlib
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
import render_hap_horse_rider_composite as composite

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "build/horse-riding-polish"


def surface_distance(bvh, point):
	nearest, normal, _, distance = bvh.find_nearest(point)
	if (point - nearest).dot(normal) >= 0:
		return distance
	#nearest-face normals misclassify points outside concave parts of the horse
	inside = 0
	for direction in (Vector((1, 0.137, 0.071)), Vector((-0.211, 1, 0.093)), Vector((0.173, 0.251, 1))):
		direction.normalize()
		origin = point.copy()
		crossings = 0
		for _ in range(64):
			hit, _, _, _ = bvh.ray_cast(origin, direction)
			if hit is None:
				break
			crossings += 1
			origin = hit + direction * 0.001
		else:
			raise RuntimeError("mesh containment ray did not escape")
		inside += crossings % 2
	return -distance if inside >= 2 else distance


def add_geometry(rider, path):
	composite.select_only(rider)
	before = set(bpy.context.scene.objects)
	bpy.ops.import_scene.nif(filepath=str(path), process="GEOMETRY_ONLY",
		animation=False, scale_correction=1.0)
	created = set(bpy.context.scene.objects) - before
	duplicates = {obj for obj in created if obj.type == "ARMATURE"}
	meshes = [obj for obj in created if obj.type == "MESH"]
	for mesh in meshes:
		if mesh.display_type == "WIRE":
			mesh.hide_render = True
		if mesh.parent in duplicates:
			mesh.parent = rider
		for modifier in mesh.modifiers:
			if modifier.type == "ARMATURE" and modifier.object in duplicates:
				modifier.object = rider
	for obj in duplicates:
		bpy.data.objects.remove(obj, do_unlink=True)
	return meshes


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--rider-kf", required=True)
	parser.add_argument("--horse-kf")
	parser.add_argument("--name", default="pat")
	parser.add_argument("--frames", type=int, default=7)
	parser.add_argument("--start-seconds", type=float, default=0)
	parser.add_argument("--end-seconds", type=float)
	parser.add_argument("--blend-seconds", type=float, default=0)
	parser.add_argument("--horse-blend-seconds", type=float)
	parser.add_argument("--previous-rider-kf")
	parser.add_argument("--previous-horse-kf")
	parser.add_argument("--loop-count", type=int, default=1)
	parser.add_argument("--paired-clamp", action="store_true",
		help="sample both one-shots at equal normalized progress, including their final pose")
	parser.add_argument("--measure-only", action="store_true")
	parser.add_argument("--output-directory", type=Path)
	parser.add_argument("--hand-detail", action="store_true")
	parser.add_argument("--head-detail", action="store_true")
	parser.add_argument("--front-view", action="store_true")
	args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
	if args.paired_clamp and args.loop_count != 1:
		parser.error("paired clamps cannot repeat")
	output = args.output_directory or WORK / (args.name + "-composite")
	output.mkdir(parents=True, exist_ok=True)
	for obj in list(bpy.data.objects):
		bpy.data.objects.remove(obj, do_unlink=True)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	horse_root = ROOT / "assets/work/hap-horse-spike/creature"
	horse, horse_meshes = composite.import_rider(str(horse_root / "skeleton.nif"),
		str(horse_root / "horse.nif"))
	horse.name = "Horse"
	horse_action = composite.import_kf(horse, args.horse_kf or str(horse_root / "mtidle.kf"))
	body_source = ROOT / "assets/work/wheelchair/rider_sources"
	rider, rider_meshes = composite.import_rider(str(body_source / "vanilla_skeleton.nif"),
		str(body_source / "vanilla_vaultsuit.nif"))
	hands = {}
	for side in ("left", "right"):
		hands[side] = add_geometry(rider, WORK / "sources" / (side + "hand.nif"))
		rider_meshes.extend(hands[side])
	rider_meshes.extend(add_geometry(rider, WORK / "sources/headhuman.nif"))
	composite.colour_rider(rider_meshes)
	material = composite.make_material("horse clay", (0.24, 0.115, 0.052), 0.8)
	for mesh in horse_meshes:
		mesh.data.materials.clear()
		mesh.data.materials.append(material)
	rider_action = composite.import_kf(rider, args.rider_kf, sample_fps=120)
	idle = composite.import_kf(rider, str(ROOT / "mod/meshes/characters/_male/idleanims/drivables/horse_pack/SpecialIdle_DrvHorse_Rider_Idle.kf"))
	previous_rider = composite.import_kf(rider, args.previous_rider_kf, sample_fps=120) if args.previous_rider_kf else None
	previous_horse = composite.import_kf(horse, args.previous_horse_kf) if args.previous_horse_kf else None
	if bool(previous_rider) != bool(previous_horse) or args.loop_count < 1:
		raise ValueError("transitions require both previous clips and a positive cycle count")
	yaw, _ = composite.rider_forward(rider, idle)
	yaw += math.pi / 2
	config = configparser.ConfigParser(interpolation=None, strict=False)
	config.read(ROOT / "config/NewVegasDrivables.ini")
	profile = config["Vehicle21"]
	trim = Vector(tuple(profile.getfloat(name) for name in
		("fRiderSideOffset", "fRiderFwdOffset", "fRiderZOffset")))
	socket = profile["sMountNode"]
	if socket not in horse.pose.bones:
		raise RuntimeError(f"missing runtime saddle socket {socket}")
	camera = composite.configure_render()[-1]
	scene.render.resolution_x = 960
	scene.render.resolution_y = 720
	scene.render.engine = "BLENDER_EEVEE"
	rider_start, rider_end = composite.frame_range(rider_action)
	clip_start = rider_start + args.start_seconds * 30
	clip_end = rider_start + args.end_seconds * 30 if args.end_seconds is not None else rider_end
	if not rider_start <= clip_start < clip_end <= rider_end or args.frames < 2:
		raise ValueError("invalid preview range")
	idle_basis = composite.sample_basis(rider, idle, composite.frame_range(idle)[0])
	horse_start, horse_end = composite.frame_range(horse_action)
	duration = (clip_end - clip_start) * args.loop_count
	body = next(mesh for mesh in horse_meshes if "horse body" in mesh.name.lower())
	rows = []
	for index in range(args.frames):
		fraction = index / (args.frames - 1)
		elapsed = fraction * duration
		rider_frame = clip_start + (elapsed % (clip_end - clip_start))
		if index == args.frames - 1:
			rider_frame = clip_end
		basis = composite.sample_basis(rider, rider_action, rider_frame)
		weight = 1.0
		if args.blend_seconds > 0:
			weight = min(1.0, elapsed / (args.blend_seconds * 30),
				(duration - elapsed) / (args.blend_seconds * 30))
			if previous_rider:
				start, end = composite.frame_range(previous_rider)
				previous_basis = composite.sample_basis(rider, previous_rider, start + elapsed % (end - start))
			else:
				weight = weight * weight * (3 - 2 * weight)
				previous_basis = idle_basis
			basis = {name: previous_basis[name].lerp(matrix, weight) for name, matrix in basis.items()}
		horse_frame = horse_start + ((rider_frame - rider_start) % (horse_end - horse_start))
		if args.paired_clamp:
			horse_frame = horse_start + (rider_frame - rider_start) / (rider_end - rider_start) * (horse_end - horse_start)
		if previous_horse:
			seconds = args.horse_blend_seconds or args.blend_seconds
			horse_weight = min(1.0, elapsed / (seconds * 30), (duration - elapsed) / (seconds * 30)) if seconds > 0 else 1.0
			horse_basis = composite.sample_basis(horse, horse_action, horse_frame)
			start, end = composite.frame_range(previous_horse)
			previous_basis = composite.sample_basis(horse, previous_horse, start + elapsed % (end - start))
			composite.apply_basis(horse, {name: previous_basis[name].lerp(matrix, horse_weight)
				for name, matrix in horse_basis.items()})
		else:
			horse.animation_data.action = horse_action
			composite.set_scene_frame(horse_frame)
		rider.animation_data.action = None
		composite.apply_basis(rider, basis)
		rotation = Matrix.Rotation(yaw, 4, "Z")
		anchor = rider.pose.bones[composite.RIDER_ANCHOR].head.copy()
		saddle = composite.bone_point(horse, socket)
		rotation.translation = saddle + trim - rotation.to_3x3() @ anchor
		rider.matrix_world = rotation
		bpy.context.view_layer.update()
		depsgraph = bpy.context.evaluated_depsgraph_get()
		bvh = BVHTree.FromObject(body, depsgraph)
		hand_distances = {side: [] for side in hands}
		for side, meshes in hands.items():
			for hand in meshes:
				evaluated = hand.evaluated_get(depsgraph)
				for vertex in evaluated.data.vertices:
					point = body.matrix_world.inverted() @ (evaluated.matrix_world @ vertex.co)
					hand_distances[side].append(surface_distance(bvh, point))
		distances = hand_distances["right"]
		points = {name: list(composite.bone_point(rider, name)) for name in
			("Bip01 Pelvis", "Bip01 Hand.R", "Bip01 Calf.L", "Bip01 Calf.R", "Bip01 Foot.L", "Bip01 Foot.R")}
		rows.append({"seconds": elapsed / 30,
			"source_seconds": (rider_frame - rider_start) / 30, "blend_weight": weight,
			"points": points, "saddle": list(saddle),
			"nearest_hand_surface_distance": min(abs(value) for value in distances),
			"minimum_signed_left_hand_distance": min(hand_distances["left"]),
			"minimum_signed_hand_distance": min(distances)})
		clearance = {}
		for mesh in rider_meshes:
			if mesh.hide_render or mesh.name not in ("UpperBody", "Arms"):
				continue
			evaluated = mesh.evaluated_get(depsgraph)
			for vertex in evaluated.data.vertices:
				point = evaluated.matrix_world @ vertex.co
				local = body.matrix_world.inverted() @ point
				distance = surface_distance(bvh, local)
				group = max(mesh.data.vertices[vertex.index].groups, key=lambda g: g.weight)
				name = mesh.vertex_groups[group.group].name
				if name not in clearance or distance < clearance[name]["distance"]:
					clearance[name] = {"distance": distance, "point": list(point), "vertex": vertex.index}
		rows[-1]["body_clearance"] = clearance
		if index == 0:
			minimum, maximum = composite.mesh_bounds(horse_meshes + rider_meshes)
			centre = (minimum + maximum) * 0.5
			span = maximum - minimum
			side = 1 if points["Bip01 Hand.R"][0] > points["Bip01 Pelvis"][0] else -1
			camera.location = centre + Vector((side * 1.1, 0.8, 0.5)).normalized() * max(span) * 2.4
			if args.front_view:
				camera.location = centre + Vector((0, 1, 0.35)).normalized() * max(span) * 2.4
			composite.look_at(camera, centre + Vector((0, 0, 12)))
		if args.hand_detail:
			wrist = composite.bone_point(rider, "Bip01 Hand.R")
			index_knuckle = composite.bone_point(rider, "Bip01 Finger1.R")
			little_knuckle = composite.bone_point(rider, "Bip01 Finger4.R")
			forward = ((index_knuckle + little_knuckle) * 0.5 - wrist).normalized()
			across = (index_knuckle - little_knuckle).normalized()
			normal = forward.cross(across).normalized()
			if normal.x * wrist.x < 0:
				normal.negate()
			centre = wrist + forward * 6
			camera.location = centre + normal * 40 + across * 8
			composite.look_at(camera, centre)
		elif args.head_detail:
			head = composite.bone_point(rider, "Bip01 Head")
			pelvis = composite.bone_point(rider, "Bip01 Pelvis")
			outward = pelvis - saddle
			outward.z = 0
			if outward.length < 1:
				outward = Vector((1, 0, 0))
			outward.normalize()
			camera.location = head + outward * 95 + Vector((0, 35, 20))
			composite.look_at(camera, head + Vector((0, 0, 3)))
		scene.render.filepath = str(output / f"frame-{index:03d}.png")
		if not args.measure_only:
			bpy.ops.render.render(write_still=True)
		print(json.dumps(rows[-1]), flush=True)
	(output / "contact-report.json").write_text(json.dumps({"rider_kf": args.rider_kf,
		"rider_sha256": hashlib.sha256(Path(args.rider_kf).read_bytes()).hexdigest(),
		"horse_sha256": hashlib.sha256(Path(args.horse_kf or horse_root / "mtidle.kf").read_bytes()).hexdigest(),
		"previous_rider_kf": args.previous_rider_kf, "previous_horse_kf": args.previous_horse_kf,
		"blend_seconds": args.blend_seconds, "loop_count": args.loop_count,
		"paired_clamp": args.paired_clamp,
		"horse_blend_seconds": args.horse_blend_seconds,
		"socket": socket, "profile_trim": list(trim), "samples": rows}, indent=2) + "\n")
	bpy.ops.wm.save_as_mainfile(filepath=str(output / "preview.blend"))


if __name__ == "__main__":
	main()
