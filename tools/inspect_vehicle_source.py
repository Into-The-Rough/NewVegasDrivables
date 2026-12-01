import argparse
import json
import sys
from pathlib import Path

import bpy
from mathutils import Vector


def arguments():
	args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--report", required=True)
	return parser.parse_args(args)


def import_scene(path):
	ext = path.suffix.lower()
	if ext == ".dae":
		return bpy.ops.wm.collada_import(filepath=str(path))
	if ext == ".fbx":
		return bpy.ops.wm.fbx_import(filepath=str(path))
	if ext in {".glb", ".gltf"}:
		return bpy.ops.import_scene.gltf(filepath=str(path))
	raise RuntimeError(f"unsupported source format: {ext}")


def components(obj):
	mesh = obj.data
	parent = list(range(len(mesh.vertices)))

	def find(index):
		while parent[index] != index:
			parent[index] = parent[parent[index]]
			index = parent[index]
		return index

	def union(left, right):
		left, right = find(left), find(right)
		if left != right:
			parent[right] = left

	for edge in mesh.edges:
		union(*edge.vertices)
	groups = {}
	for vertex in mesh.vertices:
		groups.setdefault(find(vertex.index), []).append(obj.matrix_world @ vertex.co)
	result = []
	for points in groups.values():
		minimum = Vector(min(point[i] for point in points) for i in range(3))
		maximum = Vector(max(point[i] for point in points) for i in range(3))
		result.append({
			"vertices": len(points),
			"minimum": list(minimum),
			"maximum": list(maximum),
			"centre": list((minimum + maximum) * 0.5),
			"dimensions": list(maximum - minimum),
		})
	result.sort(key=lambda item: item["vertices"], reverse=True)
	return result


def main():
	args = arguments()
	path = Path(args.input)
	bpy.ops.wm.read_factory_settings(use_empty=True)
	result = import_scene(path)
	if result != {"FINISHED"}:
		raise RuntimeError(f"import failed: {result}")
	meshes = []
	all_points = []
	for obj in bpy.context.scene.objects:
		if obj.type != "MESH":
			continue
		mesh = obj.data
		mesh.calc_loop_triangles()
		world_points = [obj.matrix_world @ vertex.co for vertex in mesh.vertices]
		all_points.extend(world_points)
		meshes.append({
			"name": obj.name,
			"vertices": len(mesh.vertices),
			"triangles": len(mesh.loop_triangles),
			"materials": [slot.material.name if slot.material else None for slot in obj.material_slots],
			"components": components(obj),
		})
	minimum = Vector(min(point[i] for point in all_points) for i in range(3))
	maximum = Vector(max(point[i] for point in all_points) for i in range(3))
	report = {
		"source": str(path),
		"minimum": list(minimum),
		"maximum": list(maximum),
		"dimensions": list(maximum - minimum),
		"meshes": meshes,
		"materials": [{
			"name": material.name,
			"images": [node.image.filepath for node in material.node_tree.nodes
				if node.type == "TEX_IMAGE" and node.image]
		} for material in bpy.data.materials if material.use_nodes],
	}
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
