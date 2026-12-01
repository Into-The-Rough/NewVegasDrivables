import argparse
import os
import sys

import bpy
from mathutils import Matrix, Vector


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--diffuse", required=True)
	parser.add_argument("--normal", required=True)
	parser.add_argument("--output", required=True)
	return parser.parse_args(values)


def select_only(objects, active=None):
	bpy.ops.object.select_all(action="DESELECT")
	for obj in objects:
		obj.hide_set(False)
		obj.select_set(True)
	bpy.context.view_layer.objects.active = active or objects[0]


def configure_material(diffuse_path, normal_path):
	material = bpy.data.materials.new("parachute")
	material.use_nodes = True
	nodes = material.node_tree.nodes
	nodes.clear()
	output = nodes.new("ShaderNodeOutputMaterial")
	shader = nodes.new("ShaderNodeBsdfPrincipled")
	diffuse = nodes.new("ShaderNodeTexImage")
	normal = nodes.new("ShaderNodeTexImage")
	normal_map = nodes.new("ShaderNodeNormalMap")
	diffuse.name = "Diffuse"
	diffuse.image = bpy.data.images.load(diffuse_path, check_existing=False)
	normal.name = "Normal"
	normal.image = bpy.data.images.load(normal_path, check_existing=False)
	normal.image.colorspace_settings.name = "Non-Color"
	links = material.node_tree.links
	links.new(diffuse.outputs["Color"], shader.inputs["Base Color"])
	links.new(normal.outputs["Color"], normal_map.inputs["Color"])
	links.new(normal_map.outputs["Normal"], shader.inputs["Normal"])
	links.new(shader.outputs["BSDF"], output.inputs["Surface"])
	material.nif_shader.bs_shadertype = "BSShaderPPLightingProperty"
	material.nif_shader.remappable_textures = True
	material.nif_shader.z_buffer_test = True
	material.nif_shader.z_buffer_write = True
	#a canopy is visible from below, single-sided culling shows a hole
	material.use_backface_culling = False
	return material


def export_nif(filepath, objects):
	os.makedirs(os.path.dirname(filepath), exist_ok=True)
	select_only(objects, objects[0])
	result = bpy.ops.export_scene.nif(
		filepath=filepath,
		animation="GEOM_NIF",
		stripify=False,
		scale_correction=1.0,
		force_dds=True,
		use_selected=True,
		use_visible=False,
		use_renderable=False,
		use_active_collection=False,
		skin_partition=False,
		plugin_log_level="INFO",
		pyffi_log_level="WARNING",
	)
	if "FINISHED" not in result:
		raise RuntimeError(f"NIF export failed for {filepath}: {result}")


def main():
	args = parse_args()
	bpy.ops.wm.read_homefile(use_empty=True)
	scene = bpy.context.scene
	scene.niftools_scene.game = "FALLOUT_NV"
	scene.niftools_scene.scale_correction = 1.0
	bpy.ops.import_scene.fbx(filepath=args.input)
	meshes = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
	if not meshes:
		raise RuntimeError("no meshes in the fbx")
	select_only(meshes, meshes[0])
	if len(meshes) > 1:
		bpy.ops.object.join()
	canopy = bpy.context.view_layer.objects.active
	canopy.name = "Parachute"
	canopy.data.name = "Parachute_Mesh"
	#flatten the import transform into the vertices
	canopy.data.transform(canopy.matrix_world)
	canopy.matrix_world = Matrix.Identity(4)
	xs = [v.co.x for v in canopy.data.vertices]
	ys = [v.co.y for v in canopy.data.vertices]
	zs = [v.co.z for v in canopy.data.vertices]
	span = max(max(xs) - min(xs), max(ys) - min(ys))
	if span <= 0:
		raise RuntimeError("degenerate mesh")
	#target canopy span 170 game units, origin at the harness point:
	#bottom centre, so gluing the ref at the player's back hangs it right
	scale = 170.0 / span
	cx = (max(xs) + min(xs)) * 0.5 * scale
	cy = (max(ys) + min(ys)) * 0.5 * scale
	bz = min(zs) * scale
	canopy.data.transform(Matrix.Diagonal((scale, scale, scale, 1.0)))
	canopy.data.transform(Matrix.Translation((-cx, -cy, -bz)))
	canopy.data.update()
	material = configure_material(args.diffuse, args.normal)
	canopy.data.materials.clear()
	canopy.data.materials.append(material)
	zs2 = [v.co.z for v in canopy.data.vertices]
	print(f"parachute: span {span:.1f} -> 170.0, height {max(zs2):.1f}, "
		f"{len(canopy.data.vertices)} verts")
	export_nif(args.output, [canopy])


if __name__ == "__main__":
	main()
