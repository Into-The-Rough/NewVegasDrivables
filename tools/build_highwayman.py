import argparse
import json
import math
import os
import sys
from pathlib import Path

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))

from build_old_rusty_car import (
	align_actor_skeleton,
	configure_material,
	configure_preview,
	create_armature,
	create_box,
	export_nif,
	flatten_body_nif,
	select_only,
	skin_mesh,
	world_bounds,
)
from dae_mesh import read_dae_scene
from highwayman_data import ATLAS_LAYOUTS, GLASS_MATERIAL, MATERIALS, atlas_index, atlas_uv


WHEEL_RADIUS = 27.0
FRONT_SOURCE = 0.68725
REAR_SOURCE = -0.39680
WHEEL_HEIGHT = -0.15450
WHEEL_MATERIALS = {"Material_002", "Material_003"}
WHEEL_NAMES = ("WheelFL", "WheelFR", "WheelRL", "WheelRR")
FLOOR_MINIMUM = (-205.0, -58.0, 18.0)
FLOOR_MAXIMUM = (95.0, 58.0, 23.0)
GLASS_SIDE_CENTRE = 50.0
SOURCE_TO_GAME_BASIS = Matrix(((0.0, 0.0, 1.0), (1.0, 0.0, 0.0), (0.0, 1.0, 0.0)))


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


def welded_components(positions, faces):
	unique = {}
	coordinates = []
	vertex_map = []
	for point in positions:
		key = tuple(round(value, 6) for value in point[:3])
		if key not in unique:
			unique[key] = len(coordinates)
			coordinates.append(Vector(key))
		vertex_map.append(unique[key])
	adjacency = [set() for _ in coordinates]
	vertex_faces = [[] for _ in coordinates]
	used = set()
	for face_index, face in enumerate(faces):
		mapped = [vertex_map[index] for index in face]
		used.update(mapped)
		for vertex in mapped:
			adjacency[vertex].update(other for other in mapped if other != vertex)
			vertex_faces[vertex].append(face_index)
	components = []
	seen = set()
	for start in sorted(used):
		if start in seen:
			continue
		pending = [start]
		seen.add(start)
		vertices = []
		while pending:
			vertex = pending.pop()
			vertices.append(vertex)
			for neighbour in adjacency[vertex]:
				if neighbour not in seen:
					seen.add(neighbour)
					pending.append(neighbour)
		face_indices = sorted({index for vertex in vertices for index in vertex_faces[vertex]})
		points = [coordinates[index] for index in vertices]
		minimum = Vector(tuple(min(point[axis] for point in points) for axis in range(3)))
		maximum = Vector(tuple(max(point[axis] for point in points) for axis in range(3)))
		components.append({
			"faces": face_indices,
			"vertices": len(vertices),
			"centre": (minimum + maximum) * 0.5,
			"dimensions": maximum - minimum,
		})
	return components


def wheel_name(component):
	centre = component["centre"]
	if abs(centre.y - WHEEL_HEIGHT) > 0.02 or abs(centre.x) < 0.25:
		return None
	if abs(centre.z - FRONT_SOURCE) < 0.02:
		axle = "F"
	elif abs(centre.z - REAR_SOURCE) < 0.02:
		axle = "R"
	else:
		return None
	return f"Wheel{axle}{'L' if centre.x > 0 else 'R'}"


def classify_scene(scene):
	groups = {"Body": [], "Glass": [], **{name: [] for name in WHEEL_NAMES}}
	wheel_report = []
	for geometry in scene:
		if geometry["material"] not in WHEEL_MATERIALS:
			name = "Glass" if geometry["material"] == GLASS_MATERIAL else "Body"
			groups[name].append((geometry, list(range(len(geometry["faces"])))))
			continue
		body_faces = set(range(len(geometry["faces"])))
		for component in welded_components(geometry["positions"], geometry["faces"]):
			name = wheel_name(component)
			if name is None:
				continue
			groups[name].append((geometry, component["faces"]))
			body_faces.difference_update(component["faces"])
			wheel_report.append({
				"name": name,
				"material": geometry["material"],
				"vertices": component["vertices"],
				"triangles": len(component["faces"]),
				"centre": list(component["centre"]),
				"dimensions": list(component["dimensions"]),
			})
		if body_faces:
			groups["Body"].append((geometry, sorted(body_faces)))
	if any(len(groups[name]) != 2 for name in WHEEL_NAMES):
		raise RuntimeError("each Highwayman road wheel must contain its tyre and hub component")
	return groups, wheel_report


def render_groups(groups, transform_position):
	result = {}
	for role, records in groups.items():
		for geometry, face_indices in records:
			atlas = atlas_index(geometry["material"])
			if role == "Glass":
				panes = {"GlassFront": [], "GlassLeft": [], "GlassRight": []}
				for face_index in face_indices:
					face = geometry["faces"][face_index]
					centre_y = sum(transform_position(geometry["positions"][index]).y
						for index in face) / len(face)
					name = "GlassLeft" if centre_y > GLASS_SIDE_CENTRE else \
						"GlassRight" if centre_y < -GLASS_SIDE_CENTRE else "GlassFront"
					panes[name].append(face_index)
				for name, pane_faces in panes.items():
					if pane_faces:
						result.setdefault((name, atlas), []).append((geometry, pane_faces))
				continue
			name = f"Body{atlas}" if role == "Body" else role
			key = (name, atlas)
			result.setdefault(key, []).append((geometry, face_indices))
	for name in ("Body0", "Body1", "Body2", "Body3",
			"GlassFront", "GlassLeft", "GlassRight", *WHEEL_NAMES):
		if sum(key[0] == name for key in result) != 1:
			raise RuntimeError(f"unexpected Highwayman render group {name}")
	return result


def make_mesh(name, records, transform_position, transform_normal):
	positions = []
	faces = []
	normals = []
	uvs = []
	for geometry, face_indices in records:
		used = sorted({vertex for face_index in face_indices for vertex in geometry["faces"][face_index]})
		remap = {old: len(positions) + new for new, old in enumerate(used)}
		positions.extend(transform_position(geometry["positions"][index]) for index in used)
		for face_index in face_indices:
			face = geometry["faces"][face_index]
			corner_order = (0, 1, 2)
			faces.append(tuple(remap[face[corner]] for corner in corner_order))
			for corner in corner_order:
				normals.append(transform_normal(geometry["corner_normals"][face_index * 3 + corner]))
				uvs.append(atlas_uv(geometry["material"], geometry["corner_uvs"][face_index * 3 + corner]))
	mesh = bpy.data.meshes.new(f"{name}_Mesh")
	mesh.from_pydata(positions, [], faces)
	mesh.update()
	uv_layer = mesh.uv_layers.new(name="UVMap")
	for loop, uv in zip(uv_layer.data, uvs):
		loop.uv = uv
	for polygon in mesh.polygons:
		polygon.use_smooth = True
	mesh.normals_split_custom_set(normals)
	obj = bpy.data.objects.new(name, mesh)
	bpy.context.scene.collection.objects.link(obj)
	obj.nif_object.flags = 0x8000E
	return obj


def make_floor():
	minimum = Vector(FLOOR_MINIMUM)
	maximum = Vector(FLOOR_MAXIMUM)
	vertices = [
		(minimum.x, minimum.y, minimum.z),
		(maximum.x, minimum.y, minimum.z),
		(maximum.x, maximum.y, minimum.z),
		(minimum.x, maximum.y, minimum.z),
		(minimum.x, minimum.y, maximum.z),
		(maximum.x, minimum.y, maximum.z),
		(maximum.x, maximum.y, maximum.z),
		(minimum.x, maximum.y, maximum.z),
	]
	faces = (
		(0, 3, 2, 1),
		(4, 5, 6, 7),
		(0, 4, 7, 3),
		(1, 2, 6, 5),
		(0, 1, 5, 4),
		(3, 7, 6, 2),
	)
	mesh = bpy.data.meshes.new("HighwaymanFloor_Mesh")
	mesh.from_pydata(vertices, [], faces)
	mesh.update()
	uv_layer = mesh.uv_layers.new(name="UVMap")
	face_uvs = ((0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0))
	for polygon in mesh.polygons:
		for loop_index, uv in zip(polygon.loop_indices, face_uvs):
			uv_layer.data[loop_index].uv = atlas_uv("Metalbump", uv)
	obj = bpy.data.objects.new("HighwaymanFloor", mesh)
	bpy.context.scene.collection.objects.link(obj)
	obj.nif_object.flags = 0x8000E
	return obj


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


def add_bound(armature, minimum, maximum):
	actor_minimum = Vector((minimum.y, minimum.x, minimum.z))
	actor_maximum = Vector((maximum.y, maximum.x, maximum.z))
	dimensions = actor_maximum - actor_minimum
	centre = (actor_minimum + actor_maximum) * 0.5
	bound = create_box("HighwaymanBound", dimensions, centre)
	select_only([bound], bound)
	bpy.ops.rigidbody.object_add()
	bound.rigid_body.type = "ACTIVE"
	bound.rigid_body.collision_shape = "BOX"
	bound.rigid_body.kinematic = True
	bound.rigid_body.mass = 25.0
	bound.hide_render = True
	bound.parent = armature
	bound.matrix_parent_inverse = Matrix.Identity(4)
	bound.matrix_basis = Matrix.Translation(centre)
	return bound


def add_hulk_collision(root, minimum, maximum):
	dimensions = maximum - minimum
	centre = (minimum + maximum) * 0.5
	collision = create_box("HighwaymanHulkCollision", dimensions, centre)
	collision.parent = root
	collision.display_type = "WIRE"
	collision.hide_render = True
	material = bpy.data.materials.get("FO_HAV_MAT_SHEET_METAL") or bpy.data.materials.new("FO_HAV_MAT_SHEET_METAL")
	collision.data.materials.append(material)
	select_only([collision], collision)
	bpy.ops.rigidbody.object_add()
	collision.rigid_body.type = "PASSIVE"
	collision.rigid_body.collision_shape = "BOX"
	collision.rigid_body.friction = 0.80
	collision.rigid_body.restitution = 0.04
	collision.nif_collision.body_type = "bhkRigidBody"
	collision.nif_collision.collision_layer = "1"
	collision.nif_collision.motion_system = "MO_SYS_FIXED"
	collision.nif_collision.deactivator_type = "DEACTIVATOR_NEVER"
	collision.nif_collision.solver_deactivation = "SOLVER_DEACTIVATION_OFF"
	collision.nif_collision.quality_type = "MO_QUAL_FIXED"
	collision.nif_collision.mass = 0.0
	collision.nif_collision.penetration_depth = 0.15
	collision.nif_collision.use_blender_properties = False
	return collision


def patch_texture_paths(filepath):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses
	replacements = {}
	for atlas in range(len(ATLAS_LAYOUTS)):
		suffix = "" if atlas == 0 else f"_{atlas}"
		for texture in (f"highwayman{suffix}_d.dds", f"highwayman{suffix}_n.dds",
			f"highwayman{suffix}_hulk_d.dds"):
			replacements[texture] = f"textures\\drivables\\{texture}"
	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	for block in [item for root in data.roots for item in root.tree(unique=True)]:
		if not isinstance(block, NifClasses.BSShaderTextureSet):
			continue
		for index, texture in enumerate(block.textures):
			name = os.path.basename(str(texture).replace("\\", "/")).lower()
			if name in replacements:
				block.textures[index] = replacements[name]
	data.validate()
	with open(filepath, "wb") as stream:
		data.write(stream)


def nif_geometry_counts(filepath):
	import nifgen.formats.nif as NifFormat
	from nifgen.formats.nif import classes as NifClasses
	with open(filepath, "rb") as stream:
		data = NifFormat.NifFile.from_stream(stream)
	geometries = [item for root in data.roots for item in root.tree(unique=True)
		if isinstance(item, NifClasses.NiGeometry)]
	return (
		sum(int(geometry.data.num_triangles) for geometry in geometries),
		sum(int(geometry.data.num_vertices) for geometry in geometries),
	)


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

	source = read_dae_scene(args.input)
	if len(source) != 22 or sum(len(item["positions"]) for item in source) != 35296:
		raise RuntimeError("Highwayman source geometry changed")
	if sum(len(item["faces"]) for item in source) != 37320:
		raise RuntimeError("Highwayman source triangle count changed")
	if {item["material"] for item in source} != set(MATERIALS):
		raise RuntimeError("Highwayman source material set changed")
	groups, wheel_report = classify_scene(source)
	ground = min(point[1] for geometry in source for point in geometry["positions"])
	scale = WHEEL_RADIUS / (WHEEL_HEIGHT - ground)
	axle_midpoint = (FRONT_SOURCE + REAR_SOURCE) * 0.5

	def transform_position(value):
		x, y, z = value[:3]
		position = SOURCE_TO_GAME_BASIS @ Vector((x, y, z))
		position.x -= axle_midpoint
		position.z -= ground
		return position * scale

	def transform_normal(value):
		return (SOURCE_TO_GAME_BASIS @ Vector(value[:3])).normalized()

	texture_paths = {}
	for atlas in range(len(ATLAS_LAYOUTS)):
		suffix = "" if atlas == 0 else f"_{atlas}"
		texture_paths[atlas] = {
			"diffuse": os.path.join(args.textures, f"highwayman{suffix}_d.dds"),
			"normal": os.path.join(args.textures, f"highwayman{suffix}_n.dds"),
			"hulk": os.path.join(args.textures, f"highwayman{suffix}_hulk_d.dds"),
		}
	live_opaque = {
		atlas: configure_material(f"highwayman_atlas_{atlas}", paths["diffuse"], paths["normal"])
		for atlas, paths in texture_paths.items()
	}
	hulk_opaque = {
		atlas: configure_material(f"highwayman_hulk_atlas_{atlas}", paths["hulk"], paths["normal"])
		for atlas, paths in texture_paths.items()
	}
	glass_atlas = atlas_index(GLASS_MATERIAL)
	live_glass = configure_material("highwayman_glass", texture_paths[glass_atlas]["diffuse"],
		texture_paths[glass_atlas]["normal"])
	configure_glass(live_glass)
	hulk_glass = configure_material("highwayman_hulk_glass", texture_paths[glass_atlas]["hulk"],
		texture_paths[glass_atlas]["normal"])
	configure_glass(hulk_glass)
	objects = {}
	object_atlases = {}
	for (name, atlas), records in render_groups(groups, transform_position).items():
		objects[name] = make_mesh(f"Highwayman{name}", records, transform_position, transform_normal)
		object_atlases[name] = atlas
	objects["Floor"] = make_floor()
	object_atlases["Floor"] = atlas_index("Metalbump")
	for name, obj in objects.items():
		obj.data.materials.append(live_glass if name.startswith("Glass")
			else live_opaque[object_atlases[name]])
	minimum, maximum = world_bounds(list(objects.values()))
	tyres = {
		item["name"]: item for item in wheel_report
		if item["material"] == "Material_002"
	}
	if set(tyres) != set(WHEEL_NAMES):
		raise RuntimeError(f"Highwayman tyre components are {sorted(tyres)}")
	wheel_centres = {
		name: transform_position(item["centre"])
		for name, item in tyres.items()
	}
	wheel_half_widths = {
		name: item["dimensions"][0] * scale * 0.5
		for name, item in tyres.items()
	}

	ground_object = configure_preview(minimum, maximum, args.preview)
	scene.camera.data.ortho_scale = (maximum.x - minimum.x) * 0.72
	scene.view_settings.exposure = 2.0
	scene.world.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.9
	scene.render.filepath = args.preview
	bpy.ops.render.render(write_still=True)
	for name in WHEEL_NAMES:
		centre = wheel_centres[name]
		steer = math.radians(18.0) if name[5] == "F" else 0.0
		spin = math.radians(28.0 if name.endswith("L") else -28.0)
		objects[name].matrix_world = (
			Matrix.Translation(centre)
			@ Matrix.Rotation(steer, 4, "Z")
			@ Matrix.Rotation(spin, 4, "Y")
			@ Matrix.Translation(-centre)
		)
	scene.render.filepath = args.controls_preview
	bpy.ops.render.render(write_still=True)
	for obj in objects.values():
		obj.matrix_world = Matrix.Identity(4)
	ground_object.hide_render = True

	for name, obj in objects.items():
		obj.data.materials[0] = hulk_glass if name.startswith("Glass") \
			else hulk_opaque[object_atlases[name]]
	hulk_root = bpy.data.objects.new("highwayman_hulk", None)
	scene.collection.objects.link(hulk_root)
	hulk_root.nif_object.nodetype = "BSFadeNode"
	hulk_root.nif_object.flags = 0x8000E
	hulk_root.nif_object.bsxflags = 130
	for obj in objects.values():
		obj.parent = hulk_root
	collision = add_hulk_collision(hulk_root, minimum, maximum)
	export_nif(args.hulk, [hulk_root, *objects.values(), collision])
	patch_texture_paths(args.hulk)
	for name, obj in objects.items():
		obj.parent = None
		obj.data.materials[0] = live_glass if name.startswith("Glass") \
			else live_opaque[object_atlases[name]]
	bpy.data.objects.remove(collision, do_unlink=True)
	bpy.data.objects.remove(hulk_root, do_unlink=True)

	armature = create_armature(wheel_centres)
	armature.name = "skeleton"
	armature.data.name = "highwayman_skeleton"
	shape_bones = {name: "Body" for name in objects}
	shape_bones.update({name: name for name in WHEEL_NAMES})
	for name, obj in objects.items():
		skin_mesh(obj, armature, shape_bones[name])
	bound = add_bound(armature, minimum, maximum)
	select_only([armature], armature)
	bpy.ops.wm.save_as_mainfile(filepath=args.blend)
	export_nif(args.skeleton, [armature, bound])
	align_actor_skeleton(args.skeleton)

	armature.name = "highwayman"
	armature.nif_object.nodetype = "NiNode"
	armature.nif_object.bsxflags = 0
	for obj in objects.values():
		obj.nif_object.skeleton_root = armature.name
	export_nif(args.body, [armature, *objects.values()])
	flatten_body_nif(args.body)
	patch_texture_paths(args.body)
	render_triangles, render_vertices = nif_geometry_counts(args.body)
	geometry = {}
	for name, obj in objects.items():
		obj.data.calc_loop_triangles()
		geometry[obj.name] = {
			"vertices": len(obj.data.vertices),
			"triangles": len(obj.data.loop_triangles),
			"bone": shape_bones[name],
		}
	report = {
		"source": args.input,
		"source_geometries": len(source),
		"source_positions": sum(len(item["positions"]) for item in source),
		"source_triangles": sum(len(item["faces"]) for item in source),
		"materials": list(MATERIALS),
		"texture_atlases": [list(materials) for materials in ATLAS_LAYOUTS],
		"scale": scale,
		"source_ground": ground,
		"source_axle_midpoint": axle_midpoint,
		"source_to_game_basis": [list(row) for row in SOURCE_TO_GAME_BASIS],
		"source_to_game_determinant": SOURCE_TO_GAME_BASIS.determinant(),
		"wheel_radius": WHEEL_RADIUS,
		"wheel_radii": {name: WHEEL_RADIUS for name in WHEEL_NAMES},
		"wheel_half_widths": wheel_half_widths,
		"wheel_centres": {name: list(value) for name, value in wheel_centres.items()},
		"wheel_components": wheel_report,
		"synthetic_floor": {
			"minimum": list(FLOOR_MINIMUM),
			"maximum": list(FLOOR_MAXIMUM),
			"triangles": geometry["HighwaymanFloor"]["triangles"],
		},
		"bounds": {"minimum": list(minimum), "maximum": list(maximum)},
		"dimensions": list(maximum - minimum),
		"geometry": geometry,
		"render_triangles": render_triangles,
		"render_vertices": render_vertices,
		"skeleton": args.skeleton,
		"body": args.body,
		"hulk": args.hulk,
	}
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
