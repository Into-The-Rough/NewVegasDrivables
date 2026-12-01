"""Blender rig build for the M26 Pershing tank.

The source FBX is one atlas-textured tank split into a hull, two track belts of
46 separate links each, thirteen running-gear wheels a side (idler, six road
wheels, five return rollers, drive sprocket), a turret with its antenna and a
gun with its mantlet, all +X forward with +Y on the tank's left. The build
turns it to FNV scale on the ground, hangs every part on a bone the plugin can
write (Turret > Gun > ProjectileNode, TrkWhlL01.. for the spinning wheels,
TrkL00..TrkL45 for the belt links ordered in the direction a forward-driving
belt travels) and exports the body, hulk and skeleton NIFs the way the other
fleet vehicles are built."""

import argparse
import json
import math
import os
import sys

import bmesh
import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Quaternion, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from build_old_rusty_car import (
	add_bound,
	add_hulk_collision,
	align_actor_skeleton,
	configure_material,
	configure_preview,
	count_triangles,
	export_nif,
	flatten_body_nif,
	select_only,
	world_bounds,
)
from build_hotrod_replacement import support_points


#the model is about 1.11 times the real tank, 3.51 m across the tracks
SCALE = 63.5
TRACKS = {"Chassi.002": "L", "Chassi.001": "R"}
TURRET = {"Chassi.129", "Chassi.029", "Chassi.032", "Chassi.035"}
GUN = {"Chassi.185", "Chassi.046"}
MANTLET = "Chassi.046"
BARREL = "Chassi.185"
TURRET_MAIN = "Chassi.129"
WHEEL_RANGE = {f"Chassi.{index:03d}" for index in range(3, 27)} | {"Chassi.174", "Chassi.199"}
#the whip antenna stands well above the turret roof and is not a collision surface
ANTENNA_TOP = 3.1
LINK_PLATE_VERTICES = 56
CORRECTION_INV = axis_conversion(from_forward="X", from_up="Y").to_4x4().inverted()
GLOSS_PREFIX = "pershing_"


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True, help="the source fbx")
	parser.add_argument("--textures", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--controls-preview", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(values)


def import_fbx(path):
	before = set(bpy.data.objects)
	bpy.ops.wm.fbx_import(filepath=path)
	created = [obj for obj in bpy.data.objects if obj not in before]
	meshes = {}
	for obj in created:
		if obj.type != "MESH":
			bpy.data.objects.remove(obj, do_unlink=True)
			continue
		obj.data.transform(obj.matrix_world)
		obj.matrix_world = Matrix.Identity(4)
		meshes[obj.name] = obj
	return meshes


def bounds_of(obj):
	return world_bounds([obj])


def join(objects, name):
	select_only(objects, objects[0])
	bpy.ops.object.join()
	obj = bpy.context.object
	obj.name = name
	obj.data.name = f"{name}_Mesh"
	return obj


def finish_shape(obj, name, material):
	obj.name = name
	obj.data.name = f"{name}_Mesh"
	obj.data.materials.clear()
	obj.data.materials.append(material)
	for polygon in obj.data.polygons:
		polygon.material_index = 0
	for layer in [layer for layer in obj.data.uv_layers if layer != obj.data.uv_layers[0]]:
		obj.data.uv_layers.remove(layer)
	for attribute in [a for a in obj.data.color_attributes]:
		obj.data.color_attributes.remove(attribute)
	select_only([obj], obj)
	triangulate = obj.modifiers.new("Triangulate", "TRIANGULATE")
	triangulate.keep_custom_normals = True
	bpy.ops.object.modifier_apply(modifier=triangulate.name)
	obj.nif_object.flags = 0x8000E


def components(obj):
	bm = bmesh.new()
	bm.from_mesh(obj.data)
	bm.verts.ensure_lookup_table()
	seen = set()
	result = []
	for seed in bm.verts:
		if seed.index in seen:
			continue
		stack = [seed]
		seen.add(seed.index)
		island = []
		while stack:
			vert = stack.pop()
			island.append(vert.index)
			for edge in vert.link_edges:
				other = edge.other_vert(vert)
				if other.index not in seen:
					seen.add(other.index)
					stack.append(other)
		result.append(island)
	bm.free()
	return result


def centroid_of(obj, indices):
	total = Vector((0.0, 0.0, 0.0))
	for index in indices:
		total += obj.data.vertices[index].co
	return total / len(indices)


def belt_links(obj):
	"""Group the belt into links (plate plus its horns and pad) ordered along the
	loop in the direction a forward-driving belt travels: the bottom run moves
	rearward relative to the hull, so the angle about the loop centre decreases."""
	islands = components(obj)
	plates = [island for island in islands if len(island) == LINK_PLATE_VERTICES]
	others = [island for island in islands if len(island) != LINK_PLATE_VERTICES]
	if len(plates) < 20:
		raise RuntimeError(f"{obj.name} has {len(plates)} plates, not a belt")
	centres = [centroid_of(obj, plate) for plate in plates]
	members = [list(plate) for plate in plates]
	for island in others:
		centre = centroid_of(obj, island)
		nearest = min(range(len(plates)), key=lambda i: (centres[i] - centre).length_squared)
		members[nearest].extend(island)
	loop_centre = sum(centres, Vector()) / len(centres)
	order = sorted(range(len(plates)),
		key=lambda i: -math.atan2(centres[i].z - loop_centre.z, centres[i].x - loop_centre.x))
	links = [(centres[i], members[i]) for i in order]
	count = len(links)
	frames = []
	for index, (centre, _) in enumerate(links):
		ahead = links[(index + 1) % count][0]
		behind = links[(index - 1) % count][0]
		tangent = (ahead - behind).normalized()
		#the axle direction is the tank's y, the frame stays right handed
		axle = Vector((0.0, 1.0, 0.0))
		normal = tangent.cross(axle).normalized()
		tangent = axle.cross(normal).normalized()
		rotation = Matrix((tangent, axle, normal)).transposed().to_4x4()
		rotation.translation = centre
		frames.append(rotation)
	pitch = sum((links[(i + 1) % count][0] - links[i][0]).length for i in range(count)) / count
	return links, frames, pitch


def wheel_frame(obj):
	minimum, maximum = bounds_of(obj)
	centre = (minimum + maximum) * 0.5
	radius = (maximum.z - minimum.z) * 0.5
	half_width = (maximum.y - minimum.y) * 0.5
	return centre, radius, half_width


def create_rig(bones):
	armature_data = bpy.data.armatures.new("pershing_skeleton")
	armature = bpy.data.objects.new("skeleton", armature_data)
	bpy.context.scene.collection.objects.link(armature)
	armature.show_in_front = True
	armature.nif_object.nodetype = "BSFadeNode"
	armature.nif_object.flags = 0x8000E
	armature.nif_object.bsxflags = 16
	armature_data.nif_armature.axis_forward = "X"
	armature_data.nif_armature.axis_up = "Y"
	armature_data.nif_armature.skeleton_id = 0
	select_only([armature], armature)
	bpy.ops.object.mode_set(mode="EDIT")
	created = {}
	for name, parent_name, nif_matrix in bones:
		bone = armature_data.edit_bones.new(name)
		bone.tail = Vector((0.0, 0.0, 10.0))
		bone.matrix = nif_matrix @ CORRECTION_INV
		bone.length = 10.0
		if parent_name:
			bone.parent = created[parent_name]
			bone.use_connect = False
		created[name] = bone
	bpy.ops.object.mode_set(mode="OBJECT")
	return armature


def skin_groups(obj, armature, groups):
	"""groups maps a bone name to the vertex indices it owns, every vertex once."""
	obj.parent = armature
	obj.matrix_parent_inverse = Matrix.Identity(4)
	obj.matrix_basis = Matrix.Identity(4)
	obj.nif_object.skeleton_root = armature.name
	obj.vertex_groups.clear()
	owned = 0
	for bone_name, indices in groups.items():
		group = obj.vertex_groups.new(name=bone_name)
		group.add(indices, 1.0, "REPLACE")
		owned += len(indices)
	if owned != len(obj.data.vertices):
		raise RuntimeError(f"{obj.name}: {owned} of {len(obj.data.vertices)} vertices are skinned")
	body_part = obj.data.attributes.get("BP_TORSO")
	if body_part is None:
		body_part = obj.data.attributes.new("BP_TORSO", "BOOLEAN", "FACE")
	for polygon in body_part.data:
		polygon.value = True
	modifier = obj.modifiers.new("Armature", "ARMATURE")
	modifier.object = armature
	modifier.use_vertex_groups = True
	modifier.use_bone_envelopes = False


def patch_texture_paths(filepath):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses

	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	for block in [item for root in data.roots for item in root.tree(unique=True)]:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			name = os.path.basename(str(texture).replace("\\", "/")).lower()
			if name.startswith(GLOSS_PREFIX):
				block.textures[index] = f"textures\\drivables\\{name.replace('.png', '.dds')}"
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def interpolate(a, b, t):
	rotation = a.to_quaternion().slerp(b.to_quaternion(), t).to_matrix().to_4x4()
	rotation.translation = a.translation.lerp(b.translation, t)
	return rotation


def main():
	args = parse_args()
	for path in (args.blend, args.skeleton, args.body, args.hulk, args.preview,
			args.controls_preview, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0

	live = configure_material("pershing", os.path.join(args.textures, "pershing_d.png"),
		os.path.join(args.textures, "pershing_n.png"))
	hulk = configure_material("pershing_hulk", os.path.join(args.textures, "pershing_hulk_d.png"),
		os.path.join(args.textures, "pershing_n.png"))
	for material in (live, hulk):
		material.use_backface_culling = False

	meshes = import_fbx(args.input)
	missing = (set(TRACKS) | TURRET | GUN | WHEEL_RANGE) - set(meshes)
	if missing:
		raise RuntimeError(f"source is missing {sorted(missing)}")
	wheels = {name: meshes[name] for name in WHEEL_RANGE}
	#the belts touch the ground, the road wheels ride inside them
	ground = min(bounds_of(meshes[name])[0].z for name in list(WHEEL_RANGE) + list(TRACKS))
	transform = Matrix.Translation((0.0, 0.0, -ground * SCALE)) @ Matrix.Diagonal((SCALE, SCALE, SCALE, 1.0))
	for obj in meshes.values():
		obj.data.transform(transform)

	#the turret ring is the lowest band of the turret, the trunnion the mantlet centre
	turret_main = meshes[TURRET_MAIN]
	turret_min, turret_max = bounds_of(turret_main)
	ring = [v.co for v in turret_main.data.vertices if v.co.z < turret_min.z + 4.0]
	ring_centre = sum(ring, Vector()) / len(ring)
	turret_pivot = Vector((ring_centre.x, ring_centre.y, turret_min.z))
	mantlet_min, mantlet_max = bounds_of(meshes[MANTLET])
	barrel_min, barrel_max = bounds_of(meshes[BARREL])
	barrel_z = (barrel_min.z + barrel_max.z) * 0.5
	gun_pivot = Vector(((mantlet_min.x + mantlet_max.x) * 0.5, 0.0, barrel_z))
	muzzle = Vector((barrel_max.x - 4.0, 0.0, barrel_z))

	shapes = []
	groups = {}
	geometry = {}
	wheel_info = {}
	side_wheels = {"L": [], "R": []}
	for name, obj in wheels.items():
		centre, radius, half_width = wheel_frame(obj)
		side = "L" if centre.y > 0 else "R"
		side_wheels[side].append((centre, radius, half_width, obj))
	bones = [
		("Bip01", None, Matrix.Rotation(math.radians(-90.0), 4, "Z")),
		("Base", "Bip01", Matrix.Identity(4)),
		("RotControl", "Base", Matrix.Identity(4)),
		("Body", "RotControl", Matrix.Identity(4)),
	]
	road_front = {}
	road_rear = {}
	for side in ("L", "R"):
		ordered = sorted(side_wheels[side], key=lambda entry: -entry[0].x)
		for index, (centre, radius, half_width, obj) in enumerate(ordered, start=1):
			bone = f"TrkWhl{side}{index:02d}"
			bones.append((bone, "RotControl", Matrix.Translation(centre)))
			finish_shape(obj, bone, live)
			shapes.append(obj)
			groups[bone] = {bone: list(range(len(obj.data.vertices)))}
			wheel_info[bone] = {"centre": [round(v, 3) for v in centre], "radius": round(radius, 3),
				"half_width": round(half_width, 3)}
		road = [entry for entry in ordered if entry[0].z < 40.0]
		road_front[side] = road[0][0]
		road_rear[side] = road[-1][0]
	#the four dynamics contacts are empties on the outer road wheels, the plugin's
	#steer and travel writes land on nothing visible
	for side in ("L", "R"):
		bones.append((f"SteerF{side}", "RotControl", Matrix.Translation(road_front[side])))
		bones.append((f"WheelF{side}", f"SteerF{side}", Matrix.Translation(road_front[side])))
		bones.append((f"WheelR{side}", "RotControl", Matrix.Translation(road_rear[side])))
	bones.append(("Turret", "RotControl", Matrix.Translation(turret_pivot)))
	bones.append(("Gun", "Turret", Matrix.Translation(gun_pivot)))
	bones.append(("ProjectileNode", "Gun", Matrix.Translation(muzzle)))

	belts = {}
	for name, side in TRACKS.items():
		obj = meshes[name]
		links, frames, pitch = belt_links(obj)
		belt = f"Track{side}"
		finish_shape(obj, belt, live)
		shapes.append(obj)
		link_groups = {}
		for index, ((centre, members), frame) in enumerate(zip(links, frames)):
			bone = f"Trk{side}{index:02d}"
			bones.append((bone, "RotControl", frame))
			link_groups[bone] = members
		groups[belt] = link_groups
		belts[belt] = {"links": len(links), "pitch": round(pitch, 3),
			"loop_centre": [round(v, 3) for v in (sum((c for c, _ in links), Vector()) / len(links))],
			"frames": [[round(v, 4) for row in frame for v in row] for frame in frames]}

	turret = join([meshes[name] for name in sorted(TURRET)], "Turret")
	finish_shape(turret, "Turret", live)
	shapes.append(turret)
	groups["Turret"] = {"Turret": list(range(len(turret.data.vertices)))}
	gun = join([meshes[name] for name in sorted(GUN)], "Gun")
	finish_shape(gun, "Gun", live)
	shapes.append(gun)
	groups["Gun"] = {"Gun": list(range(len(gun.data.vertices)))}
	body_parts = [obj for name, obj in meshes.items()
		if name not in TRACKS and name not in TURRET and name not in GUN and name not in WHEEL_RANGE]
	body = join(body_parts, "PershingHull")
	finish_shape(body, "PershingHull", live)
	shapes.append(body)
	groups["PershingHull"] = {"Body": list(range(len(body.data.vertices)))}
	for obj in shapes:
		geometry[obj.name] = {"triangles": count_triangles(obj), "vertices": len(obj.data.vertices)}

	minimum, maximum = world_bounds(shapes)
	#the collision hull is the armour: hull, running gear and turret below the antenna, no barrel
	hull_shapes = [obj for obj in shapes if obj.name not in ("Gun",)]
	hull_points = []
	for obj in hull_shapes:
		for vertex in obj.data.vertices:
			if obj.name == "Turret" and vertex.co.z > ANTENNA_TOP * SCALE - ground * SCALE:
				continue
			hull_points.append(obj.matrix_world @ vertex.co)
	hull_min = Vector((min(p.x for p in hull_points), min(p.y for p in hull_points), min(p.z for p in hull_points)))
	hull_max = Vector((max(p.x for p in hull_points), max(p.y for p in hull_points), max(p.z for p in hull_points)))
	support = support_points([obj for obj in hull_shapes if obj.name != "Turret"])
	turret_body = [obj.matrix_world @ v.co for v in turret.data.vertices
		if v.co.z <= ANTENNA_TOP * SCALE - ground * SCALE]
	support_z = max(p[2] for p in support)
	turret_top = max(p.z for p in turret_body)
	turret_span = ((min(p.x for p in turret_body), max(p.x for p in turret_body)),
		(min(p.y for p in turret_body), max(p.y for p in turret_body)))
	for x in turret_span[0]:
		for y in turret_span[1]:
			support.append([round(x, 2), round(y, 2), round(turret_top, 2)])

	ground_obj = configure_preview(minimum, maximum, args.preview)
	scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 0.9
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 1.25
	scene.render.filepath = args.preview
	bpy.ops.render.render(write_still=True)
	ground_obj.hide_render = True

	#the wreck is the same geometry rigid under one root with charred sheets
	for obj in shapes:
		obj.data.materials[0] = hulk
	hulk_root = bpy.data.objects.new("PershingHulk", None)
	scene.collection.objects.link(hulk_root)
	hulk_root.nif_object.nodetype = "BSFadeNode"
	hulk_root.nif_object.flags = 0x8000E
	hulk_root.nif_object.bsxflags = 130
	for obj in shapes:
		obj.parent = hulk_root
	collision = add_hulk_collision(hulk_root, hull_min, hull_max)
	export_nif(args.hulk, [hulk_root, *shapes, collision])
	patch_texture_paths(args.hulk)
	for obj in shapes:
		obj.parent = None
		obj.data.materials[0] = live
	bpy.data.objects.remove(collision, do_unlink=True)
	bpy.data.objects.remove(hulk_root, do_unlink=True)

	armature = create_rig(bones)
	armature.name = "skeleton"
	armature.data.name = "pershing_skeleton"
	for obj in shapes:
		skin_groups(obj, armature, groups[obj.name])

	#the controls preview poses the rig the way the plugin will: turret slewed,
	#gun raised, wheels spun and the belts half a link along their loops
	select_only([armature], armature)
	bpy.ops.object.mode_set(mode="POSE")
	pose = armature.pose.bones
	def pose_bone(name, nif_matrix):
		pose[name].matrix = nif_matrix @ CORRECTION_INV
		bpy.context.view_layer.update()
	pose_bone("Turret", Matrix.Translation(turret_pivot) @ Matrix.Rotation(math.radians(35.0), 4, "Z"))
	bpy.context.view_layer.update()
	gun_world = pose["Turret"].matrix @ CORRECTION_INV.inverted() @ Matrix.Translation(gun_pivot - turret_pivot) \
		@ Matrix.Rotation(math.radians(-12.0), 4, "Y")
	pose_bone("Gun", gun_world)
	for bone_name in wheel_info:
		pose_bone(bone_name, Matrix.Translation(Vector(wheel_info[bone_name]["centre"])) @ Matrix.Rotation(math.radians(40.0), 4, "Y"))
	for belt, info in belts.items():
		side = belt[-1]
		count = info["links"]
		frames = [Matrix([info["frames"][i][r * 4:(r + 1) * 4] for r in range(4)]) for i in range(count)]
		for index in range(count):
			pose_bone(f"Trk{side}{index:02d}", interpolate(frames[index], frames[(index + 1) % count], 0.5))
	bpy.ops.object.mode_set(mode="OBJECT")
	ground_obj.hide_render = False
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	ground_obj.hide_render = True
	select_only([armature], armature)
	bpy.ops.object.mode_set(mode="POSE")
	bpy.ops.pose.select_all(action="SELECT")
	bpy.ops.pose.transforms_clear()
	bpy.ops.object.mode_set(mode="OBJECT")

	bound = add_bound(armature, minimum, maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	align_actor_skeleton(args.skeleton)

	armature.name = "pershing"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for obj in shapes:
		obj.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *shapes])
	flatten_body_nif(args.body)
	patch_texture_paths(args.body)

	report = {
		"scale": SCALE,
		"ground_offset": -ground * SCALE,
		"game_bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"hull_bounds": {"minimum": list(hull_min), "maximum": list(hull_max)},
		"dimensions": list(maximum - minimum),
		"turret_pivot": list(turret_pivot),
		"gun_pivot": list(gun_pivot),
		"muzzle": list(muzzle),
		"road_wheels": {"front": {side: list(road_front[side]) for side in road_front},
			"rear": {side: list(road_rear[side]) for side in road_rear}},
		"wheels": wheel_info,
		"belts": belts,
		"geometry": geometry,
		"render_triangles": sum(count_triangles(obj) for obj in shapes),
		"render_vertices": sum(len(obj.data.vertices) for obj in shapes),
		"support_hull": support,
		"support_hull_count": len(support),
	}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	summary = {key: value for key, value in report.items() if key not in ("belts", "wheels", "support_hull")}
	summary["belts"] = {belt: {k: v for k, v in info.items() if k != "frames"} for belt, info in belts.items()}
	print(json.dumps(summary, indent=2))


if __name__ == "__main__":
	main()
