import argparse
import json
import math
import os
import sys

import bmesh
import bpy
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


SCALE_XZ = 52.74
SCALE_Y = 65.0
ORIGIN_X = 6.3
BODY_TARGETS = {
	"hotrod_primary": 9000,
	"hotrod_secondary": 16000,
}
WHEELS = {
	"hotrod_front_wheel_L": "WheelFL",
	"hotrod_front_wheel_R": "WheelFR",
	"hotrod_rear_wheel_L": "WheelRL",
	"hotrod_rear_wheel_R": "WheelRR",
}
SHAPE_NAMES = {
	"hotrod_primary": "HotrodPrimary",
	"hotrod_secondary": "HotrodSecondary",
	**WHEELS,
}
CABIN_PAN_MIN = (-96.0, -42.0, 46.0)
CABIN_PAN_MAX = (25.0, 42.0, 58.0)


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--blend", required=True)
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--preview", required=True)
	parser.add_argument("--controls-preview", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(values)


def object_bounds(obj):
	points = [obj.matrix_world @ vertex.co for vertex in obj.data.vertices]
	minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
	maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
	return minimum, maximum


def configure_glass(material):
	material.nif_alpha.use_alpha = True
	material.nif_alpha.enable_blending = True
	material.nif_alpha.enable_testing = False
	nodes = material.node_tree.nodes
	diffuse = nodes.get("Diffuse")
	shader = next((node for node in nodes if node.type == "BSDF_PRINCIPLED"), None)
	if diffuse and shader:
		material.node_tree.links.new(diffuse.outputs["Alpha"], shader.inputs["Alpha"])
	if hasattr(material, "surface_render_method"):
		material.surface_render_method = "DITHERED"


def clean_source(input_path):
	bpy.ops.wm.fbx_import(filepath=input_path)
	meshes = {obj.name: obj for obj in bpy.context.scene.objects if obj.type == "MESH"}
	if set(meshes) != set(SHAPE_NAMES):
		raise RuntimeError(f"source meshes are {sorted(meshes)}")
	for obj in tuple(bpy.context.scene.objects):
		if obj.type != "MESH":
			bpy.data.objects.remove(obj, do_unlink=True)
	for obj in meshes.values():
		mesh = obj.data.copy()
		mesh.transform(obj.matrix_world)
		#mirrored fbx wheels need their face winding reversed when the transform is baked
		if obj.matrix_world.determinant() < 0.0:
			mesh.flip_normals()
		obj.data = mesh
		obj.matrix_world = Matrix.Identity(4)
	return meshes


def optimize(obj, target):
	before = count_triangles(obj)
	if before <= target:
		return before, before
	select_only([obj], obj)
	modifier = obj.modifiers.new("FNV optimization", "DECIMATE")
	modifier.ratio = target / before
	modifier.use_collapse_triangulate = True
	bpy.ops.object.modifier_apply(modifier=modifier.name)
	return before, count_triangles(obj)


def split_windshield(obj):
	mesh = obj.data
	uv_layer = mesh.uv_layers.active
	if uv_layer is None:
		raise RuntimeError("hotrod secondary has no UV layer")
	selected = []
	for polygon in mesh.polygons:
		centre = sum((mesh.vertices[index].co for index in polygon.vertices), Vector()) \
			/ len(polygon.vertices)
		uv = sum((uv_layer.data[index].uv for index in polygon.loop_indices), Vector((0, 0))) \
			/ len(polygon.loop_indices)
		if 20.0 < centre.x < 60.0 and abs(centre.y) < 45.0 \
				and 70.0 < centre.z < 115.0 \
				and 0.13 < uv.x < 0.24 and 0.48 < uv.y < 0.77:
			selected.append(polygon)
	if len(selected) != 26:
		raise RuntimeError(f"hotrod windshield matched {len(selected)} triangles, expected 26")
	selected_indices = [polygon.index for polygon in selected]
	select_only([obj], obj)
	bpy.context.tool_settings.mesh_select_mode = (False, False, True)
	before = set(bpy.data.objects)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.select_all(action="DESELECT")
	edit_mesh = bmesh.from_edit_mesh(mesh)
	edit_mesh.faces.ensure_lookup_table()
	for index in selected_indices:
		edit_mesh.faces[index].select = True
	bmesh.update_edit_mesh(mesh, loop_triangles=False, destructive=False)
	bpy.ops.mesh.separate(type="SELECTED")
	bpy.ops.object.mode_set(mode="OBJECT")
	created = [candidate for candidate in bpy.data.objects if candidate not in before]
	if len(created) != 1:
		raise RuntimeError(f"hotrod windshield split created {len(created)} objects")
	glass = created[0]
	glass.name = "HotrodGlass"
	glass.data.name = "HotrodGlass_Mesh"
	glass.nif_object.flags = 0x8000E
	if count_triangles(glass) != 26 or len(glass.data.vertices) != 16:
		raise RuntimeError(
			f"hotrod glass is {len(glass.data.vertices)}v/{count_triangles(glass)}t")
	return glass


def raise_fenders(obj, centres, radii, lift=4.0):
	#fenders are separate islands hugging the tyres, lift them for suspension clearance,
	#matched by an outboard one-sided span reaching above the tyre, brake plates and the
	#exhaust run fail the height or side tests
	bm = bmesh.new()
	bm.from_mesh(obj.data)
	seen = set()
	lifted = 0
	for seed in bm.verts:
		if seed.index in seen:
			continue
		stack = [seed]
		seen.add(seed.index)
		island = []
		while stack:
			vert = stack.pop()
			island.append(vert)
			for edge in vert.link_edges:
				other = edge.other_vert(vert)
				if other.index not in seen:
					seen.add(other.index)
					stack.append(other)
		ys = [vert.co.y for vert in island]
		if min(ys) * max(ys) < 0.0 or min(abs(y) for y in ys) < 40.0:
			continue
		xs = [vert.co.x for vert in island]
		top = max(vert.co.z for vert in island)
		side = 1.0 if ys[0] > 0.0 else -1.0
		for bone, centre in centres.items():
			radius = radii[bone]
			if centre.y * side < 0.0:
				continue
			if max(xs) < centre.x - radius or min(xs) > centre.x + radius:
				continue
			if top < centre.z + radius * 0.8:
				continue
			for vert in island:
				vert.co.z += lift
			lifted += 1
			break
	if lifted != 4:
		raise RuntimeError(f"expected 4 fender islands, lifted {lifted}")
	bm.to_mesh(obj.data)
	bm.free()


def prepare_meshes(input_path, live_materials):
	objects = clean_source(input_path)
	ground = min(vertex.co.z for obj in objects.values() for vertex in obj.data.vertices)
	transform = (
		Matrix.Translation((ORIGIN_X, 0.0, -ground * SCALE_XZ))
		@ Matrix.Diagonal((-SCALE_XZ, -SCALE_Y, SCALE_XZ, 1.0))
	)
	report = {}
	for source_name, obj in objects.items():
		source_triangles = count_triangles(obj)
		obj.data.transform(transform)
		obj.data.materials.clear()
		material_name = source_name.removeprefix("hotrod_").split("_wheel")[0]
		if source_name in WHEELS:
			material_name = "wheels"
		obj.data.materials.append(live_materials[material_name])
		before, after = optimize(obj, BODY_TARGETS.get(source_name, source_triangles))
		select_only([obj], obj)
		triangulate = obj.modifiers.new("Triangulate", "TRIANGULATE")
		triangulate.keep_custom_normals = True
		bpy.ops.object.modifier_apply(modifier=triangulate.name)
		obj.name = SHAPE_NAMES[source_name]
		obj.data.name = f"{obj.name}_Mesh"
		obj.nif_object.flags = 0x8000E
		report[obj.name] = {
			"source_triangles": source_triangles,
			"triangles_before": before,
			"triangles_after": after,
			"vertices_after": len(obj.data.vertices),
		}

	centres = {}
	radii = {}
	half_widths = {}
	for source_name, bone_name in WHEELS.items():
		obj = objects[source_name]
		minimum, maximum = object_bounds(obj)
		centres[bone_name] = (minimum + maximum) * 0.5
		radii[bone_name] = max(maximum.x - minimum.x, maximum.z - minimum.z) * 0.5
		half_widths[bone_name] = (maximum.y - minimum.y) * 0.5
	raise_fenders(objects["hotrod_primary"], centres, radii)
	glass = split_windshield(objects["hotrod_secondary"])
	glass.data.materials.clear()
	glass.data.materials.append(live_materials["glass"])
	objects["hotrod_glass"] = glass
	report["HotrodSecondary"]["triangles_after"] = count_triangles(
		objects["hotrod_secondary"])
	report["HotrodSecondary"]["vertices_after"] = len(
		objects["hotrod_secondary"].data.vertices)
	report["HotrodGlass"] = {
		"source_triangles": 26,
		"triangles_before": 26,
		"triangles_after": count_triangles(glass),
		"vertices_after": len(glass.data.vertices),
	}
	return [objects[name] for name in sorted(objects)], centres, radii, half_widths, ground, report


def add_cabin_pan(material):
	minimum = Vector(CABIN_PAN_MIN)
	maximum = Vector(CABIN_PAN_MAX)
	vertices = (
		(minimum.x, minimum.y, minimum.z),
		(maximum.x, minimum.y, minimum.z),
		(maximum.x, maximum.y, minimum.z),
		(minimum.x, maximum.y, minimum.z),
		(minimum.x, minimum.y, maximum.z),
		(maximum.x, minimum.y, maximum.z),
		(maximum.x, maximum.y, maximum.z),
		(minimum.x, maximum.y, maximum.z),
	)
	faces = (
		(0, 1, 2), (0, 2, 3),
		(0, 4, 5), (0, 5, 1),
		(1, 5, 6), (1, 6, 2),
		(2, 6, 7), (2, 7, 3),
		(3, 7, 4), (3, 4, 0),
	)
	mesh = bpy.data.meshes.new("HotrodCabinPan_Mesh")
	mesh.from_pydata(vertices, [], faces)
	mesh.materials.append(material)
	uv_layer = mesh.uv_layers.new(name="UVMap")
	for polygon in mesh.polygons:
		for loop_index in polygon.loop_indices:
			vertex = mesh.vertices[mesh.loops[loop_index].vertex_index].co
			if abs(polygon.normal.z) > 0.5:
				u = (vertex.x - minimum.x) / (maximum.x - minimum.x)
				v = (vertex.y - minimum.y) / (maximum.y - minimum.y)
			elif abs(polygon.normal.x) > 0.5:
				u = (vertex.y - minimum.y) / (maximum.y - minimum.y)
				v = (vertex.z - minimum.z) / (maximum.z - minimum.z)
			else:
				u = (vertex.x - minimum.x) / (maximum.x - minimum.x)
				v = (vertex.z - minimum.z) / (maximum.z - minimum.z)
			uv_layer.data[loop_index].uv = (u, v)
	obj = bpy.data.objects.new("HotrodCabinPan", mesh)
	bpy.context.scene.collection.objects.link(obj)
	obj.nif_object.flags = 0x8000E
	return obj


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
			if name.startswith("hotrod_"):
				block.textures[index] = f"textures\\drivables\\{name.replace('.png', '.dds')}"
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def support_points(objects):
	points = sorted(
		(obj.matrix_world @ vertex.co for obj in objects for vertex in obj.data.vertices),
		key=lambda point: (point.x, point.y, point.z),
	)
	directions = [
		Vector((1, 0, 0)), Vector((0, 1, 0)), Vector((0, 0, 1)),
		Vector((-1, 0, 0)), Vector((0, -1, 0)), Vector((0, 0, -1)),
	]
	count = 28
	golden = math.pi * (3.0 - math.sqrt(5.0))
	for index in range(count):
		z = 1.0 - 2.0 * (index + 0.5) / count
		radius = math.sqrt(max(0.0, 1.0 - z * z))
		directions.append(Vector((radius * math.cos(index * golden), radius * math.sin(index * golden), z)))
	chosen = {}
	for direction in directions:
		for point in (min(points, key=lambda value: value.dot(direction)),
				max(points, key=lambda value: value.dot(direction))):
			key = tuple(round(value, 2) for value in point)
			chosen[key] = point
	return [list(chosen[key]) for key in sorted(chosen)]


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

	texture_dir = args.textures
	live_materials = {}
	hulk_materials = {}
	for name in ("primary", "secondary", "wheels"):
		live_materials[name] = configure_material(
			f"hotrod_{name}",
			os.path.join(texture_dir, f"hotrod_{name}_d.png"),
			os.path.join(texture_dir, f"hotrod_{name}_n.png"),
		)
		hulk_materials[name] = configure_material(
			f"hotrod_{name}_hulk",
			os.path.join(texture_dir, f"hotrod_{name}_hulk_d.png"),
			os.path.join(texture_dir, f"hotrod_{name}_n.png"),
		)
	live_materials["glass"] = configure_material(
		"hotrod_glass",
		os.path.join(texture_dir, "hotrod_glass_d.png"),
		os.path.join(texture_dir, "hotrod_secondary_n.png"),
	)
	configure_glass(live_materials["glass"])
	#source shells are single sided, culling off makes the exporter emit NiStencilProperty draw-both
	for material in (*live_materials.values(), *hulk_materials.values()):
		material.use_backface_culling = False

	shapes, centres, radii, half_widths, ground, geometry_report = prepare_meshes(args.input, live_materials)
	cabin_pan = add_cabin_pan(live_materials["primary"])
	shapes.append(cabin_pan)
	geometry_report[cabin_pan.name] = {
		"source_triangles": 0,
		"triangles_before": 10,
		"triangles_after": 10,
		"vertices_after": 8,
	}
	minimum, maximum = world_bounds(shapes)
	hull = support_points(shapes)
	ground_obj = configure_preview(minimum, maximum, args.preview)
	scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 1.05
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 1.25
	scene.render.filepath = args.preview
	bpy.ops.render.render(write_still=True)
	for shape in shapes:
		if not shape.name.startswith("Wheel"):
			continue
		centre = centres[shape.name]
		steer = math.radians(18.0) if shape.name[5] == "F" else 0.0
		spin = math.radians(24.0 if shape.name.endswith("L") else -24.0)
		shape.matrix_world = (
			Matrix.Translation(centre)
			@ Matrix.Rotation(steer, 4, "Z")
			@ Matrix.Rotation(spin, 4, "Y")
			@ Matrix.Translation(-centre)
		)
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	for shape in shapes:
		shape.matrix_world = Matrix.Identity(4)
	ground_obj.hide_render = True

	original_materials = {shape.name: shape.data.materials[0] for shape in shapes}
	for shape in shapes:
		name = "wheels" if shape.name.startswith("Wheel") else shape.name.removeprefix("Hotrod").lower()
		if shape.name == "HotrodCabinPan":
			name = "primary"
		elif shape.name == "HotrodGlass":
			name = "secondary"
		shape.data.materials[0] = hulk_materials[name]
	hulk_root = bpy.data.objects.new("HotrodHulk", None)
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
	armature.data.name = "hotrod_skeleton"
	for shape in shapes:
		bone = shape.name if shape.name.startswith("Wheel") else "Body"
		skin_mesh(shape, armature, bone)
	bound = add_bound(armature, minimum, maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	align_actor_skeleton(args.skeleton)

	armature.name = "hotrod"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for shape in shapes:
		shape.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *shapes])
	flatten_body_nif(args.body)
	patch_texture_paths(args.body)

	report = {
		"source_ground": ground,
		"scale_xz": SCALE_XZ,
		"scale_y": SCALE_Y,
		"origin_x": ORIGIN_X,
		"game_bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"wheel_centres": {name: list(centre) for name, centre in centres.items()},
		"wheel_radii": radii,
		"wheel_half_widths": half_widths,
		"geometry": geometry_report,
		"render_triangles": sum(count_triangles(shape) for shape in shapes),
		"render_vertices": sum(len(shape.data.vertices) for shape in shapes),
		"support_hull": hull,
		"support_hull_count": len(hull),
		"cabin_pan": {"minimum": list(CABIN_PAN_MIN), "maximum": list(CABIN_PAN_MAX)},
	}
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
