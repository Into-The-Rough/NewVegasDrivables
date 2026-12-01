import argparse
import json
import os

from pyffi.formats.nif import NifFormat


GEOMETRY_BONES = {
	"WheelchairBody": "Body",
	"WheelchairCasterForkL": "SteerFL",
	"WheelchairCasterForkR": "SteerFR",
	"WheelchairCasterL": "WheelFL",
	"WheelchairCasterR": "WheelFR",
	"WheelchairWheelL": "WheelRL",
	"WheelchairWheelR": "WheelRR",
}


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def texture_paths(data):
	return sorted({texture.decode("ascii").lower()
		for block in data.get_global_iterator()
		if isinstance(block, NifFormat.BSShaderTextureSet)
		for texture in block.textures if texture})


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--report", required=True)
	args = parser.parse_args()
	failures = []
	skeleton = load_nif(args.skeleton)
	body = load_nif(args.body)
	for label, data in (("skeleton", skeleton), ("body", body)):
		if data.version != 0x14020007 or data.user_version != 11 or data.user_version_2 != 34:
			failures.append(f"{label} has unexpected FNV version fields")
	skeleton_nodes = {block.name.decode("ascii") for block in skeleton.get_global_iterator()
		if isinstance(block, NifFormat.NiAVObject) and block.name}
	skeleton_by_name = {block.name.decode("ascii"): block for block in skeleton.get_global_iterator()
		if isinstance(block, NifFormat.NiAVObject) and block.name}
	required_nodes = {"skeleton", "Bip01", "Base", "RotControl", "Body",
		"SteerFL", "SteerFR", "WheelFL", "WheelFR", "WheelRL", "WheelRR"}
	if not required_nodes <= skeleton_nodes:
		failures.append("skeleton nodes absent: " + ", ".join(sorted(required_nodes - skeleton_nodes)))
	parents = {child.name.decode("ascii"): block.name.decode("ascii")
		for block in skeleton.get_global_iterator() if isinstance(block, NifFormat.NiNode)
		for child in block.children if child and child.name}
	for side in ("L", "R"):
		if parents.get(f"WheelF{side}") != f"SteerF{side}":
			failures.append(f"WheelF{side} is not parented to SteerF{side}")
		wheel = skeleton_by_name.get(f"WheelF{side}")
		if wheel and abs(wheel.translation.y) > 0.1:
			failures.append(f"WheelF{side} axle is not centred under its steering pivot")
	if not any(isinstance(block, NifFormat.BSBound) for block in skeleton.get_global_iterator()):
		failures.append("skeleton has no BSBound")
	geometry = {}
	triangle_total = 0
	for block in body.get_global_iterator():
		if not isinstance(block, NifFormat.NiGeometry):
			continue
		name = block.name.decode("ascii")
		triangles = block.data.num_triangles if block.data else 0
		triangle_total += triangles
		bones = [bone.name.decode("ascii") for bone in block.skin_instance.bones]
		geometry[name] = {
			"vertices": block.data.num_vertices if block.data else 0,
			"triangles": triangles,
			"bones": bones,
		}
		if name in {"WheelchairCasterL", "WheelchairCasterR"}:
			vertices = block.data.vertices
			dimensions = [max(getattr(vertex, axis) for vertex in vertices)
				- min(getattr(vertex, axis) for vertex in vertices) for axis in ("x", "y", "z")]
			if dimensions[1] > 4.0 or abs(dimensions[0] - dimensions[2]) > 0.2:
				failures.append(f"{name} is not aligned to spin around local Y")
		expected = GEOMETRY_BONES.get(name)
		if expected and bones != [expected]:
			failures.append(f"{name} is skinned to {bones}, expected {expected}")
	if set(geometry) != set(GEOMETRY_BONES):
		failures.append("unexpected geometry set: " + ", ".join(sorted(geometry)))
	if triangle_total != 8104:
		failures.append(f"body has {triangle_total} triangles, expected 8104")
	paths = texture_paths(body)
	expected_paths = {
		"textures\\drivables\\wheelchair_d.dds",
		"textures\\drivables\\wheelchair_n.dds",
	}
	if not expected_paths <= set(paths):
		failures.append("body texture paths are incomplete")
	dds = {}
	for filename, fourcc in (("wheelchair_d.dds", b"DXT1"), ("wheelchair_n.dds", b"DXT5")):
		path = os.path.join(args.textures, filename)
		if not os.path.isfile(path):
			failures.append(f"missing {filename}")
			continue
		with open(path, "rb") as stream:
			header = stream.read(128)
		if header[:4] != b"DDS " or header[84:88] != fourcc:
			failures.append(f"{filename} has the wrong DDS format")
			continue
		dds[filename] = {
			"width": int.from_bytes(header[16:20], "little"),
			"height": int.from_bytes(header[12:16], "little"),
			"mipmaps": int.from_bytes(header[28:32], "little"),
			"fourcc": header[84:88].decode("ascii"),
		}
	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton_nodes": sorted(skeleton_nodes),
		"geometry": geometry,
		"triangles": triangle_total,
		"textures": paths,
		"dds": dds,
	}
	os.makedirs(os.path.dirname(args.report), exist_ok=True)
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
	print(json.dumps(report, indent=2))
	if failures:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
