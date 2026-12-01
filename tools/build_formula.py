"""Blender rig build for the 1950s Formula car exported from Unreal.

The Unreal project ships the car as a modular static set: one body, two front
steering knuckles, four suspension arms and one wheel mesh, positioned through
sockets on the body. The socket table below places every part, the parts are
turned to +X forward at FNV scale, the wheel bones and steering nodes are built
at the measured wheel centres, and the body, hulk and skeleton NIFs are exported
the way the hotrod replacement is. The report also carries the cockpit fit the
car driver pack needs: steering wheel component, grips, pedals and seat."""

import argparse
import json
import math
import os
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from build_old_rusty_car import (
	add_bound,
	add_hulk_collision,
	align_actor_skeleton,
	configure_material,
	configure_preview,
	count_triangles,
	create_armature,
	export_nif,
	flatten_body_nif,
	select_only,
	skin_mesh,
	world_bounds,
)
from build_hotrod_replacement import configure_glass, support_points


SCALE = 70.0
#unreal socket table in centimetres, the body's own frame, nose +Y and the left side +X,
#the fbx export negates Y so the nose sits on blender -Y
SOCKETS = {
	"knuckle_front": (66.096, 129.065, 40.864),
	"arm_front": (31.801, 129.065, 40.864),
	"arm_rear": (31.801, -133.337, 40.864),
}
#wheel centre offsets along the socket's outboard axis
WHEEL_OFFSET = {"front": 5.621, "rear": 39.916}
SOURCES = {
	"body": "SM_ClassicCar_FormulaOne01_Main.fbx",
	"wheel": "SM_ClassicCar_FormulaOne01_Wheel.fbx",
	"knuckle_L": "SM_ClassicCar_FormulaOne01_Wheel_TurnPivot_L.fbx",
	"knuckle_R": "SM_ClassicCar_FormulaOne01_Wheel_TurnPivot_R.fbx",
	"arm_FL": "SM_ClassicCar_FormulaOne01_WheelBase_Front_L.fbx",
	"arm_FR": "SM_ClassicCar_FormulaOne01_WheelBase_Front_R.fbx",
	"arm_RL": "SM_ClassicCar_FormulaOne01_WheelBase_Back_L.fbx",
	"arm_RR": "SM_ClassicCar_FormulaOne01_WheelBase_Back_R.fbx",
}
MATERIAL_SLOTS = {
	"MI_ClassicCar_FormulaOne01_Body": ("FormulaBody", "body"),
	"MI_ClassicCar_FormulaOne01_Interior": ("FormulaInterior", "interior"),
	"MI_ClassicCar_FormulaOne01_Glass": ("FormulaGlass", "glass"),
	"MI_ClassicCar_FormulaOne01_Wheels": ("Wheel", "wheels"),
}
CHAIR_ROOT_Z = 36.84960174560547
GRIP_ANGLE = math.radians(60.0)


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True, help="folder of exported FBX files")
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
	meshes = [obj for obj in created if obj.type == "MESH"]
	for obj in created:
		if obj.type != "MESH":
			bpy.data.objects.remove(obj, do_unlink=True)
	if len(meshes) != 1:
		raise RuntimeError(f"{os.path.basename(path)} holds {len(meshes)} meshes")
	obj = meshes[0]
	mesh = obj.data
	mesh.transform(obj.matrix_world)
	obj.matrix_world = Matrix.Identity(4)
	return obj


def centroid(obj):
	total = Vector((0.0, 0.0, 0.0))
	for vertex in obj.data.vertices:
		total += vertex.co
	return total / len(obj.data.vertices)


def duplicate(obj, name):
	copy = obj.copy()
	copy.data = obj.data.copy()
	copy.name = name
	copy.data.name = f"{name}_Mesh"
	bpy.context.scene.collection.objects.link(copy)
	return copy


def game_matrix(offset_x, offset_z):
	#blender -Y (nose) becomes game +X, blender +X (left) becomes game +Y, a pure rotation
	rotation = Matrix(((0.0, -1.0, 0.0, 0.0), (1.0, 0.0, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0), (0.0, 0.0, 0.0, 1.0)))
	return Matrix.Translation((offset_x, 0.0, offset_z)) @ Matrix.Diagonal((SCALE, SCALE, SCALE, 1.0)) @ rotation


def place(obj, position):
	obj.data.transform(Matrix.Translation(Vector(position)))


def assemble(input_dir):
	parts = {key: import_fbx(os.path.join(input_dir, name)) for key, name in SOURCES.items()}
	#a knuckle's arm reaches inboard, so the side its centroid points away from is its own
	left_sign = -1.0 if centroid(parts["knuckle_L"]).x > 0 else 1.0
	if (centroid(parts["knuckle_R"]).x > 0) == (centroid(parts["knuckle_L"]).x > 0):
		raise RuntimeError("both knuckles reach the same way")
	metres = {key: Vector((value[0], -value[1], value[2])) / 100.0 for key, value in SOCKETS.items()}
	placed = {}
	wheel_centres = {}
	for side, sign in (("L", left_sign), ("R", -left_sign)):
		knuckle = parts[f"knuckle_{side}"]
		socket = Vector((sign * metres["knuckle_front"].x, metres["knuckle_front"].y, metres["knuckle_front"].z))
		place(knuckle, socket)
		placed[f"knuckle_{side}"] = knuckle
		front_arm = parts[f"arm_F{side}"]
		place(front_arm, Vector((sign * metres["arm_front"].x, metres["arm_front"].y, metres["arm_front"].z)))
		placed[f"arm_F{side}"] = front_arm
		rear_socket = Vector((sign * metres["arm_rear"].x, metres["arm_rear"].y, metres["arm_rear"].z))
		rear_arm = parts[f"arm_R{side}"]
		place(rear_arm, rear_socket)
		placed[f"arm_R{side}"] = rear_arm
		wheel_centres[f"F{side}"] = socket + Vector((sign * WHEEL_OFFSET["front"] / 100.0, 0.0, 0.0))
		wheel_centres[f"R{side}"] = rear_socket + Vector((sign * WHEEL_OFFSET["rear"] / 100.0, 0.0, 0.0))
	wheel = parts.pop("wheel")
	for axle in ("F", "R"):
		for side, sign in (("L", left_sign), ("R", -left_sign)):
			copy = duplicate(wheel, f"wheel_{axle}{side}")
			if side == "R":
				copy.data.transform(Matrix.Rotation(math.pi, 4, "Z"))
			place(copy, wheel_centres[f"{axle}{side}"])
			placed[f"wheel_{axle}{side}"] = copy
	bpy.data.objects.remove(wheel, do_unlink=True)
	placed["body"] = parts["body"]
	return placed, wheel_centres, left_sign


def split_body(body, live_materials):
	select_only([body], body)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.select_all(action="SELECT")
	bpy.ops.mesh.separate(type="MATERIAL")
	bpy.ops.object.mode_set(mode="OBJECT")
	pieces = {}
	for obj in bpy.context.selected_objects:
		slots = [slot.material for slot in obj.material_slots if slot.material]
		used = {obj.data.polygons[0].material_index} if obj.data.polygons else set()
		material = obj.material_slots[next(iter(used))].material if used else slots[0]
		key = material.name.split(".")[0]
		if key not in MATERIAL_SLOTS:
			raise RuntimeError(f"unexpected body material {material.name}")
		name, live = MATERIAL_SLOTS[key]
		obj.name = name
		obj.data.name = f"{name}_Mesh"
		obj.data.materials.clear()
		obj.data.materials.append(live_materials[live])
		pieces[name] = obj
	if set(pieces) != {"FormulaBody", "FormulaInterior", "FormulaGlass"}:
		raise RuntimeError(f"body split into {sorted(pieces)}")
	return pieces


def finish_shape(obj, name, material):
	obj.name = name
	obj.data.name = f"{name}_Mesh"
	obj.data.materials.clear()
	obj.data.materials.append(material)
	#the lightmap channel and the baked vertex colours are unreal-only
	for layer in [layer for layer in obj.data.uv_layers if layer != obj.data.uv_layers[0]]:
		obj.data.uv_layers.remove(layer)
	for attribute in [a for a in obj.data.color_attributes]:
		obj.data.color_attributes.remove(attribute)
	select_only([obj], obj)
	triangulate = obj.modifiers.new("Triangulate", "TRIANGULATE")
	triangulate.keep_custom_normals = True
	bpy.ops.object.modifier_apply(modifier=triangulate.name)
	obj.nif_object.flags = 0x8000E


def width_at(obj, x, band=8.0):
	ys = [vertex.co.y for vertex in obj.data.vertices if abs(vertex.co.x - x) < band]
	return max(ys) - min(ys) if ys else 0.0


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
			island.append(vert.co.copy())
			for edge in vert.link_edges:
				other = edge.other_vert(vert)
				if other.index not in seen:
					seen.add(other.index)
					stack.append(other)
		result.append(island)
	bm.free()
	return result


def bounds(points):
	return (Vector(tuple(min(p[axis] for p in points) for axis in range(3))),
		Vector(tuple(max(p[axis] for p in points) for axis in range(3))))


def steering_wheel(interior):
	#a rim is a flat ring of a few hundred vertices, hand-sized, on the centreline above the seat
	best = None
	for island in components(interior):
		if not 60 <= len(island) <= 4000:
			continue
		minimum, maximum = bounds(island)
		extent = maximum - minimum
		if not (18.0 <= extent.y <= 40.0 and 14.0 <= extent.z <= 40.0 and extent.x <= 16.0):
			continue
		centre = (minimum + maximum) * 0.5
		if abs(centre.y) > 12.0 or centre.z < 35.0:
			continue
		score = abs(extent.y - extent.z) + abs(centre.y)
		if best is None or score < best[0]:
			best = (score, island, minimum, maximum)
	if best is None:
		raise RuntimeError("no steering wheel component found in the interior")
	_, island, minimum, maximum = best
	centre = sum(island, Vector()) / len(island)
	#the rim plane's normal is the smallest principal axis, then the in-plane up and side
	radial = [(p - centre) for p in island]
	covariance = np.cov(np.array([[v.x, v.y, v.z] for v in radial]).T)
	values, vectors = np.linalg.eigh(covariance)
	axis = Vector(vectors[:, int(np.argmin(values))]).normalized()
	if axis.x < 0:
		axis = -axis
	up = (Vector((0.0, 0.0, 1.0)) - axis * axis.z).normalized()
	#the axis points at the nose, so up x axis is the driver's left, game +Y
	side = up.cross(axis).normalized()
	radius = max(v.length for v in radial) * 0.95
	grips = {}
	for label, sign in (("L", 1.0), ("R", -1.0)):
		grips[label] = centre + up * (radius * math.cos(GRIP_ANGLE)) + side * (sign * radius * math.sin(GRIP_ANGLE))
	return {
		"vertices": len(island),
		"minimum": [round(v, 3) for v in minimum],
		"maximum": [round(v, 3) for v in maximum],
		"centre": [round(v, 3) for v in centre],
		"axis": [round(v, 4) for v in axis],
		"radius": round(radius, 3),
	}, grips


def cockpit_fit(interior, wheel):
	#the driver sits against the backrest with the pelvis just above the bottom of the
	#bucket, legs stretched to pedals level with the hips, the way a single seater seats him
	mesh = interior.data
	centre = Vector(wheel["centre"])
	pan = []
	backrest = []
	for polygon in mesh.polygons:
		point = polygon.center
		if abs(point.y) > 14.0 or point.z > centre.z:
			continue
		if polygon.normal.z > 0.7 and centre.x - 70.0 < point.x < centre.x - 5.0:
			pan.append(point.copy())
		elif polygon.normal.x > 0.6 and point.x < centre.x - 20.0:
			backrest.append(point.copy())
	if not pan:
		raise RuntimeError("no seat pan faces behind the steering wheel")
	lowest = min(p.z for p in pan)
	backrest = [p for p in backrest if lowest < p.z < lowest + 45.0]
	if not backrest:
		raise RuntimeError("no backrest faces behind the seat pan")
	backrest_x = sorted(p.x for p in backrest)[len(backrest) // 2]
	pelvis = Vector((backrest_x + 14.0, 0.0, lowest + 6.0))
	#the legs lie nearly straight, a closer or higher pedal folds the knees up through the cowl
	pedals = {label: Vector((centre.x + 31.0, sign * 6.0, pelvis.z - 3.0))
		for label, sign in (("L", 1.0), ("R", -1.0))}
	return {
		"seat_pan_z": round(lowest, 3),
		"backrest_x": round(backrest_x, 3),
		"pelvis": [round(v, 3) for v in pelvis],
		"seat": [round(v, 3) for v in (pelvis - Vector((0.0, 0.0, CHAIR_ROOT_Z)))],
		"pedals": {label: [round(v, 3) for v in point] for label, point in pedals.items()},
	}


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
			if name.startswith("formula_"):
				block.textures[index] = f"textures\\drivables\\{name.replace('.png', '.dds')}"
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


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

	live_materials = {}
	hulk_materials = {}
	for name in ("body", "interior", "wheels"):
		live_materials[name] = configure_material(f"formula_{name}",
			os.path.join(args.textures, f"formula_{name}_d.png"),
			os.path.join(args.textures, f"formula_{name}_n.png"))
		hulk_materials[name] = configure_material(f"formula_{name}_hulk",
			os.path.join(args.textures, f"formula_{name}_hulk_d.png"),
			os.path.join(args.textures, f"formula_{name}_n.png"))
	live_materials["glass"] = configure_material("formula_glass",
		os.path.join(args.textures, "formula_glass_d.png"),
		os.path.join(args.textures, "formula_body_n.png"))
	configure_glass(live_materials["glass"])
	for material in (*live_materials.values(), *hulk_materials.values()):
		material.use_backface_culling = False

	placed, wheel_centres, left_sign = assemble(args.input)
	wheel_names = {"FL": "WheelFL", "FR": "WheelFR", "RL": "WheelRL", "RR": "WheelRR"}
	#game side names follow geometry, blender +X turns into game +Y, the left side
	side_of = {"L": "L" if left_sign > 0 else "R", "R": "R" if left_sign > 0 else "L"}
	ground = min(v.co.z for key, obj in placed.items() if key.startswith("wheel_") for v in obj.data.vertices)
	mid_y = (wheel_centres["FL"].y + wheel_centres["RL"].y) * 0.5
	transform = game_matrix(mid_y * SCALE, -ground * SCALE)
	for obj in placed.values():
		obj.data.transform(transform)
	centres = {}
	for key, centre in wheel_centres.items():
		game_key = key[0] + side_of[key[1]]
		centres[wheel_names[game_key]] = transform @ centre

	pieces = split_body(placed.pop("body"), live_materials)
	shapes = []
	geometry = {}
	for name, obj in pieces.items():
		finish_shape(obj, name, obj.data.materials[0])
		shapes.append(obj)
	for key, obj in placed.items():
		kind, tag = key.split("_")
		game_tag = tag[0] + side_of[tag[1]] if kind != "knuckle" else "F" + side_of[tag]
		if kind == "wheel":
			finish_shape(obj, wheel_names[game_tag], live_materials["wheels"])
		elif kind == "knuckle":
			finish_shape(obj, f"FormulaKnuckle{game_tag}", live_materials["body"])
		else:
			finish_shape(obj, f"FormulaArm{game_tag}", live_materials["body"])
		shapes.append(obj)
	for obj in shapes:
		geometry[obj.name] = {"triangles": count_triangles(obj), "vertices": len(obj.data.vertices)}
	body = pieces["FormulaBody"]
	front_width = width_at(body, max(v.co.x for v in body.data.vertices) - 12.0)
	rear_width = width_at(body, min(v.co.x for v in body.data.vertices) + 12.0)

	radii = {}
	half_widths = {}
	for name in wheel_names.values():
		obj = next(shape for shape in shapes if shape.name == name)
		minimum, maximum = world_bounds([obj])
		radii[name] = max(maximum.x - minimum.x, maximum.z - minimum.z) * 0.5
		half_widths[name] = (maximum.y - minimum.y) * 0.5
		measured = (minimum + maximum) * 0.5
		#the wheel mesh origin is its mounting face on the socket, the rim centre sits outboard of it
		if (measured.y - centres[name].y) * centres[name].y <= 0 or abs(measured.x - centres[name].x) > 1.0:
			raise RuntimeError(f"{name} rim centre {list(measured)} is not outboard of its socket {list(centres[name])}")
		centres[name] = measured
	wheel_info, grips = steering_wheel(pieces["FormulaInterior"])
	#the windscreen stands ahead of the steering wheel, which proves the nose faces +X
	glass_x = sum((v.co.x for v in pieces["FormulaGlass"].data.vertices), 0.0) / len(pieces["FormulaGlass"].data.vertices)
	if glass_x <= wheel_info["centre"][0]:
		raise RuntimeError(f"windscreen at x {glass_x:.1f} sits behind the steering wheel at {wheel_info['centre'][0]:.1f}")
	fit = cockpit_fit(pieces["FormulaInterior"], wheel_info)

	minimum, maximum = world_bounds(shapes)
	hull = support_points(shapes)
	ground_obj = configure_preview(minimum, maximum, args.preview)
	scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 1.05
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 1.25
	scene.render.filepath = args.preview
	bpy.ops.render.render(write_still=True)
	for shape in shapes:
		if shape.name.startswith("Wheel") or shape.name.startswith("FormulaKnuckle"):
			key = shape.name[-2:]
			centre = centres[wheel_names[key]]
			steer = math.radians(18.0) if key[0] == "F" else 0.0
			spin = 0.0 if shape.name.startswith("FormulaKnuckle") else math.radians(24.0 if key.endswith("L") else -24.0)
			shape.matrix_world = (Matrix.Translation(centre) @ Matrix.Rotation(steer, 4, "Z")
				@ Matrix.Rotation(spin, 4, "Y") @ Matrix.Translation(-centre))
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	for shape in shapes:
		shape.matrix_world = Matrix.Identity(4)
	ground_obj.hide_render = True

	original_materials = {shape.name: shape.data.materials[0] for shape in shapes}
	for shape in shapes:
		if shape.name == "FormulaGlass":
			key = "body"
		elif shape.name == "FormulaInterior":
			key = "interior"
		elif shape.name.startswith("Wheel"):
			key = "wheels"
		else:
			key = "body"
		shape.data.materials[0] = hulk_materials[key]
	hulk_root = bpy.data.objects.new("FormulaHulk", None)
	scene.collection.objects.link(hulk_root)
	hulk_root.nif_object.nodetype = "BSFadeNode"
	hulk_root.nif_object.flags = 0x8000E
	hulk_root.nif_object.bsxflags = 130
	for shape in shapes:
		shape.parent = hulk_root
	collision = add_hulk_collision(hulk_root, minimum, maximum)
	export_nif(args.hulk, [hulk_root, *shapes, collision])
	patch_texture_paths(args.hulk)
	for shape in shapes:
		shape.parent = None
		shape.data.materials[0] = original_materials[shape.name]
	bpy.data.objects.remove(collision, do_unlink=True)
	bpy.data.objects.remove(hulk_root, do_unlink=True)

	armature = create_armature(centres)
	armature.name = "skeleton"
	armature.data.name = "formula_skeleton"
	for shape in shapes:
		if shape.name.startswith("Wheel"):
			bone = shape.name
		elif shape.name.startswith("FormulaKnuckle"):
			bone = "Steer" + shape.name[-2:]
		else:
			bone = "Body"
		skin_mesh(shape, armature, bone)
	bound = add_bound(armature, minimum, maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	align_actor_skeleton(args.skeleton)

	armature.name = "formula"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for shape in shapes:
		shape.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *shapes])
	flatten_body_nif(args.body)
	patch_texture_paths(args.body)

	report = {
		"scale": SCALE,
		"source_left_sign": left_sign,
		"game_bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"wheel_centres": {name: list(centre) for name, centre in centres.items()},
		"wheel_radii": radii,
		"wheel_half_widths": half_widths,
		"geometry": geometry,
		"render_triangles": sum(count_triangles(shape) for shape in shapes),
		"render_vertices": sum(len(shape.data.vertices) for shape in shapes),
		"support_hull": hull,
		"support_hull_count": len(hull),
		"steering_wheel": wheel_info,
		"wheel_grips": {label: [round(v, 3) for v in point] for label, point in grips.items()},
		"cockpit": fit,
		"body_widths": {"front": front_width, "rear": rear_width},
	}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
