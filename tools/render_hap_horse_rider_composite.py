import argparse
import json
import math
import os
import sys

import bpy
from mathutils import Matrix, Vector


HORSE_SOCKET = "Saddle"
HORSE_STIRRUPS = {"L": "StirrupL", "R": "StirrupR"}
RIDER_ANCHOR = "Bip01 NonAccum"
RIDER_PELVIS = "Bip01 Pelvis"
RIDER_FEET = {"L": "Bip01 Foot.L", "R": "Bip01 Foot.R"}
RIDER_TOES = {"L": "Bip01 Toe0.L", "R": "Bip01 Toe0.R"}
WALK_METADATA_PHASE = 0.1
RESOLVED_HORSE_SOCKETS = {}


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--horse-idle-kf", required=True)
	parser.add_argument("--horse-walk-kf", required=True)
	parser.add_argument("--horse-report", required=True)
	parser.add_argument("--rider-skeleton", required=True)
	parser.add_argument("--rider-body", required=True)
	parser.add_argument("--rider-idle-kf", required=True)
	parser.add_argument("--rider-walk-kf", required=True)
	parser.add_argument("--output-root", required=True)
	parser.add_argument("--chosen-phase", type=float)
	return parser.parse_args(values)


def select_only(obj):
	bpy.ops.object.select_all(action="DESELECT")
	obj.hide_set(False)
	obj.select_set(True)
	bpy.context.view_layer.objects.active = obj


def require_file(path):
	if not os.path.isfile(path):
		raise FileNotFoundError(path)


def find_horse():
	armatures = [obj for obj in bpy.context.scene.objects if obj.type == "ARMATURE"
		and "CG" in obj.data.bones and "Spine1" in obj.data.bones]
	if len(armatures) != 1:
		raise RuntimeError(f"expected one HAP horse armature, found {len(armatures)}")
	return armatures[0]


def configure_horse_sockets(horse, report_path):
	with open(report_path, "r", encoding="utf-8") as stream:
		report = json.load(stream)
	reported = report.get("sockets", {})
	for name in (HORSE_SOCKET, *HORSE_STIRRUPS.values()):
		if name in horse.data.bones:
			RESOLVED_HORSE_SOCKETS[name] = {"mode": "bone", "bone": name}
			continue
		entry = reported.get(name)
		if not entry or "world_fnv" not in entry:
			raise RuntimeError(f"missing horse socket {name} in both blend and report")
		parent_name = entry.get("parent", "Spine1")
		if parent_name not in horse.data.bones:
			raise RuntimeError(f"missing parent {parent_name} for synthesized socket {name}")
		world_rest = Vector(entry["world_fnv"])
		local = horse.data.bones[parent_name].matrix_local.inverted() @ world_rest
		RESOLVED_HORSE_SOCKETS[name] = {
			"mode": "reported parent-local point",
			"parent": parent_name,
			"local": local,
			"reported_world_rest": world_rest,
		}


def horse_socket_point(horse, name):
	target = RESOLVED_HORSE_SOCKETS[name]
	if target["mode"] == "bone":
		return bone_point(horse, target["bone"])
	return horse.matrix_world @ (
		horse.pose.bones[target["parent"]].matrix @ target["local"])


def socket_report():
	result = {}
	for name, target in RESOLVED_HORSE_SOCKETS.items():
		result[name] = {
			key: list(value) if isinstance(value, Vector) else value
			for key, value in target.items()
		}
	return result


def clear_actions(horse):
	if horse.animation_data:
		horse.animation_data.action = None
	for action in list(bpy.data.actions):
		bpy.data.actions.remove(action)


def import_kf(armature, path, sample_fps=None):
	select_only(armature)
	armature.data.pose_position = "POSE"
	if sample_fps:
		from bl_ext.user_default.io_scene_niftools.modules.nif_import import animation as nif_animation
		from bl_ext.user_default.io_scene_niftools.modules.nif_import.animation import Animation
		previous_fps = nif_animation._FPS
		estimate_fps = Animation.set_frames_per_second
		def fixed_fps(animation, roots):
			animation.fps = sample_fps
			bpy.context.scene.render.fps = sample_fps
		Animation.set_frames_per_second = fixed_fps
	try:
		result = bpy.ops.import_scene.kf(
			filepath=path,
			files=[{"name": os.path.basename(path)}],
			scale_correction=1.0,
		)
	finally:
		if sample_fps:
			Animation.set_frames_per_second = estimate_fps
			nif_animation._FPS = previous_fps
	if "FINISHED" not in result or not armature.animation_data or not armature.animation_data.action:
		raise RuntimeError(f"KF did not bind to {armature.name}: {path}")
	action = armature.animation_data.action
	if sample_fps:
		#niftools rounds keys to whole frames; import densely then restore our 30 hz timeline
		for layer in action.layers:
			for strip in layer.strips:
				for bag in strip.channelbags:
					for curve in bag.fcurves:
						for key in curve.keyframe_points:
							key.co.x *= 30 / sample_fps
							key.handle_left.x *= 30 / sample_fps
							key.handle_right.x *= 30 / sample_fps
						curve.update()
		if action.use_frame_range:
			action.frame_start *= 30 / sample_fps
			action.frame_end *= 30 / sample_fps
		bpy.context.scene.render.fps = 30
	action.use_fake_user = True
	armature.animation_data.action = None
	return action


def import_rider(skeleton, body):
	scene = bpy.context.scene
	bpy.ops.object.select_all(action="DESELECT")
	bpy.context.view_layer.objects.active = None
	before = set(scene.objects)
	bpy.ops.import_scene.nif(
		filepath=skeleton,
		process="SKELETON_ONLY",
		animation=False,
		scale_correction=1.0,
	)
	new_armatures = [obj for obj in scene.objects if obj not in before and obj.type == "ARMATURE"]
	if len(new_armatures) != 1:
		raise RuntimeError(f"vanilla skeleton imported {len(new_armatures)} armatures")
	rider = new_armatures[0]
	required = {RIDER_ANCHOR, RIDER_PELVIS, *RIDER_FEET.values(), *RIDER_TOES.values()}
	missing = required - set(rider.data.bones.keys())
	if missing:
		raise RuntimeError("rider is missing bones: " + ", ".join(sorted(missing))
			+ "; imported: " + ", ".join(rider.data.bones.keys()))
	select_only(rider)
	before = set(scene.objects)
	bpy.ops.import_scene.nif(
		filepath=body,
		process="GEOMETRY_ONLY",
		animation=False,
		scale_correction=1.0,
	)
	created = [obj for obj in scene.objects if obj not in before]
	duplicate_armatures = [obj for obj in created if obj.type == "ARMATURE"]
	meshes = [obj for obj in created if obj.type == "MESH"]
	for mesh in meshes:
		if mesh.parent in duplicate_armatures:
			mesh.parent = rider
		for modifier in mesh.modifiers:
			if modifier.type == "ARMATURE" and modifier.object in duplicate_armatures:
				modifier.object = rider
	for duplicate in duplicate_armatures:
		bpy.data.objects.remove(duplicate, do_unlink=True)
	if not meshes:
		raise RuntimeError("vanilla rider body imported no meshes")
	rider.name = "HAP Rider"
	return rider, meshes


def make_material(name, colour, roughness=0.6, metallic=0.0, emission=None):
	material = bpy.data.materials.new(name)
	material.use_nodes = True
	shader = material.node_tree.nodes.get("Principled BSDF")
	shader.inputs["Base Color"].default_value = (*colour, 1.0)
	shader.inputs["Roughness"].default_value = roughness
	shader.inputs["Metallic"].default_value = metallic
	if emission is not None:
		shader.inputs["Emission Color"].default_value = (*emission, 1.0)
		shader.inputs["Emission Strength"].default_value = 2.0
	material.diffuse_color = (*colour, 1.0)
	return material


def colour_rider(meshes):
	material = make_material("HAP rider preview", (0.08, 0.24, 0.55), 0.72)
	for mesh in meshes:
		mesh.data.materials.clear()
		mesh.data.materials.append(material)


def frame_range(action):
	start, end = action.frame_range
	if end <= start:
		raise RuntimeError(f"empty action range for {action.name}: {start}, {end}")
	return float(start), float(end)


def set_scene_frame(value):
	base = math.floor(value)
	bpy.context.scene.frame_set(base, subframe=value - base)
	bpy.context.view_layer.update()


def sample_basis(armature, action, frame):
	armature.matrix_world = Matrix.Identity(4)
	armature.data.pose_position = "POSE"
	armature.animation_data.action = action
	set_scene_frame(frame)
	result = {bone.name: bone.matrix_basis.copy() for bone in armature.pose.bones}
	armature.animation_data.action = None
	return result


def apply_basis(armature, basis):
	for bone in armature.pose.bones:
		bone.matrix_basis = basis[bone.name].copy()
	bpy.context.view_layer.update()


def rider_frame_for(horse_frame, horse_action, rider_action, phase):
	horse_start, horse_end = frame_range(horse_action)
	rider_start, rider_end = frame_range(rider_action)
	normalized = (horse_frame - horse_start) / (horse_end - horse_start)
	normalized = (normalized + phase) % 1.0
	return rider_start + normalized * (rider_end - rider_start)


def bone_point(armature, name):
	return armature.matrix_world @ armature.pose.bones[name].head


def rider_forward(rider, action):
	start, _ = frame_range(action)
	basis = sample_basis(rider, action, start)
	apply_basis(rider, basis)
	forward = Vector((0.0, 0.0, 0.0))
	for side in RIDER_FEET:
		forward += rider.pose.bones[RIDER_TOES[side]].head - rider.pose.bones[RIDER_FEET[side]].head
	forward.z = 0.0
	if forward.length < 0.001:
		raise RuntimeError("could not derive rider forward direction from feet")
	forward.normalize()
	yaw = -math.atan2(forward.y, forward.x)
	world_forward = Matrix.Rotation(yaw, 3, "Z") @ forward
	if world_forward.dot(Vector((1.0, 0.0, 0.0))) < 0.999:
		raise RuntimeError(f"rider yaw did not face horse +X: {tuple(world_forward)}")
	return yaw, forward


def pose_pair(horse, horse_action, horse_frame, rider, rider_action, phase, yaw):
	rider_frame = rider_frame_for(horse_frame, horse_action, rider_action, phase)
	basis = sample_basis(rider, rider_action, rider_frame)
	horse.animation_data.action = horse_action
	set_scene_frame(horse_frame)
	rider.animation_data.action = None
	apply_basis(rider, basis)
	rotation = Matrix.Rotation(yaw, 4, "Z")
	anchor_local = rider.pose.bones[RIDER_ANCHOR].head.copy()
	saddle = horse_socket_point(horse, HORSE_SOCKET)
	rotation.translation = saddle - rotation.to_3x3() @ anchor_local
	rider.matrix_world = rotation
	bpy.context.view_layer.update()
	return rider_frame


def residual_snapshot(horse, rider, side_mapping):
	saddle = horse_socket_point(horse, HORSE_SOCKET)
	anchor = bone_point(rider, RIDER_ANCHOR)
	pelvis = bone_point(rider, RIDER_PELVIS)
	result = {
		"anchor_to_saddle": list(anchor - saddle),
		"anchor_to_saddle_distance": (anchor - saddle).length,
		"pelvis_to_saddle": list(pelvis - saddle),
		"pelvis_to_saddle_distance": (pelvis - saddle).length,
		"feet": {},
	}
	for rider_side, horse_side in side_mapping.items():
		foot = bone_point(rider, RIDER_FEET[rider_side])
		stirrup = horse_socket_point(horse, HORSE_STIRRUPS[horse_side])
		result["feet"][rider_side] = {
			"stirrup_side": horse_side,
			"foot": list(foot),
			"stirrup": list(stirrup),
			"residual": list(foot - stirrup),
			"distance": (foot - stirrup).length,
		}
	return result


def rms(values):
	return math.sqrt(sum(value * value for value in values) / len(values))


def vector_summary(vectors):
	distances = [vector.length for vector in vectors]
	return {
		"samples": len(vectors),
		"mean_vector": [sum(vector[axis] for vector in vectors) / len(vectors) for axis in range(3)],
		"rms_distance": rms(distances),
		"minimum_distance": min(distances),
		"maximum_distance": max(distances),
	}


def measure_cycle(horse, horse_action, rider, rider_action, phase, yaw, side_mapping,
		sample_count):
	start, end = frame_range(horse_action)
	pelvis_vectors = []
	anchor_vectors = []
	foot_vectors = {side: [] for side in RIDER_FEET}
	frames = []
	for index in range(sample_count):
		horse_frame = start + (end - start) * index / sample_count
		rider_frame = pose_pair(horse, horse_action, horse_frame, rider, rider_action, phase, yaw)
		snapshot = residual_snapshot(horse, rider, side_mapping)
		anchor_vectors.append(Vector(snapshot["anchor_to_saddle"]))
		pelvis_vectors.append(Vector(snapshot["pelvis_to_saddle"]))
		for side in RIDER_FEET:
			foot_vectors[side].append(Vector(snapshot["feet"][side]["residual"]))
		frames.append({
			"horse_frame": horse_frame,
			"rider_frame": rider_frame,
			"pelvis_to_saddle_distance": snapshot["pelvis_to_saddle_distance"],
			"foot_distances": {side: snapshot["feet"][side]["distance"]
				for side in RIDER_FEET},
		})
	all_feet = [vector for values in foot_vectors.values() for vector in values]
	return {
		"phase_normalized": phase,
		"phase_frames": phase * (frame_range(rider_action)[1] - frame_range(rider_action)[0]),
		"anchor_to_saddle": vector_summary(anchor_vectors),
		"pelvis_to_saddle": vector_summary(pelvis_vectors),
		"feet_to_stirrups": {
			"combined": vector_summary(all_feet),
			**{side: vector_summary(values) for side, values in foot_vectors.items()},
		},
		"frames": frames,
	}


def phase_key(value):
	value = ((value + 0.5) % 1.0) - 0.5
	return round(value, 6)


def phase_sweep(horse, horse_action, rider, rider_action, yaw):
	phases = {phase_key(-0.5 + index * 0.025) for index in range(40)}
	phases.update({-WALK_METADATA_PHASE, 0.0, WALK_METADATA_PHASE})
	mappings = {
		"named": {"L": "L", "R": "R"},
		"crossed": {"L": "R", "R": "L"},
	}
	results = []
	for phase in sorted(phases):
		entry = {"phase_normalized": phase, "phase_frames": phase * 32.0}
		for label, mapping in mappings.items():
			measurement = measure_cycle(horse, horse_action, rider, rider_action,
				phase, yaw, mapping, 16)
			entry[label + "_foot_rms"] = measurement["feet_to_stirrups"]["combined"]["rms_distance"]
		results.append(entry)
	best_named = min(results, key=lambda entry: entry["named_foot_rms"])
	best_crossed = min(results, key=lambda entry: entry["crossed_foot_rms"])
	if best_crossed["crossed_foot_rms"] < best_named["named_foot_rms"]:
		mapping_label = "crossed"
		mapping = mappings[mapping_label]
		score_key = "crossed_foot_rms"
	else:
		mapping_label = "named"
		mapping = mappings[mapping_label]
		score_key = "named_foot_rms"
	best = min(results, key=lambda entry: entry[score_key])
	return results, mapping_label, mapping, best["phase_normalized"], score_key


def make_marker(name, material, radius=1.35):
	bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=radius)
	marker = bpy.context.object
	marker.name = name
	marker.data.materials.append(material)
	marker.hide_render = True
	return marker


def create_markers():
	horse_material = make_material("horse contact", (0.05, 0.8, 0.18), 0.35,
		emission=(0.05, 0.8, 0.18))
	rider_material = make_material("rider contact", (1.0, 0.12, 0.03), 0.35,
		emission=(1.0, 0.12, 0.03))
	return {
		"saddle": make_marker("Contact Saddle", horse_material),
		"stirrup_L": make_marker("Contact Stirrup L", horse_material),
		"stirrup_R": make_marker("Contact Stirrup R", horse_material),
		"pelvis": make_marker("Contact Pelvis", rider_material),
		"foot_L": make_marker("Contact Foot L", rider_material),
		"foot_R": make_marker("Contact Foot R", rider_material),
	}


def update_markers(markers, horse, rider, visible):
	locations = {
		"saddle": horse_socket_point(horse, HORSE_SOCKET),
		"stirrup_L": horse_socket_point(horse, HORSE_STIRRUPS["L"]),
		"stirrup_R": horse_socket_point(horse, HORSE_STIRRUPS["R"]),
		"pelvis": bone_point(rider, RIDER_PELVIS),
		"foot_L": bone_point(rider, RIDER_FEET["L"]),
		"foot_R": bone_point(rider, RIDER_FEET["R"]),
	}
	for name, marker in markers.items():
		marker.location = locations[name]
		marker.hide_render = not visible


def look_at(obj, point):
	obj.rotation_euler = (Vector(point) - obj.location).to_track_quat("-Z", "Y").to_euler()


def configure_render():
	scene = bpy.context.scene
	scene.render.engine = "BLENDER_EEVEE"
	scene.render.resolution_x = 1000
	scene.render.resolution_y = 800
	scene.render.resolution_percentage = 100
	scene.render.image_settings.file_format = "PNG"
	scene.render.film_transparent = False
	scene.render.fps = 30
	scene.world = bpy.data.worlds.new("HAP composite world")
	scene.world.use_nodes = True
	scene.world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.018, 0.022, 0.03, 1.0)
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.55
	bpy.ops.mesh.primitive_plane_add(size=700, location=(0.0, 0.0, -0.45))
	ground = bpy.context.object
	ground.name = "Composite Ground"
	ground.data.materials.append(make_material("composite ground", (0.055, 0.065, 0.05), 0.88))
	bpy.ops.object.light_add(type="SUN", location=(180.0, -220.0, 300.0))
	sun = bpy.context.object
	sun.data.energy = 2.7
	sun.data.angle = math.radians(10.0)
	look_at(sun, (20.0, 0.0, 80.0))
	bpy.ops.object.light_add(type="AREA", location=(-180.0, -110.0, 230.0))
	fill = bpy.context.object
	fill.data.energy = 180000.0
	fill.data.size = 230.0
	look_at(fill, (20.0, 0.0, 90.0))
	bpy.ops.object.light_add(type="AREA", location=(210.0, 120.0, 180.0))
	rim = bpy.context.object
	rim.data.energy = 120000.0
	rim.data.size = 180.0
	look_at(rim, (20.0, 0.0, 95.0))
	bpy.ops.object.camera_add()
	camera = bpy.context.object
	camera.name = "Composite Camera"
	camera.data.lens = 58.0
	camera.data.clip_end = 3000.0
	scene.camera = camera
	return ground, sun, fill, rim, camera


def mesh_bounds(meshes):
	depsgraph = bpy.context.evaluated_depsgraph_get()
	points = []
	for mesh in meshes:
		if mesh.hide_render:
			continue
		evaluated = mesh.evaluated_get(depsgraph)
		points.extend(evaluated.matrix_world @ Vector(corner) for corner in evaluated.bound_box)
	if not points:
		raise RuntimeError("no visible meshes for composite bounds")
	minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
	maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
	return minimum, maximum


def render_view(camera, meshes, view, path):
	minimum, maximum = mesh_bounds(meshes)
	centre = (minimum + maximum) * 0.5
	span = maximum - minimum
	distance = max(span.x, span.y, span.z) * 2.65
	if view == "side":
		direction = Vector((0.0, -1.0, 0.18)).normalized()
	elif view == "three-quarter":
		direction = Vector((0.72, -1.0, 0.38)).normalized()
	else:
		raise ValueError(view)
	camera.location = centre + direction * distance
	look_at(camera, centre + Vector((0.0, 0.0, span.z * 0.04)))
	bpy.context.scene.render.filepath = path
	bpy.ops.render.render(write_still=True)
	return {
		"path": path,
		"view": view,
		"bounds": {"minimum": list(minimum), "maximum": list(maximum), "span": list(span)},
		"camera": list(camera.location),
	}


def phase_filename(phase):
	if abs(phase) < 0.000001:
		return "zero"
	prefix = "plus" if phase > 0 else "minus"
	return prefix + str(abs(phase)).replace(".", "p")


def main():
	args = parse_args()
	for path in (
		args.horse_idle_kf, args.horse_walk_kf, args.horse_report, args.rider_skeleton,
		args.rider_body, args.rider_idle_kf, args.rider_walk_kf,
	):
		require_file(path)
	os.makedirs(args.output_root, exist_ok=True)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	horse = find_horse()
	horse.name = "HAP Horse"
	horse.matrix_world = Matrix.Identity(4)
	configure_horse_sockets(horse, args.horse_report)
	horse_meshes = [obj for obj in scene.objects if obj.type == "MESH"
		and any(modifier.type == "ARMATURE" and modifier.object == horse for modifier in obj.modifiers)]
	if len(horse_meshes) != 5:
		raise RuntimeError(f"expected five textured horse meshes, found {len(horse_meshes)}")
	clear_actions(horse)
	horse_idle = import_kf(horse, args.horse_idle_kf)
	horse_walk = import_kf(horse, args.horse_walk_kf)
	rider, rider_meshes = import_rider(args.rider_skeleton, args.rider_body)
	colour_rider(rider_meshes)
	rider_idle = import_kf(rider, args.rider_idle_kf)
	rider_walk = import_kf(rider, args.rider_walk_kf)
	yaw, forward = rider_forward(rider, rider_idle)
	sweep, mapping_label, side_mapping, metric_phase, score_key = phase_sweep(
		horse, horse_walk, rider, rider_walk, yaw)
	chosen_phase = phase_key(args.chosen_phase) if args.chosen_phase is not None else WALK_METADATA_PHASE
	selection = "explicit override" if args.chosen_phase is not None else "HAP Rider_Walk source cycleOffset metadata"
	phase_scores = [entry[score_key] for entry in sweep]
	phase_sensitivity = {
		"minimum_foot_rms": min(phase_scores),
		"maximum_foot_rms": max(phase_scores),
		"spread": max(phase_scores) - min(phase_scores),
		"spread_percent_of_minimum":
			(max(phase_scores) - min(phase_scores)) * 100.0 / min(phase_scores),
		"interpretation": "foot contact is effectively phase-flat; metric_best is non-diagnostic",
	}
	walk_contact = measure_cycle(horse, horse_walk, rider, rider_walk, chosen_phase,
		yaw, side_mapping, 32)
	idle_contact = measure_cycle(horse, horse_idle, rider, rider_idle, 0.0,
		yaw, side_mapping, 25)
	markers = create_markers()
	render_objects = configure_render()
	camera = render_objects[-1]
	visible_meshes = horse_meshes + rider_meshes
	renders = []
	idle_start, idle_end = frame_range(horse_idle)
	idle_frame = (idle_start + idle_end) * 0.5
	idle_rider_frame = pose_pair(horse, horse_idle, idle_frame, rider, rider_idle, 0.0, yaw)
	update_markers(markers, horse, rider, False)
	for view in ("three-quarter", "side"):
		path = os.path.join(args.output_root, f"idle_{view}.png")
		renders.append(render_view(camera, visible_meshes, view, path))
	idle_snapshot = residual_snapshot(horse, rider, side_mapping)
	walk_start, walk_end = frame_range(horse_walk)
	walk_frame = (walk_start + walk_end) * 0.5
	visual_phases = {-WALK_METADATA_PHASE, 0.0, WALK_METADATA_PHASE, metric_phase, chosen_phase}
	phase_renders = []
	for phase in sorted(visual_phases):
		rider_frame = pose_pair(horse, horse_walk, walk_frame, rider, rider_walk, phase, yaw)
		update_markers(markers, horse, rider, True)
		path = os.path.join(args.output_root,
			f"walk_phase_{phase_filename(phase)}_side.png")
		entry = render_view(camera, visible_meshes, "side", path)
		entry["phase_normalized"] = phase
		entry["horse_frame"] = walk_frame
		entry["rider_frame"] = rider_frame
		entry["contact"] = residual_snapshot(horse, rider, side_mapping)
		phase_renders.append(entry)
	walk_rider_frame = pose_pair(horse, horse_walk, walk_frame, rider, rider_walk,
		chosen_phase, yaw)
	update_markers(markers, horse, rider, False)
	for view in ("three-quarter", "side"):
		path = os.path.join(args.output_root, f"walk_{view}.png")
		renders.append(render_view(camera, visible_meshes, view, path))
	walk_snapshot = residual_snapshot(horse, rider, side_mapping)
	report = {
		"schema": "drivables-hap-horse-rider-composite-v1",
		"source_blend": bpy.data.filepath,
		"inputs": {
			"horse_idle_kf": args.horse_idle_kf,
			"horse_walk_kf": args.horse_walk_kf,
			"horse_report": args.horse_report,
			"rider_skeleton": args.rider_skeleton,
			"rider_body": args.rider_body,
			"rider_idle_kf": args.rider_idle_kf,
			"rider_walk_kf": args.rider_walk_kf,
		},
		"attachment": {
			"horse_socket": HORSE_SOCKET,
			"rider_anchor": RIDER_ANCHOR,
			"measured_pelvis": RIDER_PELVIS,
			"rider_local_forward": list(forward),
			"yaw_degrees": math.degrees(yaw),
			"world_forward": [1.0, 0.0, 0.0],
			"side_mapping_label": mapping_label,
			"side_mapping": side_mapping,
			"resolved_horse_sockets": socket_report(),
		},
		"walk_phase": {
			"horse_cycle_offset": 0.0,
			"rider_metadata_cycle_offset": WALK_METADATA_PHASE,
			"phase_semantics": "rider normalized time = horse normalized time + phase",
			"score_key": score_key,
			"metric_best_phase": metric_phase,
			"chosen_phase": chosen_phase,
			"selection": selection,
			"sensitivity": phase_sensitivity,
			"sweep": sweep,
		},
		"contacts": {
			"idle_cycle": idle_contact,
			"walk_cycle": walk_contact,
			"idle_render_frame": {
				"horse_frame": idle_frame,
				"rider_frame": idle_rider_frame,
				"residuals": idle_snapshot,
			},
			"walk_render_frame": {
				"horse_frame": walk_frame,
				"rider_frame": walk_rider_frame,
				"residuals": walk_snapshot,
			},
		},
		"renders": renders,
		"phase_renders": phase_renders,
		"issues": [
			"the vanilla vault-suit preview body has no head or hand geometry",
			"horse saddle and stirrup sockets provide points only; socket orientation is not used",
			"socket side labels are crossed for the FNV rider: map rider L to StirrupR and rider R to StirrupL",
		],
	}
	report_path = os.path.join(args.output_root, "contact_report.json")
	with open(report_path, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
	print(json.dumps({
		"report": report_path,
		"chosen_phase": chosen_phase,
		"mapping": side_mapping,
		"walk_foot_rms": walk_contact["feet_to_stirrups"]["combined"]["rms_distance"],
		"renders": [entry["path"] for entry in renders],
		"phase_renders": [entry["path"] for entry in phase_renders],
	}, indent=2))


if __name__ == "__main__":
	try:
		main()
	except Exception:
		import traceback
		traceback.print_exc()
		os._exit(1)
