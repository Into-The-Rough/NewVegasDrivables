"""Blender stage for the hovercraft: game frame, rotor and rudder split, decimation and high-to-low bakes.

usage: blender --background --python extract_hovercraft.py -- [--skip-bake]
reads assets/work/hovercraft/source (the unpacked source.zip), writes geometry.json, extract_report.json
and bake/<material>_<pass>.png for make_hovercraft_textures.py and build_hovercraft.py.
"""
import json
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = os.path.join(ROOT, "assets", "work", "hovercraft")
SOURCE = os.path.join(WORK, "source")
BAKE = os.path.join(WORK, "bake")
UNITS = 70.0
#skirt bottom 9.7 units under the boat model's fixed waterline (local z 68)
LIFT = 120.0
#source bow is -y, game bow is +x
FRAME = Matrix.Translation((0, 0, LIFT)) @ Matrix.Scale(UNITS, 4) @ Matrix.Rotation(math.pi / 2, 4, "Z")
SOURCE_TRIANGLES = 327252
MATERIALS = {
	"Main_Body": "body", "Podushka": "skirt", "Front_Panel": "panel",
	"Engine": "engine", "Turbine": "turbine", "Small_Parts+Cables": "parts",
}
#triangle budget per output part, the fan blades and rudder vanes are split out of the turbine
BUDGET = {
	"body": 4800, "skirt": 2400, "panel": 2600, "engine": 2600, "turbine": 4200,
	"rotor": 640, "rudder": 120, "parts": 3200,
}
SIZE = {"body": 2048, "turbine": 2048, "skirt": 1024, "panel": 1024, "engine": 1024, "parts": 1024}
#fan blades sit in this slab of the duct, the vanes hang behind it
ROTOR_X = (-121.0, -109.0)
RUDDER_X = (-188.0, -164.0)
PASSES = ("normal", "base", "metal", "rough", "curv", "pos", "ao")


def use_gpu(scene):
	scene.cycles.device = "CPU"
	preferences = bpy.context.preferences.addons["cycles"].preferences
	for kind in ("OPTIX", "CUDA", "HIP"):
		try:
			preferences.compute_device_type = kind
			preferences.get_devices()
		except TypeError:
			continue
		if any(device.type == kind for device in preferences.devices):
			for device in preferences.devices:
				device.use = device.type == kind
			scene.cycles.device = "GPU"
			return


def args():
	return sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []


def select_only(objects, active):
	bpy.ops.object.select_all(action="DESELECT")
	for obj in objects:
		obj.select_set(True)
	bpy.context.view_layer.objects.active = active


def triangles(obj):
	obj.data.calc_loop_triangles()
	return len(obj.data.loop_triangles)


def components(bm):
	bm.verts.ensure_lookup_table()
	seen, result = set(), []
	for start in bm.verts:
		if start.index in seen:
			continue
		stack, verts = [start], []
		seen.add(start.index)
		while stack:
			vert = stack.pop()
			verts.append(vert)
			for edge in vert.link_edges:
				other = edge.other_vert(vert)
				if other.index not in seen:
					seen.add(other.index)
					stack.append(other)
		result.append(verts)
	return result


def split_parts(obj, rule, name):
	"""separate the loose parts the rule accepts into a new object"""
	bm = bmesh.new()
	bm.from_mesh(obj.data)
	picked = set()
	for verts in components(bm):
		points = [v.co for v in verts]
		low = Vector([min(p[i] for p in points) for i in range(3)])
		high = Vector([max(p[i] for p in points) for i in range(3)])
		if rule(low, high, len(verts)):
			picked.update(f.index for v in verts for f in v.link_faces)
	for face in bm.faces:
		face.select_set(False)
	for face in bm.faces:
		if face.index in picked:
			face.select_set(True)
	bm.to_mesh(obj.data)
	bm.free()
	select_only([obj], obj)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.separate(type="SELECTED")
	bpy.ops.object.mode_set(mode="OBJECT")
	part = next(o for o in bpy.context.selected_objects if o is not obj)
	part.name = name
	return part


def is_blade(low, high, count):
	centre = (low + high) / 2
	return ROTOR_X[0] <= low.x and high.x <= ROTOR_X[1] and math.hypot(centre.y, centre.z - FAN[1]) < 40 \
		and (high - low).length < 60


def is_vane(low, high, count):
	#thin upright plates, the hinge brackets above and below stay on the duct
	size = high - low
	return RUDDER_X[0] <= low.x and high.x <= RUDDER_X[1] and size.z > 60 and size.y < 5


def reduce(obj, budget):
	select_only([obj], obj)
	if obj.data.has_custom_normals:
		bpy.ops.mesh.customdata_custom_splitnormals_clear()
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.select_all(action="SELECT")
	bpy.ops.mesh.dissolve_limited(angle_limit=math.radians(1.0), delimit={"UV", "SEAM", "SHARP", "MATERIAL"})
	bpy.ops.mesh.quads_convert_to_tris()
	bpy.ops.object.mode_set(mode="OBJECT")
	count = triangles(obj)
	if count > budget:
		modifier = obj.modifiers.new("Budget", "DECIMATE")
		modifier.decimate_type = "COLLAPSE"
		modifier.ratio = budget / count
		modifier.use_collapse_triangulate = True
		bpy.ops.object.modifier_apply(modifier=modifier.name)
	for polygon in obj.data.polygons:
		polygon.use_smooth = True
	obj.data.set_sharp_from_angle(angle=math.radians(40))
	return triangles(obj)


def high_material(mat, stem):
	nodes, links = mat.node_tree.nodes, mat.node_tree.links
	nodes.clear()
	out = nodes.new("ShaderNodeOutputMaterial")
	bsdf = nodes.new("ShaderNodeBsdfPrincipled")
	links.new(bsdf.outputs[0], out.inputs["Surface"])
	maps = {}
	for kind, colour in (("BaseColor", "sRGB"), ("Normal", "Non-Color"), ("Metallic", "Non-Color"), ("Roughness", "Non-Color")):
		image = nodes.new("ShaderNodeTexImage")
		image.image = bpy.data.images.load(os.path.join(SOURCE, "textures", f"Hovercraft_{stem}_{kind}.png"))
		image.image.colorspace_settings.name = colour
		maps[kind] = image
	#the source maps are opengl, blender's own convention
	normal = nodes.new("ShaderNodeNormalMap")
	links.new(maps["Normal"].outputs["Color"], normal.inputs["Color"])
	links.new(normal.outputs["Normal"], bsdf.inputs["Normal"])
	links.new(maps["BaseColor"].outputs["Color"], bsdf.inputs["Base Color"])
	links.new(maps["Metallic"].outputs["Color"], bsdf.inputs["Metallic"])
	links.new(maps["Roughness"].outputs["Color"], bsdf.inputs["Roughness"])
	geometry = nodes.new("ShaderNodeNewGeometry")
	position = nodes.new("ShaderNodeVectorMath")
	position.operation = "MULTIPLY_ADD"
	position.inputs[1].default_value = (1 / 512, 1 / 512, 1 / 512)
	position.inputs[2].default_value = (0.5, 0.5, 0.5)
	links.new(geometry.outputs["Position"], position.inputs[0])
	occlusion = nodes.new("ShaderNodeAmbientOcclusion")
	occlusion.samples = 16
	occlusion.inputs["Distance"].default_value = 60
	emit = nodes.new("ShaderNodeEmission")
	return {"out": out, "bsdf": bsdf, "emit": emit, "maps": maps, "geometry": geometry,
		"position": position, "occlusion": occlusion}


def route(mat, kit, kind):
	links = mat.node_tree.links
	if kind == "normal":
		links.new(kit["bsdf"].outputs[0], kit["out"].inputs["Surface"])
		return
	source = {
		"base": kit["maps"]["BaseColor"].outputs["Color"],
		"metal": kit["maps"]["Metallic"].outputs["Color"],
		"rough": kit["maps"]["Roughness"].outputs["Color"],
		"curv": kit["geometry"].outputs["Pointiness"],
		"pos": kit["position"].outputs[0],
		"ao": kit["occlusion"].outputs["AO"],
	}[kind]
	links.new(source, kit["emit"].inputs["Color"])
	links.new(kit["emit"].outputs[0], kit["out"].inputs["Surface"])


def bake_group(key, low, high, kit, mat):
	scene = bpy.context.scene
	size = SIZE[key]
	target = bpy.data.materials.new("bake_" + key)
	target.use_nodes = True
	node = target.node_tree.nodes.new("ShaderNodeTexImage")
	target.node_tree.nodes.active = node
	low.data.materials.clear()
	low.data.materials.append(target)
	for obj in scene.objects:
		if obj.type == "MESH":
			obj.hide_render = obj.name.endswith("_low") and obj is not low
			#the low cage must not shadow the highs it reads
			for attr in ("visible_diffuse", "visible_glossy", "visible_shadow", "visible_transmission"):
				setattr(obj, attr, not obj.name.endswith("_low"))
	os.makedirs(BAKE, exist_ok=True)
	for kind in PASSES:
		data = kind in ("normal", "metal", "rough", "curv", "pos", "ao")
		image = bpy.data.images.new(f"{key}_{kind}", size, size, alpha=False)
		image.colorspace_settings.name = "Non-Color" if data else "sRGB"
		node.image = image
		route(mat, kit, kind)
		scene.cycles.samples = 24 if kind == "ao" else 4
		select_only([high, low], low)
		bpy.ops.object.bake(type="NORMAL" if kind == "normal" else "EMIT", use_selected_to_active=True,
			cage_extrusion=1.5, max_ray_distance=4.0, margin=16 if size > 1024 else 8,
			normal_space="TANGENT", normal_r="POS_X", normal_g="NEG_Y", normal_b="POS_Z")
		path = os.path.join(BAKE, f"{key}_{kind}.png")
		image.filepath_raw = path
		image.file_format = "PNG"
		image.save()
		print("baked", key, kind, flush=True)


def dump(obj, part):
	mesh = obj.data
	mesh.calc_loop_triangles()
	uv = mesh.uv_layers.active
	vertices, normals, uvs, tris, lookup = [], [], [], [], {}
	for tri in mesh.loop_triangles:
		face = []
		for loop in tri.loops:
			co = mesh.vertices[mesh.loops[loop].vertex_index].co
			normal = mesh.corner_normals[loop].vector
			tex = uv.data[loop].uv
			key = (round(co.x, 4), round(co.y, 4), round(co.z, 4), round(normal.x, 4), round(normal.y, 4),
				round(normal.z, 4), round(tex.x, 6), round(tex.y, 6))
			if key not in lookup:
				lookup[key] = len(vertices)
				vertices.append([co.x, co.y, co.z])
				normals.append([normal.x, normal.y, normal.z])
				uvs.append([tex.x, 1 - tex.y])
			face.append(lookup[key])
		tris.append(face)
	return {"name": part, "vertices": vertices, "normals": normals, "uvs": uvs, "triangles": tris}


def main():
	skip_bake = "--skip-bake" in args()
	bpy.ops.wm.read_homefile(use_empty=True)
	bpy.ops.wm.fbx_import(filepath=os.path.join(SOURCE, "source", "Hovercraft.fbx"))
	meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
	assert sum(triangles(o) for o in meshes) == SOURCE_TRIANGLES, "source changed"
	for obj in list(bpy.context.scene.objects):
		if obj.type != "MESH":
			bpy.data.objects.remove(obj, do_unlink=True)
	report = {"lift": LIFT, "units": UNITS, "parts": {}, "source_triangles": SOURCE_TRIANGLES}
	highs = {}
	for obj in meshes:
		obj.data.transform(FRAME @ obj.matrix_world)
		obj.matrix_world = Matrix.Identity(4)
		key = MATERIALS[obj.data.materials[0].name]
		obj.name = key + "_high"
		highs[key] = obj
	global FAN
	#the motor shaft is the turbine's densest part, the fan turns on its axis
	bm = bmesh.new()
	bm.from_mesh(highs["turbine"].data)
	shaft = max(components(bm), key=len)
	points = [v.co for v in shaft]
	FAN = (0.0, (min(p.z for p in points) + max(p.z for p in points)) / 2)
	bm.free()
	lows = {}
	for key, high in highs.items():
		low = high.copy()
		low.data = high.data.copy()
		low.name = key + "_low"
		bpy.context.scene.collection.objects.link(low)
		lows[key] = low
	pieces = {key: [(key, lows[key])] for key in lows}
	rotor = split_parts(lows["turbine"], is_blade, "rotor_low")
	rudder = split_parts(lows["turbine"], is_vane, "rudder_low")
	pieces["turbine"] += [("rotor", rotor), ("rudder", rudder)]
	blades = len(rotor.data.polygons)
	assert blades and len(rudder.data.polygons), "rotor or vanes not found"
	geometry = []
	for key, parts in pieces.items():
		for part, obj in parts:
			before = triangles(obj)
			after = reduce(obj, BUDGET[part])
			low = Vector([min(v.co[i] for v in obj.data.vertices) for i in range(3)])
			high = Vector([max(v.co[i] for v in obj.data.vertices) for i in range(3)])
			report["parts"][part] = {"material": key, "source": before, "triangles": after,
				"min": list(low), "max": list(high)}
		if len(parts) > 1:
			#one bake object per texture sheet, the face attribute keeps the parts apart
			for index, (part, obj) in enumerate(parts):
				attribute = obj.data.attributes.new("part", "INT", "FACE")
				for value in attribute.data:
					value.value = index
			select_only([obj for _, obj in parts], parts[0][1])
			bpy.ops.object.join()
	report["fan_centre"] = [report["parts"]["rotor"]["min"][0] / 2 + report["parts"]["rotor"]["max"][0] / 2, FAN[0], FAN[1]]
	report["triangles"] = sum(p["triangles"] for p in report["parts"].values())
	if not skip_bake:
		scene = bpy.context.scene
		scene.render.engine = "CYCLES"
		scene.view_settings.view_transform = "Standard"
		use_gpu(scene)
		for key in lows:
			mat = highs[key].data.materials[0]
			mat.use_nodes = True
			kit = high_material(mat, next(k for k, v in MATERIALS.items() if v == key))
			bake_group(key, lows[key], highs[key], kit, mat)
	for key, parts in pieces.items():
		obj = lows[key]
		attribute = obj.data.attributes.get("part")
		for index, (part, _) in enumerate(parts):
			if attribute:
				bm = bmesh.new()
				bm.from_mesh(obj.data)
				layer = bm.faces.layers.int.get("part")
				bmesh.ops.delete(bm, geom=[f for f in bm.faces if f[layer] != index], context="FACES")
				piece = bpy.data.meshes.new(part)
				bm.to_mesh(piece)
				bm.free()
				holder = bpy.data.objects.new(part + "_out", piece)
				bpy.context.scene.collection.objects.link(holder)
				entry = dump(holder, part)
			else:
				entry = dump(obj, part)
			entry["material"] = key
			geometry.append(entry)
	with open(os.path.join(WORK, "geometry.json"), "w", encoding="utf-8") as stream:
		json.dump(geometry, stream, separators=(",", ":"))
	with open(os.path.join(WORK, "extract_report.json"), "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent="\t")
	print("REPORT", json.dumps({k: v["triangles"] for k, v in report["parts"].items()}), report["triangles"])


if __name__ == "__main__":
	main()
