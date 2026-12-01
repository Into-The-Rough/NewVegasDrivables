"""Blender stages for the Rusty Old Biplane.

usage: blender --background --python build_stunt_biplanes.py -- --plane rusty_biplane --stage uv|parts ...
the uv stage writes each source material's used uv rectangle and surface area for the atlas packer,
the parts stage decimates, remaps uvs into the atlas, scales to the parked display frame and dumps
every source part's corners for build_stunt_biplane.py.
"""
import argparse
import json
import math
import os
import sys

import bpy
import numpy as np
from mathutils import Matrix, Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from build_stunt_ramp import select_only, count_triangles

UNITS = 70.0
#nose turns from the source axis onto game +x, span ends up on y
PLANES = {
	"rusty_biplane": {
		"span": 8.5, "nose": "-Y",
		#triangle budget per source part, parts not listed keep their source count
		"budget": {
			"Screws_Baked": 2000, "support_2_Baked": 3000, "front_wheels_Baked": 2600, "Pipes_Baked": 2500,
			"back_wheel_Baked": 1200, "front_wheels_support_Baked": 1400, "Propeller_base_Baked": 1240,
		},
	},
}


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--plane", required=True, choices=sorted(PLANES))
	parser.add_argument("--stage", required=True, choices=("uv", "parts"))
	parser.add_argument("--fbx", required=True)
	parser.add_argument("--textures", required=True, help="folder holding <plane>_atlas.json")
	parser.add_argument("--work", required=True)
	return parser.parse_args(values)


def load(fbx):
	bpy.ops.object.select_all(action="SELECT")
	bpy.ops.object.delete(use_global=False)
	bpy.ops.wm.fbx_import(filepath=fbx)
	meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
	for obj in [o for o in bpy.context.scene.objects if o.type != "MESH"]:
		bpy.data.objects.remove(obj)
	for obj in meshes:
		if obj.data.users > 1:
			obj.data = obj.data.copy()
	select_only(meshes, meshes[0])
	bpy.ops.object.parent_clear(type="CLEAR_KEEP_TRANSFORM")
	bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
	return meshes


def part_name(obj):
	return obj.material_slots[0].material.name if obj.material_slots and obj.material_slots[0].material else obj.name


def uv_stage(args):
	parts = {}
	for obj in load(args.fbx):
		mesh = obj.data
		uv = mesh.uv_layers.active.data
		us = [min(max(d.uv[0], 0.0), 1.0) for d in uv]
		vs = [min(max(d.uv[1], 0.0), 1.0) for d in uv]
		rect = [min(us), min(vs), max(us), max(vs)]
		uv_area = 0.0
		for poly in mesh.polygons:
			loops = [uv[i].uv for i in poly.loop_indices]
			for i in range(1, len(loops) - 1):
				a, b, c = loops[0], loops[i], loops[i + 1]
				uv_area += abs((b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])) * 0.5
		rect_area = max((rect[2] - rect[0]) * (rect[3] - rect[1]), 1e-6)
		parts[part_name(obj)] = {
			"object": obj.name, "rect": rect, "area": sum(p.area for p in mesh.polygons),
			"fill": min(uv_area / rect_area, 1.0), "triangles": count_triangles(obj),
		}
	with open(os.path.join(args.work, "uv_parts.json"), "w", encoding="utf-8") as stream:
		json.dump(parts, stream, indent=1)
		stream.write("\n")


def decimate(obj, target):
	tris = count_triangles(obj)
	if target >= tris:
		return
	select_only([obj], obj)
	modifier = obj.modifiers.new("Decimate", "DECIMATE")
	modifier.decimate_type = "COLLAPSE"
	modifier.ratio = target / tris
	modifier.use_collapse_triangulate = True
	bpy.ops.object.modifier_apply(modifier=modifier.name)


def remap_uvs(obj, cell, rect):
	#source rect [u0,v0,u1,v1] onto the atlas cell [u0,v0,u1,v1]
	su0, sv0, su1, sv1 = rect
	cu0, cv0, cu1, cv1 = cell
	sw, sh = max(su1 - su0, 1e-6), max(sv1 - sv0, 1e-6)
	for d in obj.data.uv_layers.active.data:
		u = min(max(d.uv[0], su0), su1)
		v = min(max(d.uv[1], sv0), sv1)
		d.uv = (cu0 + (u - su0) / sw * (cu1 - cu0), cv0 + (v - sv0) / sh * (cv1 - cv0))


def orient(spec, meshes):
	turn = {"+X": 0.0, "-Y": math.pi / 2, "-X": math.pi, "+Y": -math.pi / 2}[spec["nose"]]
	rotation = Matrix.Rotation(turn, 4, "Z")
	points = [rotation @ v.co for obj in meshes for v in obj.data.vertices]
	lo = Vector([min(p[i] for p in points) for i in range(3)])
	hi = Vector([max(p[i] for p in points) for i in range(3)])
	scale = spec["span"] * UNITS / (hi.y - lo.y)
	#origin under the footprint centre, wheels on z 0
	offset = Vector(((lo.x + hi.x) / 2, (lo.y + hi.y) / 2, lo.z))
	transform = Matrix.Scale(scale, 4) @ Matrix.Translation(-offset) @ rotation
	for obj in meshes:
		obj.data.transform(transform)
		obj.data.update()
	return scale


def parts_stage(args):
	spec = PLANES[args.plane]
	meshes = load(args.fbx)
	source_triangles = sum(count_triangles(o) for o in meshes)
	with open(os.path.join(args.textures, f"{args.plane}_atlas.json"), encoding="utf-8") as stream:
		atlas = json.load(stream)
	for obj in meshes:
		name = part_name(obj)
		remap_uvs(obj, atlas[name]["cell"], atlas[name]["rect"])
		decimate(obj, spec["budget"].get(name, 1 << 30))
	scale = orient(spec, meshes)
	arrays = {"scale": np.array([scale]), "source_triangles": np.array([source_triangles])}
	for obj in meshes:
		#decimation leaves the source split normals meaningless
		select_only([obj], obj)
		bpy.ops.mesh.customdata_custom_splitnormals_clear()
		bpy.ops.object.shade_smooth_by_angle(angle=math.radians(40))
		mesh = obj.data
		mesh.calc_loop_triangles()
		corner = np.array([loop.vertex_index for loop in mesh.loops])
		vertices = np.array([v.co[:] for v in mesh.vertices])
		name = part_name(obj)
		arrays[name + "|pos"] = vertices[corner]
		arrays[name + "|nrm"] = np.array([n.vector[:] for n in mesh.corner_normals])
		arrays[name + "|uv"] = np.array([d.uv[:] for d in mesh.uv_layers.active.data])
		arrays[name + "|tri"] = np.array([t.loops[:] for t in mesh.loop_triangles], dtype=np.int64)
	np.savez(os.path.join(args.work, f"{args.plane}_parts.npz"), **arrays)
	print(json.dumps({"scale": scale, "source_triangles": source_triangles,
		"triangles": sum(len(v) for k, v in arrays.items() if k.endswith("|tri"))}))


def main():
	args = parse_args()
	os.makedirs(args.work, exist_ok=True)
	if args.stage == "uv":
		uv_stage(args)
	else:
		parts_stage(args)


if __name__ == "__main__":
	main()
