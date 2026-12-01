import argparse
import json
import sys
from pathlib import Path

import bpy
from mathutils import Vector


def parse_args():
	arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--blend", required=True)
	parser.add_argument("--seat", nargs=3, required=True, type=float)
	parser.add_argument("--report")
	parser.add_argument("--steering-only", action="store_true")
	return parser.parse_args(arguments)


def components(obj):
	parent = list(range(len(obj.data.vertices)))

	def find(index):
		while parent[index] != index:
			parent[index] = parent[parent[index]]
			index = parent[index]
		return index

	for edge in obj.data.edges:
		left = find(edge.vertices[0])
		right = find(edge.vertices[1])
		if left != right:
			parent[right] = left
	groups = {}
	for index in range(len(parent)):
		groups.setdefault(find(index), []).append(index)
	return groups.values()


def component_row(obj, indices):
	points = [obj.matrix_world @ obj.data.vertices[index].co for index in indices]
	minimum = Vector(min(point[axis] for point in points) for axis in range(3))
	maximum = Vector(max(point[axis] for point in points) for axis in range(3))
	return {
		"object": obj.name,
		"vertices": len(indices),
		"minimum": [round(value, 3) for value in minimum],
		"maximum": [round(value, 3) for value in maximum],
		"centre": [round(value, 3) for value in (minimum + maximum) * 0.5],
		"dimensions": [round(value, 3) for value in maximum - minimum],
	}


def cockpit_candidates(seat):
	rows = []
	for obj in bpy.context.scene.objects:
		if obj.type != "MESH" or not obj.data.vertices:
			continue
		name = obj.name.lower()
		if name.startswith("preview") or "bound" in name or "collision" in name:
			continue
		if "wheelf" in name or "wheelr" in name:
			continue
		for indices in components(obj):
			if len(indices) < 6:
				continue
			row = component_row(obj, indices)
			centre = Vector(row["centre"])
			dimensions = Vector(row["dimensions"])
			if not seat.x + 5.0 <= centre.x <= seat.x + 140.0:
				continue
			if abs(centre.y - seat.y) > 60.0:
				continue
			if not seat.z + 10.0 <= centre.z <= seat.z + 110.0:
				continue
			if max(dimensions) > 100.0:
				continue
			rows.append(row)
	return sorted(rows, key=lambda row: (-row["vertices"], row["object"]))


def main():
	args = parse_args()
	bpy.ops.wm.open_mainfile(filepath=args.blend)
	candidates = cockpit_candidates(Vector(args.seat))
	if args.steering_only:
		candidates = [row for row in candidates
			if row["dimensions"][0] <= 25.0
			and 12.0 <= row["dimensions"][1] <= 50.0
			and 12.0 <= row["dimensions"][2] <= 50.0
			and abs(row["centre"][1] - args.seat[1]) <= 25.0]
	report = {
		"blend": str(Path(args.blend)),
		"seat": args.seat,
		"candidates": candidates,
	}
	text = json.dumps(report, indent=2)
	if args.report:
		Path(args.report).write_text(text + "\n", encoding="utf-8")
	print("COCKPIT_GEOMETRY=" + json.dumps(report))


if __name__ == "__main__":
	main()
