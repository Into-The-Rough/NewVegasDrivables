"""Bake the Highwayman body sheet's layers from the rigged build blend.

The source paints the body (Korpus) on thin islands that fill a quarter of a 2048
sheet and reuse the same pixels across panels. Here every body face gets its own
place on a 4096 sheet: the islands keep their source shapes, are scaled to one
texel density and packed together with a square per chrome cell, so the three
chrome materials the body shapes also use share the sheet. The engine bay, bonnet
underside and boot tile one clean patch of the source paint, which travels as a
cell of its own. The bakes land in the new layout and make_highwayman_body.py
composes the finished paint from them.

	blender --background highwayman_rigged.blend --python bake_highwayman_body.py -- \\
		--source <textures> --photo <rust jpg> --output <folder>
"""

import argparse
import json
import math
import os
import sys
from pathlib import Path

import bmesh
import bpy
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))

from highwayman_data import ATLAS_PADDING, ATLAS_SIZE, atlas_box


SIZE = 4096
LOW_SIZE = 2048
BODY = "Korpus"
CHROME = ("Metalbump", "Obvodkak", "Reshetaka")
#3d area of each chrome square relative to the body, which leaves each chrome cell near 1024 px
CHROME_SHARE = 0.148
#the clean rust patch the engine bay, bonnet underside and boot tile, atlas uv with v down
PATCH = ((0.141, 0.373), (0.160, 0.412))
#patch size against a chrome cell, about twice its atlas pixels
PATCH_SCALE = (156 / 1065, 320 / 1065)
PACK_MARGIN = 0.003
FAR = 100000.0
AO_DISTANCE = 25.0
PHOTO_SCALE = 1 / 110
POSITION_RANGE = (-5.0, 110.0)


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--photo", required=True)
	parser.add_argument("--output", required=True)
	return parser.parse_args(values)


def select_only(obj):
	for other in list(bpy.context.selected_objects):
		other.select_set(False)
	bpy.context.view_layer.objects.active = obj
	obj.select_set(True)


def cell_uv(material, uv):
	#atlas uv back to the material's own 0..1 sheet
	_, left, top, width, _ = atlas_box(material)
	inner = width - ATLAS_PADDING * 2
	u, v = uv
	return ((u * ATLAS_SIZE - left - ATLAS_PADDING) / inner,
		1.0 - ((1.0 - v) * ATLAS_SIZE - top - ATLAS_PADDING) / inner)


def separate_body():
	body = bpy.data.objects["HighwaymanBody0"]
	select_only(body)
	bpy.ops.object.mode_set(mode="EDIT")
	mesh = bmesh.from_edit_mesh(body.data)
	layer = mesh.loops.layers.uv["UVMap"]
	_, left, top, width, _ = atlas_box(BODY)
	low_u, high_u = left / ATLAS_SIZE, (left + width) / ATLAS_SIZE
	low_v, high_v = 1.0 - (top + width) / ATLAS_SIZE, 1.0 - top / ATLAS_SIZE
	for face in mesh.faces:
		face.select_set(all(low_u <= loop[layer].uv.x <= high_u and low_v <= loop[layer].uv.y <= high_v
			for loop in face.loops))
	bmesh.update_edit_mesh(body.data)
	bpy.ops.mesh.separate(type="SELECTED")
	bpy.ops.object.mode_set(mode="OBJECT")
	korpus = next(obj for obj in bpy.context.selected_objects if obj != body)
	korpus.name = "HighwaymanBodySheet"
	return korpus


def add_layers(korpus):
	mesh = korpus.data
	source = mesh.uv_layers.new(name="Src")
	for index, loop in enumerate(mesh.uv_layers["UVMap"].data):
		source.data[index].uv = cell_uv(BODY, loop.uv)
	mesh.uv_layers.new(name="New")
	area = sum(polygon.area for polygon in mesh.polygons)
	side = math.sqrt(area * CHROME_SHARE)
	(left, top), (right, bottom) = PATCH
	low, high = cell_uv(BODY, (left, 1.0 - bottom)), cell_uv(BODY, (right, 1.0 - top))
	squares = [((side, side), ((0, 0), (1, 0), (1, 1), (0, 1))) for _ in CHROME]
	squares.append(((side * PATCH_SCALE[0], side * PATCH_SCALE[1]),
		((low[0], low[1]), (high[0], low[1]), (high[0], high[1]), (low[0], high[1]))))
	cells = bmesh.new()
	cells.from_mesh(mesh)
	source_layer = cells.loops.layers.uv["Src"]
	new_layer = cells.loops.layers.uv["New"]
	corners = ((0, 0), (1, 0), (1, 1), (0, 1))
	for index, ((width, height), source) in enumerate(squares):
		offset = FAR + index * side * 3
		verts = [cells.verts.new((offset + x * width, FAR + y * height, FAR)) for x, y in corners]
		face = cells.faces.new(verts)
		for loop, corner, uv in zip(face.loops, corners, source):
			loop[source_layer].uv = uv
			loop[new_layer].uv = corner
	cells.to_mesh(mesh)
	cells.free()
	mesh.uv_layers.active = mesh.uv_layers["New"]
	mesh.uv_layers["New"].active_render = True
	return len(mesh.polygons) - len(squares)


def pack(korpus):
	mesh = korpus.data
	for index, loop in enumerate(mesh.uv_layers["Src"].data):
		mesh.uv_layers["New"].data[index].uv = loop.uv
	select_only(korpus)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.select_all(action="SELECT")
	bpy.ops.uv.select_all(action="SELECT")
	bpy.ops.uv.average_islands_scale()
	bpy.ops.uv.pack_islands(rotate=True, margin=PACK_MARGIN)
	bpy.ops.object.mode_set(mode="OBJECT")


def dump(korpus, body_faces, output):
	mesh = korpus.data
	matrix = np.array(korpus.matrix_world)
	positions = np.array([vertex.co[:] for vertex in mesh.vertices]) @ matrix[:3, :3].T + matrix[:3, 3]
	source = np.array([loop.uv[:] for loop in mesh.uv_layers["Src"].data])
	new = np.array([loop.uv[:] for loop in mesh.uv_layers["New"].data])
	mesh.calc_loop_triangles()
	triangles = [triangle for triangle in mesh.loop_triangles if triangle.polygon_index < body_faces]
	loops = np.array([triangle.loops[:] for triangle in triangles])
	verts = np.array([triangle.vertices[:] for triangle in triangles])
	np.savez(os.path.join(output, "layout.npz"), position=positions[verts], source=source[loops], new=new[loops])
	cells = {}
	for index, name in enumerate(CHROME + ("patch",)):
		polygon = mesh.polygons[body_faces + index]
		cells[name] = [list(new[loop]) for loop in polygon.loop_indices]
	edges = []
	shape = bmesh.new()
	shape.from_mesh(mesh)
	shape.normal_update()
	layer = shape.loops.layers.uv["New"]
	shape.faces.ensure_lookup_table()
	for edge in shape.edges:
		faces = [face for face in edge.link_faces if face.index < body_faces]
		if len(faces) == 2:
			first, second = faces
			angle = first.normal.angle(second.normal, 0.0)
			convex = (second.calc_center_median() - first.calc_center_median()).dot(first.normal) < 0
		elif len(faces) == 1:
			angle, convex = math.radians(90), True
		else:
			continue
		if angle < math.radians(20):
			continue
		for face in faces:
			uvs = {loop.vert.index: loop[layer].uv.copy() for loop in face.loops}
			a, b = uvs[edge.verts[0].index], uvs[edge.verts[1].index]
			edges.append((a.x, a.y, b.x, b.y, angle, 1.0 if convex else -1.0, len(faces)))
	shape.free()
	np.save(os.path.join(output, "edges.npy"), np.array(edges))
	area = sum(polygon.area for polygon in mesh.polygons[:body_faces])
	uv_area = 0.0
	for triangle in new[loops]:
		p, q = triangle[1] - triangle[0], triangle[2] - triangle[0]
		uv_area += abs(p[0] * q[1] - p[1] * q[0]) / 2
	report = {"cells": cells, "patch": PATCH, "body_faces": body_faces,
		"texels_per_unit": math.sqrt(uv_area * SIZE * SIZE / area),
		"cell_px": {name: [SIZE * math.dist(corners[0], corners[1]), SIZE * math.dist(corners[0], corners[3])]
			for name, corners in cells.items()}}
	with open(os.path.join(output, "layout.json"), "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent="\t")
	print("layout", json.dumps({key: report[key] for key in ("texels_per_unit", "cell_px")}))


def use_gpu(scene):
	scene.cycles.device = "CPU"
	try:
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
	except KeyError:
		pass


class Baker:
	def __init__(self, korpus, output):
		self.korpus, self.output = korpus, output
		self.scene = bpy.context.scene
		self.scene.render.engine = "CYCLES"
		use_gpu(self.scene)
		for obj in bpy.data.objects:
			if obj.name in ("HighwaymanBound", "PreviewGround"):
				obj.hide_render = True
		material = bpy.data.materials.new("HighwaymanBodySheetBake")
		material.use_nodes = True
		korpus.data.materials.clear()
		korpus.data.materials.append(material)
		self.nodes, self.links = material.node_tree.nodes, material.node_tree.links
		for node in list(self.nodes):
			self.nodes.remove(node)
		output_node = self.nodes.new("ShaderNodeOutputMaterial")
		self.emit = self.nodes.new("ShaderNodeEmission")
		self.links.new(self.emit.outputs[0], output_node.inputs[0])
		self.target = self.nodes.new("ShaderNodeTexImage")
		self.source_uv = self.nodes.new("ShaderNodeUVMap")
		self.source_uv.uv_map = "Src"
		self.coordinates = self.nodes.new("ShaderNodeTexCoord")
		self.geometry = self.nodes.new("ShaderNodeNewGeometry")

	def bake(self, name, size, socket=None, kind="EMIT", samples=4, data=False):
		image = bpy.data.images.new(name, size, size, alpha=False)
		if data:
			image.colorspace_settings.name = "Non-Color"
		self.target.image = image
		self.nodes.active = self.target
		for link in list(self.emit.inputs[0].links):
			self.links.remove(link)
		if socket is not None:
			self.links.new(socket, self.emit.inputs[0])
		self.scene.cycles.samples = samples
		select_only(self.korpus)
		bpy.ops.object.bake(type=kind, margin=8, use_clear=True)
		image.filepath_raw = os.path.join(self.output, name + ".png")
		image.file_format = "PNG"
		image.save()

	def source(self, path, data=False):
		texture = self.nodes.new("ShaderNodeTexImage")
		texture.image = bpy.data.images.load(path)
		if data:
			texture.image.colorspace_settings.name = "Non-Color"
		self.links.new(self.source_uv.outputs[0], texture.inputs[0])
		return texture.outputs[0]

	def axis(self, socket, index, low, high):
		split = self.nodes.new("ShaderNodeSeparateXYZ")
		self.links.new(socket, split.inputs[0])
		remap = self.nodes.new("ShaderNodeMapRange")
		remap.inputs[1].default_value, remap.inputs[2].default_value = low, high
		self.links.new(split.outputs[index], remap.inputs[0])
		return remap.outputs[0]

	def boxed(self, path, scale):
		mapping = self.nodes.new("ShaderNodeMapping")
		mapping.inputs["Scale"].default_value = (scale, scale, scale)
		self.links.new(self.coordinates.outputs["Object"], mapping.inputs[0])
		texture = self.nodes.new("ShaderNodeTexImage")
		texture.image = bpy.data.images.load(path)
		texture.projection = "BOX"
		texture.projection_blend = 0.25
		self.links.new(mapping.outputs[0], texture.inputs[0])
		return texture.outputs[0]


def main():
	args = parse_args()
	os.makedirs(args.output, exist_ok=True)
	korpus = separate_body()
	body_faces = add_layers(korpus)
	pack(korpus)
	dump(korpus, body_faces, args.output)
	baker = Baker(korpus, args.output)
	source = lambda name: os.path.join(args.source, f"{BODY}_{name}.jpeg")
	baker.bake("albedo", SIZE, baker.source(source("albedo")))
	baker.bake("normal", SIZE, baker.source(source("normal"), True), data=True)
	baker.bake("roughness", SIZE, baker.source(source("roughness"), True), data=True)
	baker.bake("metallic", SIZE, baker.source(source("metallic"), True), data=True)
	baker.bake("height", LOW_SIZE, baker.axis(baker.geometry.outputs["Position"], 2, *POSITION_RANGE), data=True)
	baker.bake("photo", SIZE, baker.boxed(args.photo, PHOTO_SCALE))
	bpy.context.scene.world.light_settings.distance = AO_DISTANCE
	baker.bake("occlusion", LOW_SIZE, kind="AO", samples=64, data=True)


main()
