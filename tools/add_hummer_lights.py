#!/usr/bin/env python3
"""Give the H1 the fleet's working lamps over its modelled ones.

Headlight anchors, beams, glow and shot-out discs come from the fleet tools,
placed on the round grille lamps read off a gridded orthographic front render.
Brake and reverse glows sit on the red tail lamps, read the same way off the
rear, and build_fleet_rear_lights then splits them per side, fits shot-out faces
and gives the profile its rear lamp hit boxes. Everything is appended after the
existing children, so crush shape paths and the livery shape indices hold."""

import io
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED="0"))

import add_tire_fx_nodes as fx
import add_vehicle_headlamp_lenses as lenses
import add_vehicle_headlights as lights
import build_fleet_rear_lights as rear
import build_vehicle_onebody as one
from make_esp import write_atomic
from pyffi.formats.nif import NifFormat as N


ROOT = Path(__file__).resolve().parents[1]
VEHICLE = "hummer"
PROFILE = 0x000CDA
MODEL = f"mod/meshes/drivables/{VEHICLE}/{VEHICLE}_onebody.nif"
HEADLAMP = 33.2, 172.8
HEADLAMP_RADIUS = 6.5
TAIL_Y = 59.2
#brake glow over the red lens, reverse glow on its lower half
TAIL = (("BrakeLights", "RearLampBrakeGlow", 175.5, 4.6, (1, .01, .002)),
	("ReverseLights", "RearLampReverseGlow", 172.0, 2.8, (1, .9, .72)))
SKIP = ("DrvDirt",)


def glow(radius, y, z, x):
	#one shape holding both sides' discs, rear facing like the desoto's
	disc = lenses.build_glow_disc(radius)
	data = N.NiTriShapeData()
	count = disc.num_vertices
	data.num_vertices = count * 2
	data.has_vertices = data.has_normals = data.has_vertex_colors = True
	data.num_uv_sets = 1
	for array in (data.vertices, data.normals, data.vertex_colors, data.uv_sets):
		array.update_size()
	triangles = []
	for side, offset in enumerate((y, -y)):
		for i in range(count):
			target = side * count + i
			source = disc.vertices[i]
			#the shape is turned half round, so local y and x run opposite to the body
			data.vertices[target].x = source.x + x
			data.vertices[target].y = source.y - offset
			data.vertices[target].z = source.z + z
			normal = disc.normals[i]
			data.normals[target].x, data.normals[target].y, data.normals[target].z = normal.x, normal.y, normal.z
			colour = disc.vertex_colors[i]
			data.vertex_colors[target].r, data.vertex_colors[target].g = colour.r, colour.g
			data.vertex_colors[target].b, data.vertex_colors[target].a = colour.b, colour.a
			data.uv_sets[0][target].u, data.uv_sets[0][target].v = disc.uv_sets[0][i].u, disc.uv_sets[0][i].v
		triangles += [tuple(side * count + i for i in t) for t in disc.get_triangles()]
	data.set_triangles(triangles)
	data.update_center_radius()
	return data


def tail_lamps(path):
	model = one.load(path)
	root = model.roots[0]
	body = one.named_nodes(root, "Body")[0]
	rear_tris = []
	for block in root.tree():
		if isinstance(block, N.NiTriShape) and block.name and block.data and not block.name.startswith(b"DrvDirt") \
				and not any(k in block.name.decode() for k in ("Glass", "Cone", "Glow")):
			rear_tris += [tuple((-v[0], v[1], v[2]) for v in tri) for tri in lights.tri_list(block, root)]
	for node_name, shape_name, height, radius, colour in TAIL:
		surface = lights.face_x(rear_tris, TAIL_Y, height)
		assert surface is not None and lights.face_x(rear_tris, -TAIL_Y, height) is not None, shape_name
		parent = fx.make_node(node_name, (0, 0, 0))
		parent.flags = 15
		shape = N.NiTriShape()
		shape.name = shape_name.encode()
		shape.flags = 14
		shape.rotation.set_identity()
		shape.rotation.m_11 = -1
		shape.rotation.m_22 = -1
		shape.scale = 1
		shape.data = glow(radius, TAIL_Y, height, surface + .7)
		properties = one.lamp_properties(colour)
		shape.num_properties = len(properties)
		shape.properties.update_size()
		for i, block in enumerate(properties):
			shape.properties[i] = block
		parent.add_child(shape)
		body.add_child(parent)
	with open(path, "wb") as stream:
		model.write(stream)


def rear_profile(path):
	rear.SPECS[VEHICLE] = PROFILE
	target = ROOT / path
	before = one.load(target)
	model = one.load(target)
	row = rear.author(model, VEHICLE)
	stream = io.BytesIO()
	model.write(stream)
	reread = N.Data()
	reread.read(io.BytesIO(stream.getvalue()))
	rear.verify(before, reread, VEHICLE)
	write_atomic(target, stream.getvalue())
	header = ROOT / "drivables/RearLightProfiles.h"
	text = header.read_text(encoding="utf-8")
	assert f"0x{PROFILE:06X}," not in text, "h1 rear lamps already profiled"
	parts = ", ".join("{" + ", ".join("{" + ", ".join(f"{v:.6f}f" for v in p[k]) + "}" for k in ("minimum", "maximum")) + "}"
		for p in row["parts"])
	line = f"\t\t{{0x{PROFILE:06X}, {len(row['parts'])}, {{{parts}}}}},\n"
	marker = "\t};\n\tinline const Profile* Find"
	assert text.count(marker) == 1
	write_atomic(header, text.replace(marker, line + marker).encode())
	print(VEHICLE, row["meshes"], row["parts"])


def main():
	os.chdir(ROOT)
	lights.LAMPS = {MODEL: ((HEADLAMP[0], HEADLAMP[1]), (-HEADLAMP[0], HEADLAMP[1]), ("Body", "Body"), SKIP)}
	lenses.DISC_RADIUS = {VEHICLE: HEADLAMP_RADIUS}
	lenses.fresh_glow_props = lambda: one.lamp_properties((1, .93, .72))
	sys.argv = [sys.argv[0], VEHICLE]
	lights.main()
	lenses.main()
	tail_lamps(ROOT / MODEL)
	rear_profile(MODEL)


if __name__ == "__main__":
	main()
