import argparse
import json
import math
import os
import sys

import bmesh
import bpy
from bpy_extras.io_utils import axis_conversion
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from build_buggy_replacement import bake_world, nif_geometry_counts, support_points, triangulate
from build_old_rusty_car import (
	add_bound,
	add_hulk_collision,
	align_actor_skeleton,
	component_data,
	configure_preview,
	export_nif,
	flatten_body_nif,
	select_only,
	skin_mesh,
	world_bounds,
)


#the army truck is the flatbed's twin: same front axle, chassis and tyre shapes, one body shape
VEHICLES = {
	"truck_flatbed": {
		"front_chassis": "Object08:1",
		"front_tires": "Object08:3",
		"chassis": "TruckFlatbed:1",
		"rear_tires": "TruckFlatbed:3",
		"bodies": (("TruckFlatbed:0", "Body_CabBed"), ("TruckFlatbed:4", "Body_Flatbed")),
		"axles": {"R": 139.4, "R2": 248.3},
		"form": "0014128B",
		"model": "vehicles\\TruckFlatbed.NIF",
		"sha256": "062070c268352b5d961d38f52a6e38e146c4cbae4a3ec979cccfc990cff67a53",
		"triangles": 8523,
	},
	"truck_army": {
		"front_chassis": "Object08:1",
		"front_tires": "Object08:3",
		"chassis": "TruckArmy01:1",
		"rear_tires": "TruckArmy01:3",
		"bodies": (("TruckArmy01:0", "Body_CabBed"),),
		"axles": {"R": 139.4, "R2": 248.3},
		"form": "0017221B",
		"model": "vehicles\\truckarmy02Static.nif",
		"sha256": "56b30393cdf3b48ac7c9eea0d34f592747705f06c38ceb3ebcf78e103cb6fcee",
		"triangles": 9171,
	},
	#the fire engine keeps the family front axle and a chassis cut down to one rear axle at the
	#flatbed's second position, its own cab and body, and a ladder rack along the left side
	"truck_fire": {
		"front_chassis": "front_tires:1",
		"front_tires": "front_tires:3",
		"chassis": "NV_FireTruck:1",
		"rear_tires": "NV_FireTruck:3",
		"bodies": (("NV_FireTruck:0", "Body_CabBed"), ("NV_FireTruck:2", "Body_Ladder")),
		"axles": {"R": 248.3},
		"form": "0014EB51",
		"model": "vehicles\\NV_FireTruck.nif",
		"sha256": "685677a8e246fb52f410f9b15de5b18c9ad39ab0a30e843a0772310463431cc1",
		"triangles": 10346,
	},
}


def wheel_names(spec):
	return ("WheelFL", "WheelFR", *(f"Wheel{axle}{side}" for axle in spec["axles"] for side in "LR"))


def wheel_pairs(spec):
	return (("WheelFL", "WheelFR"), *((f"Wheel{axle}L", f"Wheel{axle}R") for axle in spec["axles"]))
WHEELS = ("WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R")
WHEEL_PAIRS = (("WheelFL", "WheelFR"), ("WheelRL", "WheelRR"), ("WheelR2L", "WheelR2R"))
TIRE_DONOR_MODEL = "clutter\\junk\\Tire04.nif"
TIRE_DONOR_SHA256 = "e4f8d7afa54dcb9718cb4377f710ccfd94373488c632f5d4f822b49c282c2fcc"
CANONICAL_TEXTURES = {
	"autochassis01.dds": "textures\\vehicles\\AutoChassis01.dds",
	"autochassis01_n.dds": "textures\\vehicles\\AutoChassis01_n.dds",
	"tires01.dds": "textures\\clutter\\junk\\Tires01.dds",
	"tires01_n.dds": "textures\\clutter\\junk\\Tires01_n.dds",
	"car05.dds": "textures\\vehicles\\car05.dds",
	"truckarmy01.dds": "textures\\vehicles\\TruckArmy01.dds",
	"nv_firetruck01.dds": "textures\\vehicles\\NV_FireTruck01.dds",
	"nv_firetruck01_n.dds": "textures\\vehicles\\NV_FireTruck01_n.dds",
	"car03.dds": "textures\\vehicles\\Car03.dds",
	"car03_n.dds": "textures\\vehicles\\Car03_n.dds",
	"truckarmy01_n.dds": "textures\\vehicles\\TruckArmy01_n.dds",
	"nv_flat-bed-truck01.dds": "textures\\vehicles\\NV_Flat-bed-Truck01.dds",
	"nv_flat-bed-truck01_n.dds": "textures\\vehicles\\NV_Flat-bed-Truck01_n.dds",
}


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--vehicle", default="truck_flatbed", choices=tuple(VEHICLES))
	parser.add_argument("--input", required=True)
	parser.add_argument("--tire", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--controls-preview", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(values)


def subset_mesh(source, selected, name):
	obj = source.copy()
	obj.data = source.data.copy()
	bpy.context.scene.collection.objects.link(obj)
	mesh = bmesh.new()
	mesh.from_mesh(obj.data)
	mesh.verts.ensure_lookup_table()
	bmesh.ops.delete(mesh, geom=[vertex for vertex in mesh.verts if vertex.index not in selected], context="VERTS")
	mesh.to_mesh(obj.data)
	mesh.free()
	obj.name = name
	obj.data.name = f"{name}_Mesh"
	obj.nif_object.flags = 0x8000E
	return obj


def front_bone(component):
	return "WheelFL" if component["centre"].y < 0 else "WheelFR"


def rear_bone(component, axles):
	centre = component["centre"]
	axle = min(axles, key=lambda name: abs(centre.x - axles[name]))
	side = "L" if centre.y < 0 else "R"
	return f"Wheel{axle}{side}"


def split_source(source, classifier, stem):
	groups = {}
	for component in component_data(source):
		bone = classifier(component)
		groups.setdefault(bone, set()).update(component["vertices"])
	if not groups or sum(len(vertices) for vertices in groups.values()) != len(source.data.vertices):
		raise RuntimeError(f"{source.name} component classification is incomplete")
	result = []
	for bone, vertices in sorted(groups.items()):
		name = f"{bone}_{stem}" if bone != "Body" else f"Body_{stem}"
		result.append((subset_mesh(source, vertices, name), bone))
	bpy.data.objects.remove(source, do_unlink=True)
	return result


def chassis_bone(component, axles):
	centre = component["centre"]
	wheel = abs(centre.y) >= 64.0 and min(abs(centre.x - x) for x in axles.values()) <= 35.0
	return rear_bone(component, axles) if wheel else "Body"


def solid_preview_images():
	colours = {
		"car05.dds": (0.19, 0.21, 0.13, 1.0),
		"truckarmy01.dds": (0.21, 0.23, 0.13, 1.0),
		"nv_firetruck01.dds": (0.45, 0.08, 0.06, 1.0),
		"car03.dds": (0.3, 0.3, 0.3, 1.0),
		"autochassis01.dds": (0.16, 0.12, 0.08, 1.0),
		"tires01.dds": (0.025, 0.022, 0.018, 1.0),
		"nv_flat-bed-truck01.dds": (0.23, 0.22, 0.14, 1.0),
	}
	for material in bpy.data.materials:
		if not material.use_nodes:
			continue
		for node in material.node_tree.nodes:
			image = getattr(node, "image", None)
			if image is None:
				continue
			path = image.filepath.replace("/", "\\")
			name = os.path.basename(path.replace("\\", "/")).lower()
			colour = (0.5, 0.5, 1.0, 1.0) if name.endswith("_n.dds") else colours.get(name, (0.2, 0.18, 0.12, 1.0))
			preview = bpy.data.images.new(f"{name}_preview", width=4, height=4)
			preview.generated_color = colour
			preview.filepath = CANONICAL_TEXTURES.get(name, path)
			node.image = preview


def apply_preview_materials(shapes, shape_bones):
	materials = {}
	for name, colour in (
		("TruckBodyPreview", (0.25, 0.23, 0.14, 1.0)),
		("TruckChassisPreview", (0.12, 0.08, 0.045, 1.0)),
		("TruckTirePreview", (0.025, 0.022, 0.018, 1.0)),
	):
		material = bpy.data.materials.new(name)
		material.diffuse_color = colour
		material.use_nodes = True
		material.node_tree.nodes["Principled BSDF"].inputs["Base Color"].default_value = colour
		material.node_tree.nodes["Principled BSDF"].inputs["Roughness"].default_value = 0.82
		materials[name] = material
	originals = {}
	for shape in shapes:
		originals[shape.name] = list(shape.data.materials)
		shape.data.materials.clear()
		if shape_bones[shape.name] == "Body":
			material = materials["TruckBodyPreview"]
		elif shape.name.endswith("_Tire"):
			material = materials["TruckTirePreview"]
		else:
			material = materials["TruckChassisPreview"]
		shape.data.materials.append(material)
	return originals


def restore_materials(shapes, originals):
	for shape in shapes:
		shape.data.materials.clear()
		for material in originals[shape.name]:
			shape.data.materials.append(material)


def patch_texture_paths(filepath):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses

	used = set()
	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	for block in [item for root in data.roots for item in root.tree(unique=True)]:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			name = os.path.basename(str(texture).replace("\\", "/")).lower()
			if name in CANONICAL_TEXTURES:
				block.textures[index] = CANONICAL_TEXTURES[name]
			if str(block.textures[index]):
				used.add(str(block.textures[index]))
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)
	return used


def create_truck_armature(centres, vehicle="truck_flatbed", wheels=WHEELS):
	armature_data = bpy.data.armatures.new(f"{vehicle}_skeleton")
	armature = bpy.data.objects.new("skeleton", armature_data)
	bpy.context.scene.collection.objects.link(armature)
	armature.show_in_front = True
	armature.nif_object.nodetype = "BSFadeNode"
	armature.nif_object.flags = 0x8000E
	armature.nif_object.bsxflags = 16
	armature_data.nif_armature.axis_forward = "X"
	armature_data.nif_armature.axis_up = "Y"
	armature_data.nif_armature.skeleton_id = 0

	correction_inv = axis_conversion(from_forward="X", from_up="Y").to_4x4().inverted()
	identity = Matrix.Identity(4)
	bones = [
		("Bip01", None, Matrix.Rotation(math.radians(-90.0), 4, "Z")),
		("Base", "Bip01", identity),
		("RotControl", "Base", identity),
		("Body", "RotControl", identity),
		("SteerFL", "RotControl", Matrix.Translation(centres["WheelFL"])),
		("WheelFL", "SteerFL", Matrix.Translation(centres["WheelFL"])),
		("SteerFR", "RotControl", Matrix.Translation(centres["WheelFR"])),
		("WheelFR", "SteerFR", Matrix.Translation(centres["WheelFR"])),
		*((bone, "RotControl", Matrix.Translation(centres[bone])) for bone in wheels if bone not in ("WheelFL", "WheelFR")),
	]
	select_only([armature], armature)
	bpy.ops.object.mode_set(mode="EDIT")
	created = {}
	for name, parent_name, nif_matrix in bones:
		bone = armature_data.edit_bones.new(name)
		bone.tail = Vector((0.0, 0.0, 10.0))
		bone.matrix = nif_matrix @ correction_inv
		bone.length = 10.0
		if parent_name:
			bone.parent = created[parent_name]
			bone.use_connect = False
		created[name] = bone
	bpy.ops.object.mode_set(mode="OBJECT")
	return armature


def import_tire_donor(input_path):
	source_triangles, source_vertices = nif_geometry_counts(input_path)
	before = set(bpy.context.scene.objects)
	result = bpy.ops.import_scene.nif(filepath=input_path, scale_correction=1.0, override_scene_info=False)
	if "FINISHED" not in result:
		raise RuntimeError(f"Tire04 NIF import failed: {result}")
	added = set(bpy.context.scene.objects) - before
	candidates = [obj for obj in added if obj.type == "MESH" and obj.name.startswith("Tire04:0")
		and obj.rigid_body is None]
	if len(candidates) != 1:
		raise RuntimeError(f"Tire04 render geometry is {[obj.name for obj in candidates]}")
	donor = candidates[0]
	bake_world(donor)
	triangulate(donor)
	for obj in added:
		if obj != donor:
			bpy.data.objects.remove(obj, do_unlink=True)
	minimum, maximum = world_bounds([donor])
	centre = (minimum + maximum) * 0.5
	dimensions = maximum - minimum
	donor.data.transform(Matrix.Translation(-centre))
	donor.data.calc_loop_triangles()
	return donor, {
		"model": TIRE_DONOR_MODEL,
		"sha256": TIRE_DONOR_SHA256,
		"dimensions": list(dimensions),
		"source_vertices": source_vertices,
		"source_triangles": source_triangles,
		"vertices": len(donor.data.vertices),
		"triangles": len(donor.data.loop_triangles),
	}


def paired_wheel_centres(raw_centres, radius, pairs=WHEEL_PAIRS):
	centres = {}
	for left, right in pairs:
		x = (raw_centres[left].x + raw_centres[right].x) * 0.5
		half_track = (abs(raw_centres[left].y) + abs(raw_centres[right].y)) * 0.5
		left_y = half_track if raw_centres[left].y > 0 else -half_track
		centres[left] = Vector((x, left_y, radius))
		centres[right] = Vector((x, -left_y, radius))
	return centres


def prepare_meshes(input_path, tire_path, spec):
	result = bpy.ops.import_scene.nif(filepath=input_path, scale_correction=1.0, override_scene_info=True)
	if "FINISHED" not in result:
		raise RuntimeError(f"NIF import failed: {result}")
	source_shapes = (spec["front_chassis"], spec["front_tires"], spec["chassis"], spec["rear_tires"],
		*(name for name, _ in spec["bodies"]))
	missing = [name for name in source_shapes if bpy.data.objects.get(name) is None]
	if missing:
		raise RuntimeError(f"source shapes are missing: {missing}")
	sources = {name: bpy.data.objects[name] for name in source_shapes}
	for source in sources.values():
		bake_world(source)
		triangulate(source)

	rows = []
	rows.extend(split_source(sources[spec["front_chassis"]], front_bone, "Chassis"))
	axles = spec["axles"]
	rows.extend(split_source(sources[spec["chassis"]], lambda component: chassis_bone(component, axles), "Chassis"))
	old_tires = []
	old_tires.extend(split_source(sources[spec["front_tires"]], front_bone, "Tire"))
	old_tires.extend(split_source(sources[spec["rear_tires"]], lambda component: rear_bone(component, axles), "Tire"))
	for source_name, body_name in spec["bodies"]:
		rows.append((sources[source_name], "Body"))
		sources[source_name].name = body_name

	ground = min(vertex.co.z for obj, bone in rows + old_tires for vertex in obj.data.vertices)
	transform = Matrix.Translation((0.0, 0.0, -ground)) @ Matrix.Rotation(math.pi, 4, "Z")
	for obj, bone in rows + old_tires:
		obj.data.transform(transform)
		obj.parent = None
		obj.matrix_world = Matrix.Identity(4)
		obj.nif_object.flags = 0x8000E

	wheels = wheel_names(spec)
	hardware = {bone: obj for obj, bone in rows if bone in wheels}
	old_tire_objects = {bone: obj for obj, bone in old_tires}
	if set(hardware) != set(wheels) or set(old_tire_objects) != set(wheels):
		raise RuntimeError("truck wheel component split is incomplete")
	raw_hub_centres = {}
	source_tires = {}
	source_radii = []
	for bone in wheels:
		minimum, maximum = world_bounds([hardware[bone]])
		raw_hub_centres[bone] = (minimum + maximum) * 0.5
		tire_minimum, tire_maximum = world_bounds([old_tire_objects[bone]])
		source_tires[bone] = {
			"centre": list((tire_minimum + tire_maximum) * 0.5),
			"dimensions": list(tire_maximum - tire_minimum),
			"hub_centre": list(raw_hub_centres[bone]),
		}
		source_radii.append((tire_maximum.z - tire_minimum.z) * 0.5)
	source_radii.sort()
	middle = len(source_radii) // 2
	target_radius = (source_radii[middle - 1] + source_radii[middle]) * 0.5
	centres = paired_wheel_centres(raw_hub_centres, target_radius, wheel_pairs(spec))
	for bone in wheels:
		hardware[bone].data.transform(Matrix.Translation(centres[bone] - raw_hub_centres[bone]))
	for bone in ("WheelFL", "WheelFR"):
		centre = centres[bone]
		correction = Matrix.Translation(centre) @ Matrix.Rotation(math.radians(-20.0), 4, "Z") @ Matrix.Translation(-centre)
		hardware[bone].data.transform(correction)
	for obj in old_tire_objects.values():
		bpy.data.objects.remove(obj, do_unlink=True)

	donor, donor_report = import_tire_donor(tire_path)
	donor_minimum, donor_maximum = world_bounds([donor])
	donor_radius = max(donor_maximum.x - donor_minimum.x,
		donor_maximum.y - donor_minimum.y) * 0.5
	tire_scale = target_radius / donor_radius
	donor.data.transform(Matrix.Rotation(math.radians(90.0), 4, "X") @ Matrix.Scale(tire_scale, 4))
	for bone in wheels:
		obj = donor.copy()
		obj.data = donor.data.copy()
		bpy.context.scene.collection.objects.link(obj)
		obj.name = f"{bone}_Tire"
		obj.data.name = f"{bone}_Tire_Mesh"
		obj.data.transform(Matrix.Translation(centres[bone]))
		obj.nif_object.flags = 0x8000E
		rows.append((obj, bone))
	bpy.data.objects.remove(donor, do_unlink=True)
	donor_report["scale"] = tire_scale
	donor_report["target_radius"] = target_radius

	radii = {}
	half_widths = {}
	tire_centres = {}
	tire_dimensions = {}
	for bone in wheels:
		shapes = [obj for obj, assigned in rows if assigned == bone]
		minimum, maximum = world_bounds(shapes)
		centres[bone] = (minimum + maximum) * 0.5
		tire = next(obj for obj in shapes if obj.name.endswith("_Tire"))
		tire_minimum, tire_maximum = world_bounds([tire])
		tire_centres[bone] = (tire_minimum + tire_maximum) * 0.5
		tire_dimensions[bone] = tire_maximum - tire_minimum
		radii[bone] = max(tire_maximum.x - tire_minimum.x,
			tire_maximum.z - tire_minimum.z) * 0.5
		half_widths[bone] = (tire_maximum.y - tire_minimum.y) * 0.5
	return rows, centres, tire_centres, tire_dimensions, radii, half_widths, ground, \
		source_tires, donor_report


def render_controls(shapes, bones, centres, filepath):
	for shape in shapes:
		bone = bones[shape.name]
		if not bone.startswith("Wheel"):
			continue
		centre = centres[bone]
		steer = math.radians(16.0) if bone in ("WheelFL", "WheelFR") else 0.0
		spin = math.radians(24.0 if bone.endswith("L") else -24.0)
		shape.matrix_world = Matrix.Translation(centre) @ Matrix.Rotation(steer, 4, "Z") @ Matrix.Rotation(spin, 4, "Y") @ Matrix.Translation(-centre)
	bpy.context.scene.render.filepath = filepath
	bpy.ops.render.render(write_still=True)
	for shape in shapes:
		shape.matrix_world = Matrix.Identity(4)


def main():
	args = parse_args()
	for path in (args.blend, args.skeleton, args.body, args.hulk, args.preview, args.controls_preview, args.report):
		os.makedirs(os.path.dirname(path), exist_ok=True)
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0

	spec = VEHICLES[args.vehicle]
	source_triangles, _ = nif_geometry_counts(args.input)
	rows, centres, tire_centres, tire_dimensions, radii, half_widths, source_ground, \
		source_tires, donor_report = prepare_meshes(args.input, args.tire, spec)
	shapes = [obj for obj, bone in rows]
	shape_bones = {obj.name: bone for obj, bone in rows}
	solid_preview_images()
	minimum, maximum = world_bounds(shapes)
	hull = support_points(shapes)

	preview_materials = apply_preview_materials(shapes, shape_bones)
	ground = configure_preview(minimum, maximum, args.preview)
	scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 0.70
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.9
	scene.render.filepath = args.preview
	bpy.ops.render.render(write_still=True)
	render_controls(shapes, shape_bones, centres, args.controls_preview)
	ground.hide_render = True
	restore_materials(shapes, preview_materials)
	hulk_root = bpy.data.objects.new(f"{args.vehicle}_hulk", None)
	scene.collection.objects.link(hulk_root)
	hulk_root.nif_object.nodetype = "BSFadeNode"
	hulk_root.nif_object.flags = 0x8000E
	hulk_root.nif_object.bsxflags = 130
	for shape in shapes:
		shape.parent = hulk_root
	hulk_collision = add_hulk_collision(hulk_root, minimum, maximum)
	export_nif(args.hulk, [hulk_root, *shapes, hulk_collision])
	textures = patch_texture_paths(args.hulk)
	for shape in shapes:
		shape.parent = None
	bpy.data.objects.remove(hulk_collision, do_unlink=True)
	bpy.data.objects.remove(hulk_root, do_unlink=True)

	armature = create_truck_armature(centres, args.vehicle, wheel_names(spec))
	for shape in shapes:
		skin_mesh(shape, armature, shape_bones[shape.name])
	bound = add_bound(armature, minimum, maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	align_actor_skeleton(args.skeleton)

	armature.name = args.vehicle
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for shape in shapes:
		shape.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *shapes])
	flatten_body_nif(args.body)
	textures |= patch_texture_paths(args.body)
	render_triangles, render_vertices = nif_geometry_counts(args.body)

	report = {
		"vehicle": args.vehicle,
		"source_form": spec["form"],
		"source_model": spec["model"],
		"source_sha256": spec["sha256"],
		"source_triangles": spec["triangles"] or source_triangles,
		"source_ground": source_ground,
		"source_tires": source_tires,
		"tire_donor": donor_report,
		"game_bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"wheel_centres": {name: list(value) for name, value in centres.items()},
		"wheel_tire_centres": {name: list(value) for name, value in tire_centres.items()},
		"wheel_tire_dimensions": {name: list(value) for name, value in tire_dimensions.items()},
		"wheel_radii": radii,
		"wheel_half_widths": half_widths,
		"rear_bogie_centre": sum(centres[bone].x for bone in wheel_names(spec) if bone.endswith("L") and bone != "WheelFL")
			/ max(1, len(spec["axles"])),
		"render_triangles": render_triangles,
		"render_vertices": render_vertices,
		"geometry_bones": shape_bones,
		"support_hull": hull,
		"support_hull_count": len(hull),
		"textures": sorted(textures),
	}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
