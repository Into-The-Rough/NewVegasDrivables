import argparse
import json
import xml.etree.ElementTree as ET
from pathlib import Path


NS = {"c": "http://www.collada.org/2005/11/COLLADASchema"}
SOURCE_GEOMETRIES = 42
SOURCE_VERTICES = 64094
SOURCE_TRIANGLES = 57552
SOURCE_MINIMUM = (-0.485854, -0.50581, -1.0)
SOURCE_MAXIMUM = (0.485854, 0.50581, 1.0)


def values(source, stride):
	array = source.find("c:float_array", NS)
	if array is None or not array.text:
		raise RuntimeError(f"{source.get('id')} has no float array")
	result = [float(value) for value in array.text.split()]
	if len(result) % stride:
		raise RuntimeError(f"{source.get('id')} has a partial value")
	return [tuple(result[index:index + stride])
		for index in range(0, len(result), stride)]


def close(left, right, tolerance=0.000002):
	return all(abs(a - b) <= tolerance for a, b in zip(left, right))


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--report", required=True)
	parser.add_argument("--scale", type=float, default=100.0)
	args = parser.parse_args()
	tree = ET.parse(args.input)
	root = tree.getroot()
	unit = root.find("c:asset/c:unit", NS)
	up = root.findtext("c:asset/c:up_axis", namespaces=NS)
	if unit is None or unit.get("meter") != "0.01" or up != "Y_UP":
		raise RuntimeError("source axis or unit contract changed")
	geometries = root.findall("c:library_geometries/c:geometry", NS)
	if len(geometries) != SOURCE_GEOMETRIES:
		raise RuntimeError(f"source has {len(geometries)} geometries")
	all_positions = []
	all_normals = []
	all_uvs = []
	objects = []
	triangle_total = 0
	for geometry in geometries:
		mesh = geometry.find("c:mesh", NS)
		sources = {source.get("id"): source for source in mesh.findall("c:source", NS)}
		positions = values(sources[f"{geometry.get('id')}-positions"], 3)
		normals = values(sources[f"{geometry.get('id')}-normals"], 3)
		uvs = values(sources[f"{geometry.get('id')}-tex0"], 2)
		if not (len(positions) == len(normals) == len(uvs)):
			raise RuntimeError(f"{geometry.get('id')} does not use shared vertex indices")
		polylist = mesh.find("c:polylist", NS)
		if polylist is None or any(int(item.get("offset", "0")) != 0
				for item in polylist.findall("c:input", NS)):
			raise RuntimeError(f"{geometry.get('id')} has unsupported indices")
		vcount = [int(value) for value in polylist.findtext("c:vcount", namespaces=NS).split()]
		if any(value != 3 for value in vcount):
			raise RuntimeError(f"{geometry.get('id')} is not triangulated")
		indices = [int(value) for value in polylist.findtext("c:p", namespaces=NS).split()]
		if len(indices) != len(vcount) * 3 or max(indices, default=-1) >= len(positions):
			raise RuntimeError(f"{geometry.get('id')} has malformed faces")
		objects.append((geometry.get("id"), len(all_positions), indices))
		all_positions.extend(positions)
		all_normals.extend(normals)
		all_uvs.extend(uvs)
		triangle_total += len(vcount)
	if len(all_positions) != SOURCE_VERTICES or triangle_total != SOURCE_TRIANGLES:
		raise RuntimeError(
			f"source changed: {len(all_positions)} vertices, {triangle_total} triangles")
	minimum = tuple(min(point[axis] for point in all_positions) for axis in range(3))
	maximum = tuple(max(point[axis] for point in all_positions) for axis in range(3))
	if not close(minimum, SOURCE_MINIMUM) or not close(maximum, SOURCE_MAXIMUM):
		raise RuntimeError(f"source bounds changed: {minimum} {maximum}")
	output = Path(args.output)
	output.parent.mkdir(parents=True, exist_ok=True)
	with output.open("w", encoding="ascii", newline="\n") as stream:
		stream.write("# DrivablesNVSE hover bike conversion\n")
		for x, y, z in all_positions:
			stream.write(f"v {-z * args.scale:.8f} {-x * args.scale:.8f} "
				f"{(y - minimum[1]) * args.scale:.8f}\n")
		for u, v in all_uvs:
			stream.write(f"vt {u:.8f} {v:.8f}\n")
		for x, y, z in all_normals:
			stream.write(f"vn {-z:.8f} {-x:.8f} {y:.8f}\n")
		for name, offset, indices in objects:
			stream.write(f"o {name}\nusemtl HovMat\n")
			for index in range(0, len(indices), 3):
				corners = [offset + indices[index + corner] + 1 for corner in range(3)]
				stream.write("f " + " ".join(f"{value}/{value}/{value}"
					for value in corners) + "\n")
	report = {
		"source": args.input,
		"geometries": len(geometries),
		"vertices": len(all_positions),
		"triangles": triangle_total,
		"source_minimum": minimum,
		"source_maximum": maximum,
		"output_minimum": (-args.scale, -maximum[0] * args.scale, 0.0),
		"output_maximum": (args.scale, -minimum[0] * args.scale,
			(maximum[1] - minimum[1]) * args.scale),
		"scale": args.scale,
	}
	Path(args.report).parent.mkdir(parents=True, exist_ok=True)
	Path(args.report).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
