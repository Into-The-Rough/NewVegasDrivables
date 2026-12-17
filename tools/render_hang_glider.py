"""Render multi-angle shaded & textured previews of the hang glider assets in Blender.

usage: blender -b -P tools/render_hang_glider.py -- assets/work/hang_glider/render_geometry.json assets/work/hang_glider/preview
"""
import json
import sys
from pathlib import Path

import bpy
from mathutils import Vector

argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
root = Path(__file__).resolve().parents[1]
geom_path = Path(argv[0]) if len(argv) > 0 else root / "assets/work/hang_glider/render_geometry.json"
out_dir = Path(argv[1]) if len(argv) > 1 else root / "assets/work/hang_glider/preview"
out_dir.mkdir(parents=True, exist_ok=True)


def win_path(p):
	s = str(p)
	if s.startswith("/mnt/") and len(s) > 6 and s[6] == "/":
		return f"{s[5].upper()}:/{s[7:]}"
	return s


assets = json.loads(geom_path.read_text())

bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete(use_global=False)
scene = bpy.context.scene
scene.render.engine = "CYCLES"
scene.cycles.device = "CPU"
scene.cycles.samples = 24
scene.cycles.use_denoising = True
scene.render.resolution_x = 1024
scene.render.resolution_y = 720
scene.render.resolution_percentage = 100
scene.view_settings.view_transform = "Standard"

world = scene.world
world.use_nodes = True
bg = world.node_tree.nodes.get("Background")
if bg:
	bg.inputs["Color"].default_value = (0.34, 0.36, 0.40, 1.0)
	bg.inputs["Strength"].default_value = 0.75

bpy.ops.object.camera_add()
camera = bpy.context.object
scene.camera = camera
camera.data.type = "PERSP"
camera.data.lens = 42.0

for loc, power, size in [
	((6.0, -5.0, 8.0), 1800, 5.0),
	((-6.0, 5.0, 6.0), 1100, 5.0),
	((2.0, -5.0, -5.0), 900, 6.0),
]:
	bpy.ops.object.light_add(type="AREA", location=loc)
	light = bpy.context.object
	light.data.energy = power
	light.data.shape = "DISK"
	light.data.size = size
	light.rotation_euler = (Vector((0, 0, 0)) - light.location).to_track_quat("-Z", "Y").to_euler()

VIEWS = {
	"hang_glider_surplus": [
		("front34", (5.4, -4.4, 2.6)),
		("under34", (4.4, -4.6, -2.5)),
		("side", (0.2, -6.4, 0.5)),
		("top", (0.2, -0.2, 6.8)),
	],
	"hang_glider_ncr": [
		("front34", (5.4, -4.4, 2.8)),
	],
	"hang_glider_legion": [
		("front34", (5.4, -4.4, 2.8)),
	],
	"hang_glider_brotherhood": [
		("front34", (5.4, -4.4, 2.8)),
	],
	"hang_glider_wreck": [
		("front34", (5.2, -4.4, 2.8)),
	],
	"hang_glider_folded": [
		("front34", (4.2, -4.4, 2.4)),
	],
}

for asset in assets:
	verts = [v for m in asset["meshes"] for v in m["vertices"]]
	lo = Vector(tuple(min(v[i] for v in verts) for i in range(3)))
	hi = Vector(tuple(max(v[i] for v in verts) for i in range(3)))
	center = (lo + hi) * 0.5
	span = max(hi - lo)
	scale = 4.6 / max(span, 1e-4)

	objects = []
	for mesh in asset["meshes"]:
		data = bpy.data.meshes.new(mesh["name"])
		data.from_pydata([(Vector(v) - center) * scale for v in mesh["vertices"]], [], mesh["triangles"])
		data.polygons.foreach_set("use_smooth", [True] * len(data.polygons))
		data.update()
		obj = bpy.data.objects.new(mesh["name"], data)
		scene.collection.objects.link(obj)
		objects.append(obj)

		if mesh["uv"]:
			uv_layer = data.uv_layers.new(name="UVMap")
			for poly in data.polygons:
				for idx in poly.loop_indices:
					uv_layer.data[idx].uv = mesh["uv"][data.loops[idx].vertex_index]

		mat = bpy.data.materials.new(mesh["name"])
		mat.use_nodes = True
		nodes = mat.node_tree.nodes
		links = mat.node_tree.links
		bsdf = nodes.get("Principled BSDF")
		finish = mesh.get("finish", "matte")
		bsdf.inputs["Metallic"].default_value = 0.72 if finish == "metal" else 0.0
		bsdf.inputs["Roughness"].default_value = 0.36 if finish == "metal" else (0.86 if finish == "canvas" else 0.72)

		if mesh.get("texture"):
			tex = nodes.new("ShaderNodeTexImage")
			tex.image = bpy.data.images.load(win_path(mesh["texture"]), check_existing=True)
			links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
		if mesh.get("normal"):
			ntex = nodes.new("ShaderNodeTexImage")
			ntex.image = bpy.data.images.load(win_path(mesh["normal"]), check_existing=True)
			ntex.image.colorspace_settings.name = "Non-Color"
			nmap = nodes.new("ShaderNodeNormalMap")
			nmap.inputs["Strength"].default_value = 0.85
			links.new(ntex.outputs["Color"], nmap.inputs["Color"])
			links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])

		obj.data.materials.append(mat)

	for tag, loc in VIEWS.get(asset["name"], [("front34", (5.0, -4.5, 2.6))]):
		camera.location = Vector(loc)
		camera.rotation_euler = (Vector((0, 0, 0)) - camera.location).to_track_quat("-Z", "Y").to_euler()
		scene.render.filepath = str(out_dir / f"{asset['name']}_{tag}.png")
		bpy.ops.render.render(write_still=True)

	for obj in objects:
		bpy.data.objects.remove(obj, do_unlink=True)
