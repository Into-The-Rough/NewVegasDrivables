import argparse
import json
import math
import os

from pyffi.formats.nif import NifFormat


GEOMETRY = {
	"PogoPainted": 240,
	"PogoMetal": 640,
	"PogoRubber": 11072,
}
TEXTURES = {
	"pogo_d.dds": (b"DXT1", 1024),
	"pogo_n.dds": (b"DXT5", 1024),
	"pogo_rubber_d.dds": (b"DXT1", 256),
	"pogo_rubber_n.dds": (b"DXT5", 256),
	"pogo_metal_d.dds": (b"DXT1", 256),
	"pogo_metal_n.dds": (b"DXT5", 256),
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
	parser.add_argument("--build-report", required=True)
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
	required_nodes = {"skeleton", "Bip01", "Base", "RotControl", "Body",
		"PogoSeat", "PogoContact", "PogoPelvis", "PogoGripL", "PogoGripR",
		"PogoFootL", "PogoFootR"}
	if not required_nodes <= skeleton_nodes:
		failures.append("skeleton nodes absent: " + ", ".join(sorted(required_nodes - skeleton_nodes)))
	parents = {child.name.decode("ascii"): block.name.decode("ascii")
		for block in skeleton.get_global_iterator() if isinstance(block, NifFormat.NiNode)
		for child in block.children if child and child.name}
	for name in ("Body", "PogoSeat", "PogoContact", "PogoPelvis", "PogoGripL",
		"PogoGripR", "PogoFootL", "PogoFootR"):
		if parents.get(name) != "RotControl":
			failures.append(f"{name} is not parented to RotControl")
	bounds = [block for block in skeleton.get_global_iterator()
		if isinstance(block, NifFormat.BSBound)]
	if len(bounds) != 1:
		failures.append(f"skeleton has {len(bounds)} BSBound blocks, expected one")
	nodes = {block.name.decode("ascii"): block for block in skeleton.get_global_iterator()
		if isinstance(block, NifFormat.NiNode) and block.name}
	body_collision = nodes.get("Body").collision_object if nodes.get("Body") else None
	rot_collision = nodes.get("RotControl").collision_object if nodes.get("RotControl") else None
	if not isinstance(body_collision, NifFormat.bhkBlendCollisionObject):
		failures.append("Body has no blend collision object")
	else:
		rigid = body_collision.body
		if body_collision.flags != 41 or not isinstance(rigid, NifFormat.bhkRigidBody) \
				or rigid.havok_col_filter.layer != 8 \
				or not isinstance(rigid.shape, NifFormat.bhkListShape) \
				or len(rigid.shape.sub_shapes) != 1:
			failures.append("Body collision has the wrong one-box biped contract")
	if not isinstance(rot_collision, NifFormat.bhkBlendCollisionObject):
		failures.append("RotControl has no blend collision object")
	else:
		rigid = rot_collision.body
		if rot_collision.flags != 41 or not isinstance(rigid, NifFormat.bhkRigidBodyT) \
				or rigid.havok_col_filter.layer != 7 \
				or not isinstance(rigid.shape, NifFormat.bhkBoxShape):
			failures.append("RotControl collision has the wrong spell-layer box contract")
	geometry = {}
	vertices = []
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
		vertices.extend(block.data.vertices)
		if name in GEOMETRY and bones != ["Body"]:
			failures.append(f"{name} is skinned to {bones}, expected Body")
	if set(geometry) != set(GEOMETRY):
		failures.append("unexpected geometry set: " + ", ".join(sorted(geometry)))
	for name, triangles in GEOMETRY.items():
		if name in geometry and geometry[name]["triangles"] != triangles:
			failures.append(f"{name} has {geometry[name]['triangles']} triangles, expected {triangles}")
	if triangle_total != 11952:
		failures.append(f"body has {triangle_total} triangles, expected 11952")
	if not body.roots or body.roots[0].name.decode("ascii") != "pogo":
		failures.append("body root is not named pogo")
	if vertices:
		minimum = [min(getattr(vertex, axis) for vertex in vertices) for axis in ("x", "y", "z")]
		maximum = [max(getattr(vertex, axis) for vertex in vertices) for axis in ("x", "y", "z")]
		dimensions = [maximum[index] - minimum[index] for index in range(3)]
		if abs(minimum[2]) > 0.15:
			failures.append(f"body ground is z={minimum[2]:.3f}, expected zero")
		if not 89.5 <= dimensions[2] <= 90.5:
			failures.append(f"body height is {dimensions[2]:.3f}, expected 90")
		if not all(math.isfinite(value) for value in minimum + maximum):
			failures.append("body bounds are not finite")
	else:
		minimum = maximum = dimensions = []
	paths = texture_paths(body)
	expected_paths = {f"textures\\drivables\\{filename}" for filename in TEXTURES}
	if not expected_paths <= set(paths):
		failures.append("body texture paths are incomplete")
	dds = {}
	for filename, (fourcc, size) in TEXTURES.items():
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
		if dds[filename]["width"] != size or dds[filename]["height"] != size:
			failures.append(f"{filename} is not {size}x{size}")
		if dds[filename]["mipmaps"] < int(math.log2(size)) + 1:
			failures.append(f"{filename} has no complete mip chain")
	with open(args.build_report, encoding="utf-8") as stream:
		build = json.load(stream)
	if build.get("source_vertices") != 5990 or build.get("source_triangles") != 11952:
		failures.append("build report source contract changed")
	if build.get("source_objects") != 20:
		failures.append("build report object contract changed")
	if not 89.5 <= build.get("dimensions", [0, 0, 0])[2] <= 90.5:
		failures.append("build report scale contract changed")
	targets = build.get("rider_targets", {})
	for name in ("pelvis", "grip_l", "grip_r", "foot_l", "foot_r"):
		point = targets.get(name)
		if not isinstance(point, list) or len(point) != 3 \
				or not all(math.isfinite(value) for value in point):
			failures.append(f"build report has no finite {name} rider target")
	if all(name in targets for name in ("grip_l", "grip_r", "foot_l", "foot_r")):
		if targets["grip_l"][1] >= 0 or targets["grip_r"][1] <= 0:
			failures.append("grip targets are not a left/right pair")
		if targets["foot_l"][1] >= 0 or targets["foot_r"][1] <= 0:
			failures.append("foot targets are not a left/right pair")
		if abs(targets["foot_l"][2] - build.get("peg_top", -999)) > 0.01 \
				or abs(targets["foot_r"][2] - build.get("peg_top", -999)) > 0.01:
			failures.append("foot targets are not on the peg surface")
	for report_name, node_name in (
		("pelvis", "PogoPelvis"), ("grip_l", "PogoGripL"),
		("grip_r", "PogoGripR"), ("foot_l", "PogoFootL"),
		("foot_r", "PogoFootR")):
		point = targets.get(report_name)
		node = nodes.get(node_name)
		if not point or not node:
			continue
		actual = [node.translation.x, node.translation.y, node.translation.z]
		if any(abs(value - wanted) > 0.01 for value, wanted in zip(actual, point)):
			failures.append(f"{node_name} does not match its build target")
	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton_nodes": sorted(skeleton_nodes),
		"geometry": geometry,
		"triangles": triangle_total,
		"bounds": {"minimum": minimum, "maximum": maximum, "dimensions": dimensions},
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
