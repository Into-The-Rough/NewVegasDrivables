"""Model the Highwayman's blower and bake the layers its sheet is composed from.

The source blower is 484 triangles painted from a few dozen texels of three
nearly empty atlas cells. This one is built part by part: a ribbed case on its
flange, bearing plates, gear cover and drive snout, an injector hat with three
butterflied throats, fuel logs and a throttle rod. It keeps the source blower's
place and height, so it clears the bonnet opening and meets the bay's pulley.
The parts are unwrapped together onto a 2:1 sheet and baked: each part's
finish, position, occlusion, the shading normal with and without rounded edges
and the tangent normal. make_highwayman_blower.py composes the sheet from the
layers and fits the model.

	blender --background --python build_highwayman_blower.py -- --output <folder>
"""

import argparse
import json
import math
import sys
from pathlib import Path

import bpy
import numpy as np
from mathutils import Vector


WIDTH, HEIGHT = 2048, 1024
FINISHES = ("case", "hat", "steel", "brass", "rubber", "soot")
#the box the position layer is scaled to
LOW, HIGH = (80.0, -15.0, 70.0), (140.0, 15.0, 105.0)
OCCLUSION_DISTANCE = 7.0
EDGE_RADIUS = 0.4
PACK_MARGIN = 0.003
HAT_POWER = 3.4

parts = []


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--output", required=True)
	return parser.parse_args(values)


def finish(obj, name, kind):
	obj.name = name
	obj["finish"] = kind
	parts.append(obj)
	return obj


def box(name, centre, size, kind, bevel=0.0, segments=2):
	bpy.ops.mesh.primitive_cube_add(size=1, location=centre)
	obj = bpy.context.object
	obj.dimensions = size
	bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
	if bevel:
		modifier = obj.modifiers.new("edge", "BEVEL")
		modifier.width, modifier.segments = bevel, segments
	return finish(obj, name, kind)


def cylinder(name, a, b, radius, kind, sides=12):
	a, b = Vector(a), Vector(b)
	bpy.ops.mesh.primitive_cylinder_add(vertices=sides, radius=radius, depth=(b - a).length, location=(a + b) * 0.5)
	obj = bpy.context.object
	obj.rotation_euler = (b - a).to_track_quat("Z", "Y").to_euler()
	for polygon in obj.data.polygons:
		polygon.use_smooth = len(polygon.vertices) == 4 and sides > 6
	return finish(obj, name, kind)


def tube(name, points, radius, kind):
	curve = bpy.data.curves.new(name, "CURVE")
	curve.dimensions = "3D"
	curve.resolution_u = 4
	curve.bevel_depth = radius
	curve.bevel_resolution = 1
	curve.use_fill_caps = True
	spline = curve.splines.new("BEZIER")
	spline.bezier_points.add(len(points) - 1)
	for point, co in zip(spline.bezier_points, points):
		point.co = co
		point.handle_left_type = point.handle_right_type = "AUTO"
	obj = bpy.data.objects.new(name, curve)
	bpy.context.collection.objects.link(obj)
	return finish(obj, name, kind)


def mesh_part(name, vertices, faces, kind, smooth=()):
	mesh = bpy.data.meshes.new(name)
	mesh.from_pydata(vertices, [], faces)
	mesh.update()
	for index in smooth:
		mesh.polygons[index].use_smooth = True
	obj = bpy.data.objects.new(name, mesh)
	bpy.context.collection.objects.link(obj)
	return finish(obj, name, kind)


def loft(name, rings, kind, start=True, end=True):
	#quads between successive rings, each ring wound anticlockwise seen from the last ring's side
	count = len(rings[0])
	vertices = [point for ring in rings for point in ring]
	faces = []
	for r in range(len(rings) - 1):
		for k in range(count):
			a, b = r * count + k, r * count + (k + 1) % count
			faces.append((a, b, b + count, a + count))
	smooth = range(len(faces))
	for ring, wanted, flip in ((rings[0], start, True), (rings[-1], end, False)):
		if wanted:
			base = len(vertices)
			vertices += ring
			cap = tuple(range(base, base + count))
			faces.append(tuple(reversed(cap)) if flip else cap)
	return mesh_part(name, vertices, faces, kind, smooth)


def pipe(name, x0, x1, y, z, outer, inner, kind, sides=16):
	#an open stack along x with a wall thick enough to show from both sides
	def ring(x, radius):
		return [(x, y + radius * math.cos(i * math.tau / sides), z + radius * math.sin(i * math.tau / sides))
			for i in range(sides)]
	return loft(name, [ring(x0, inner), ring(x0, outer), ring(x1, outer), ring(x1, inner), ring(x0, inner)], kind,
		False, False)


def hat_ring(x, half, low, high, inset=0.0, count=28):
	half, low, high = half - inset, low + inset, high - inset
	middle, tall = (low + high) * 0.5, (high - low) * 0.5
	ring = []
	for i in range(count):
		c, s = math.cos(i * math.tau / count), math.sin(i * math.tau / count)
		ring.append((x, half * math.copysign(abs(c) ** (2 / HAT_POWER), c),
			middle + tall * math.copysign(abs(s) ** (2 / HAT_POWER), s)))
	return ring


def bolt(name, at, axis, radius=0.55, length=0.55, kind="steel"):
	at, axis = Vector(at), Vector(axis)
	return cylinder(name, at, at + axis * length, radius, kind, 6)


def build():
	#case on its flange, studded down to the bay's blower adaptor
	box("blower flange", (106, 0, 76.9), (42, 21.4, 1.7), "case", 0.3)
	box("blower case", (106, 0, 84.1), (36.4, 19.6, 13), "case", 2.4, 3)
	for side in (-1, 1):
		for z in np.arange(79.4, 89.0, 1.5):
			box("case rib", (106, side * 10.0, z), (33.5, 1.3, 0.6), "case")
		for x in np.linspace(88.5, 123.5, 6):
			bolt("flange stud", (x, side * 9.9, 77.7), (0, 0, 1), 0.65, 0.8)
			cylinder("flange stud thread", (x, side * 9.9, 78.5), (x, side * 9.9, 79.0), 0.3, "steel", 6)

	#bearing plates, the rear one faces the driver
	for x, out in ((86.9, -1), (125.1, 1)):
		box("bearing plate", (x, 0, 84.1), (1.8, 21.2, 14.4), "case", 0.35)
		face = x + out * 0.9
		ring = [(y, 78.2) for y in (-8.6, -2.9, 2.9, 8.6)] + [(y, 90.0) for y in (-8.6, -2.9, 2.9, 8.6)] \
			+ [(side * 9.4, z) for side in (-1, 1) for z in (81.2, 84.1, 87.0)]
		for y, z in ring:
			bolt("plate bolt", (face, y, z), (out, 0, 0))
	for y in (-4.7, 4.7):
		cylinder("bearing cap", (86.0, y, 84.3), (84.9, y, 84.3), 3.0, "case", 20)
		cylinder("bearing boss", (84.9, y, 84.3), (84.5, y, 84.3), 1.7, "case", 14)
		bolt("bearing nut", (84.5, y, 84.3), (-1, 0, 0), 0.9, 0.5)
		for i in range(4):
			angle = math.pi / 4 + i * math.pi / 2
			bolt("cap screw", (84.9, y + 2.35 * math.cos(angle), 84.3 + 2.35 * math.sin(angle)), (-1, 0, 0), 0.36, 0.3)
	box("maker plate", (85.9, 0, 89.0), (0.25, 5.4, 1.7), "brass")
	for y in (-2.2, 2.2):
		cylinder("maker rivet", (85.8, y, 89.0), (85.6, y, 89.0), 0.22, "steel", 6)

	#gear cover and the snout the bay's pulley sits on
	box("gear cover", (127.3, 0, 84.3), (2.8, 15.6, 11.4), "case", 1.0, 3)
	for y, z in ((-6.2, 80.4), (6.2, 80.4), (-6.2, 88.2), (6.2, 88.2), (0, 79.6), (0, 89.0)):
		bolt("cover bolt", (128.7, y, z), (1, 0, 0), 0.5, 0.5)
	cylinder("snout boss", (128.7, 0, 85), (130.0, 0, 85), 4.3, "case", 24)
	cylinder("snout", (130.0, 0, 85), (133.0, 0, 85), 3.1, "case", 20)
	cylinder("snout collar", (131.4, 0, 85), (132.1, 0, 85), 3.6, "steel", 20)

	#injector plate and hat
	box("injector plate", (106.5, 0, 91.0), (33, 18.2, 1.1), "steel", 0.2)
	box("hat flange", (107, 0, 91.75), (39.6, 22.2, 0.5), "hat", 0.12, 1)
	for side in (-1, 1):
		for x in np.linspace(90.5, 123.5, 7):
			cylinder("hat screw", (x, side * 10.6, 92.0), (x, side * 10.6, 92.35), 0.42, "steel", 8)
	stations = ((87.6, 4.6, 92.3, 95.2), (89.2, 7.0, 92.0, 97.4), (93.5, 8.9, 92.0, 99.7),
		(101.0, 9.9, 92.0, 101.3), (111.0, 10.3, 92.0, 102.0), (120.5, 10.5, 92.0, 102.0),
		(125.4, 10.7, 92.0, 102.0))
	mouth = stations[-1]
	rings = [hat_ring(*station) for station in stations]
	rings.append(hat_ring(mouth[0] + 0.5, mouth[1] - 0.25, mouth[2] + 0.25, mouth[3] - 0.25))
	rings.append(hat_ring(mouth[0] + 0.5, mouth[1], mouth[2], mouth[3], 0.95))
	loft("injector hat", rings, "hat", True, False)
	#a pressed spine along the crown and a strap over each end
	spine = [[(x, -0.9, high - 0.12), (x, 0.9, high - 0.12), (x, 0.5, high + 0.38), (x, -0.5, high + 0.38)]
		for x, _, _, high in stations[2:]]
	loft("hat spine", spine, "hat")
	for x in (97.0, 116.0):
		half, low, high = (np.interp(x, [station[0] for station in stations], [station[i] for station in stations])
			for i in (1, 2, 3))
		band = [hat_ring(x + offset, half + 0.16, low, high + 0.16) for offset in (-0.8, 0.8)]
		for ring in band:
			del ring[len(ring) // 2 + 1:]
		strap = [band[0], band[1]]
		count = len(strap[0])
		mesh_part("hat strap", strap[0] + strap[1], [(k, k + 1, k + 1 + count, k + count) for k in range(count - 1)],
			"steel", range(count - 1))
		for side in (-1, 1):
			bolt("strap bolt", (x, side * (half + 0.16), low + 1.1), (side, 0, 0), 0.5, 0.45)
	throat = [hat_ring(x, mouth[1], mouth[2], mouth[3], 0.95) for x in (mouth[0] + 0.5, 117.6)]
	loft("hat throat", throat, "soot", False, False)
	back = throat[1]
	mesh_part("throat wall", back, [tuple(range(len(back)))], "soot")
	middle = (mouth[2] + mouth[3]) * 0.5
	tilt = math.radians(32)
	lean = Vector((math.cos(tilt), 0, math.sin(tilt)))
	for y in (-6.3, 0, 6.3):
		pipe("throat stack", 117.6, 124.4, y, middle, 3.05, 2.7, "case")
		centre = Vector((121.3, y, middle))
		cylinder("butterfly", centre - lean * 0.16, centre + lean * 0.16, 2.62, "brass", 20)
	cylinder("butterfly shaft", (121.3, -11.45, middle), (121.3, 9.6, middle), 0.33, "steel", 8)
	box("throttle arm", (121.3, -11.2, middle + 1.2), (0.9, 0.34, 3.2), "steel")
	cylinder("throttle rod", (121.3, -11.2, middle + 2.4), (92.5, -11.2, 93.6), 0.24, "steel", 6)
	cylinder("rod end", (92.5, -11.45, 93.6), (92.5, -10.6, 93.6), 0.45, "brass", 8)
	box("rod bracket", (92.5, -10.4, 92.8), (1.6, 0.9, 1.6), "steel", 0.15, 1)
	tube("return spring", [(119.0, -11.2, middle + 2.0), (115.5, -11.25, 95.2), (112.0, -11.1, 93.2)], 0.2, "steel")

	#fuel logs along the case shoulders with a nozzle to each port
	for side in (-1, 1):
		cylinder("fuel log", (92.5, side * 10.7, 90.3), (121.0, side * 10.7, 90.3), 0.42, "brass", 8)
		for x in (95.5, 103.5, 111.5, 119.5):
			cylinder("nozzle", (x, side * 10.7, 90.3), (x, side * 9.3, 88.9), 0.5, "brass", 8)
			bolt("nozzle nut", (x, side * 9.55, 89.15), (-side * 0.707, 0, -0.707), 0.7, 0.55, "steel")
		tube("fuel hose", [(92.5, side * 10.7, 90.3), (88.6, side * 10.9, 90.0), (85.6, side * 9.6, 86.6),
			(84.9, side * 7.6, 80.5), (85.1, side * 6.4, 75.6)], 0.5, "rubber")
		cylinder("hose clamp", (92.9, side * 10.7, 90.3), (92.0, side * 10.7, 90.3), 0.62, "steel", 8)


def joined():
	#one mesh of every part, each corner carrying its part's finish in a colour
	deps = bpy.context.evaluated_depsgraph_get()
	vertices, faces, smooth, kinds = [], [], [], []
	for obj in parts:
		mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(deps))
		base = len(vertices)
		vertices += [tuple(obj.matrix_world @ vertex.co) for vertex in mesh.vertices]
		for polygon in mesh.polygons:
			faces.append(tuple(base + index for index in polygon.vertices))
			smooth.append(polygon.use_smooth)
			kinds.append(FINISHES.index(obj["finish"]) + 1)
		bpy.data.meshes.remove(mesh)
	for obj in parts:
		bpy.data.objects.remove(obj)
	mesh = bpy.data.meshes.new("HighwaymanBlower")
	mesh.from_pydata(vertices, [], faces)
	mesh.update()
	mesh.polygons.foreach_set("use_smooth", smooth)
	layer = mesh.color_attributes.new("finish", "FLOAT_COLOR", "CORNER")
	for polygon, kind in zip(mesh.polygons, kinds):
		for loop in polygon.loop_indices:
			layer.data[loop].color = (kind / 8, 0, 0, 1)
	obj = bpy.data.objects.new("HighwaymanBlower", mesh)
	bpy.context.collection.objects.link(obj)
	return obj


def unwrap(obj):
	bpy.context.view_layer.objects.active = obj
	obj.select_set(True)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.select_all(action="SELECT")
	bpy.ops.uv.smart_project(angle_limit=math.radians(66), island_margin=0, area_weight=0,
		correct_aspect=False, scale_to_bounds=False)
	bpy.ops.object.mode_set(mode="OBJECT")
	#islands halved along u before packing come out square on the 2:1 sheet
	layer = obj.data.uv_layers.active
	uv = np.empty(len(layer.data) * 2, np.float32)
	layer.data.foreach_get("uv", uv)
	uv[0::2] *= HEIGHT / WIDTH
	layer.data.foreach_set("uv", uv)
	bpy.ops.object.mode_set(mode="EDIT")
	bpy.ops.mesh.select_all(action="SELECT")
	bpy.ops.uv.select_all(action="SELECT")
	bpy.ops.uv.pack_islands(rotate=False, margin=PACK_MARGIN)
	bpy.ops.object.mode_set(mode="OBJECT")


def material(obj):
	shade = bpy.data.materials.new("bake")
	shade.use_nodes = True
	nodes, links = shade.node_tree.nodes, shade.node_tree.links
	nodes.clear()
	output = nodes.new("ShaderNodeOutputMaterial")
	target = nodes.new("ShaderNodeTexImage")
	target.image = bpy.data.images.new("bake", WIDTH, HEIGHT, alpha=True, float_buffer=True)
	target.image.colorspace_settings.name = "Non-Color"
	nodes.active = target
	attribute = nodes.new("ShaderNodeAttribute")
	attribute.attribute_name = "finish"
	painted = nodes.new("ShaderNodeEmission")
	links.new(attribute.outputs["Color"], painted.inputs["Color"])
	geometry = nodes.new("ShaderNodeNewGeometry")
	offset = nodes.new("ShaderNodeVectorMath")
	offset.operation = "SUBTRACT"
	offset.inputs[1].default_value = LOW
	scale = nodes.new("ShaderNodeVectorMath")
	scale.operation = "DIVIDE"
	scale.inputs[1].default_value = [high - low for low, high in zip(LOW, HIGH)]
	links.new(geometry.outputs["Position"], offset.inputs[0])
	links.new(offset.outputs[0], scale.inputs[0])
	placed = nodes.new("ShaderNodeEmission")
	links.new(scale.outputs[0], placed.inputs["Color"])
	plain = nodes.new("ShaderNodeBsdfDiffuse")
	rounded = nodes.new("ShaderNodeBsdfDiffuse")
	bevel = nodes.new("ShaderNodeBevel")
	bevel.samples = 12
	bevel.inputs["Radius"].default_value = EDGE_RADIUS
	links.new(bevel.outputs["Normal"], rounded.inputs["Normal"])
	obj.data.materials.append(shade)
	return target.image, links, output, dict(finish=painted, position=placed, plain=plain, rounded=rounded)


def bake(obj, image, kind, samples, space="OBJECT"):
	scene = bpy.context.scene
	scene.cycles.samples = samples
	bpy.context.view_layer.objects.active = obj
	obj.select_set(True)
	if kind == "NORMAL":
		bpy.ops.object.bake(type="NORMAL", normal_space=space, margin=0, use_clear=True)
	else:
		bpy.ops.object.bake(type=kind, margin=0, use_clear=True)
	pixels = np.empty(WIDTH * HEIGHT * 4, np.float32)
	image.pixels.foreach_get(pixels)
	return pixels.reshape(HEIGHT, WIDTH, 4)[::-1].copy()


def geometry(obj):
	mesh = obj.data
	mesh.calc_loop_triangles()
	uv = mesh.uv_layers.active.data
	unique, vertices, normals, uvs, triangles = {}, [], [], [], []
	for triangle in mesh.loop_triangles:
		face = []
		for loop in triangle.loops:
			point = mesh.vertices[mesh.loops[loop].vertex_index].co
			normal = mesh.corner_normals[loop].vector
			key = tuple(round(value, 5) for value in (*point, *normal, *uv[loop].uv))
			if key not in unique:
				unique[key] = len(vertices)
				vertices.append(list(point))
				normals.append(list(normal))
				uvs.append(list(uv[loop].uv))
			face.append(unique[key])
		triangles.append(face)
	return dict(vertices=vertices, normals=normals, uv=uvs, triangles=triangles)


def main():
	args = parse_args()
	output = Path(args.output)
	output.mkdir(parents=True, exist_ok=True)
	bpy.ops.wm.read_homefile(use_empty=True)
	build()
	obj = joined()
	unwrap(obj)
	scene = bpy.context.scene
	scene.render.engine = "CYCLES"
	scene.cycles.device = "CPU"
	scene.world = bpy.data.worlds.new("bake")
	scene.world.light_settings.distance = OCCLUSION_DISTANCE
	image, links, output_node, shaders = material(obj)
	layers = {}
	for name, shader, kind, samples, space in (("finish", "finish", "EMIT", 1, None),
			("position", "position", "EMIT", 1, None), ("occlusion", "plain", "AO", 96, None),
			("shading", "plain", "NORMAL", 1, "OBJECT"), ("rounded", "rounded", "NORMAL", 24, "OBJECT"),
			("tangent", "rounded", "NORMAL", 24, "TANGENT")):
		links.new(shaders[shader].outputs[0], output_node.inputs["Surface"])
		layers[name] = bake(obj, image, kind, samples, space)
		print("baked", name, flush=True)
	np.savez_compressed(output / "layers.npz", low=LOW, high=HIGH, finishes=FINISHES,
		**{name: layer[..., :3] if name != "finish" else layer for name, layer in layers.items()})
	record = geometry(obj)
	(output / "geometry.json").write_text(json.dumps(record))
	bpy.ops.wm.save_as_mainfile(filepath=str(output / "blower.blend"))
	print("BLOWER", len(record["triangles"]), "triangles", len(record["vertices"]), "vertices")


main()
