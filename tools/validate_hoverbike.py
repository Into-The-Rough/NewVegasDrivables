import argparse
import json
import math
import os

import numpy as np

from pyffi.formats.nif import NifFormat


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


def validate_proxy(path, label, failures):
	data = load_nif(path)
	bodies = [block for block in data.get_global_iterator()
		if type(block).__name__.startswith("bhkRigidBody")]
	if len(bodies) != 1:
		failures.append(f"{label} has {len(bodies)} rigid bodies, expected one")
		return {}
	body = bodies[0]
	if not isinstance(body.shape, NifFormat.bhkListShape) \
			or len(body.shape.sub_shapes) != 4:
		failures.append(f"{label} is not the expected four-box list shape")
		return {}
	if abs(body.mass - 340.0) > 0.01 or body.motion_system != 3 \
			or body.quality_type != 5:
		failures.append(f"{label} has the wrong mass, motion system, or quality")
	for collision_filter in (body.havok_col_filter, body.havok_col_filter_copy):
		if collision_filter.layer != 1 or not collision_filter.flags_and_part_number & 0x40:
			failures.append(f"{label} is not authored spawn-inert on layer 1")
	points = []
	for child in body.shape.sub_shapes:
		if not isinstance(child, NifFormat.bhkTransformShape) \
				or not isinstance(child.shape, NifFormat.bhkBoxShape):
			failures.append(f"{label} contains a non-box child")
			continue
		centre = np.array([
			child.transform.m_14, child.transform.m_24, child.transform.m_34])
		half = np.array([
			child.shape.dimensions.x, child.shape.dimensions.y, child.shape.dimensions.z])
		points.extend((centre - half, centre + half))
	if not points:
		return {}
	points = np.array(points) * 7.0
	minimum = points.min(axis=0)
	maximum = points.max(axis=0)
	if np.max(np.abs(minimum - [-100.098, -48.450, 24.0])) > 0.1 \
			or np.max(np.abs(maximum - [100.0, 48.469, 133.162])) > 0.1:
		failures.append(f"{label} bounds are {minimum.tolist()} .. {maximum.tolist()}")
	return {"minimum": minimum.tolist(), "maximum": maximum.tolist()}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--proxy", required=True)
	parser.add_argument("--parked-proxy", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--build-report", required=True)
	parser.add_argument("--conversion-report", required=True)
	parser.add_argument("--report", required=True)
	args = parser.parse_args()
	failures = []
	skeleton = load_nif(args.skeleton)
	body = load_nif(args.body)
	proxy_bounds = validate_proxy(args.proxy, "driving proxy", failures)
	parked_proxy_bounds = validate_proxy(args.parked_proxy, "parked proxy", failures)
	if os.path.isfile(args.proxy) and os.path.isfile(args.parked_proxy):
		with open(args.proxy, "rb") as stream:
			proxy_bytes = stream.read()
		with open(args.parked_proxy, "rb") as stream:
			parked_proxy_bytes = stream.read()
		if proxy_bytes != parked_proxy_bytes:
			failures.append("driving and parked proxy assets have different geometry")
	for label, data in (("skeleton", skeleton), ("body", body)):
		if data.version != 0x14020007 or data.user_version != 11 or data.user_version_2 != 34:
			failures.append(f"{label} has unexpected FNV version fields")
	skeleton_nodes = {block.name.decode("ascii") for block in skeleton.get_global_iterator()
		if isinstance(block, NifFormat.NiAVObject) and block.name}
	required_nodes = {"skeleton", "Bip01", "Base", "RotControl", "Body",
		"HoverSeat", "HoverContactFL", "HoverContactFR", "HoverContactRL",
		"HoverContactRR", "HoverThrusterFront", "HoverThrusterRear"}
	if not required_nodes <= skeleton_nodes:
		failures.append("skeleton nodes absent: "
			+ ", ".join(sorted(required_nodes - skeleton_nodes)))
	parents = {child.name.decode("ascii"): block.name.decode("ascii")
		for block in skeleton.get_global_iterator() if isinstance(block, NifFormat.NiNode)
		for child in block.children if child and child.name}
	for name in required_nodes - {"skeleton", "Bip01", "Base", "RotControl"}:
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
				or len(rigid.shape.sub_shapes) != 4:
			failures.append("Body collision is not the expected four-box biped shape")
	if not isinstance(rot_collision, NifFormat.bhkBlendCollisionObject):
		failures.append("RotControl has no blend collision object")
	else:
		rigid = rot_collision.body
		if rot_collision.flags != 41 or not isinstance(rigid, NifFormat.bhkRigidBodyT) \
				or rigid.havok_col_filter.layer != 7 \
				or not isinstance(rigid.shape, NifFormat.bhkBoxShape):
			failures.append("RotControl collision has the wrong spell-layer box contract")
	geometry = []
	triangle_total = 0
	vertices = []
	for block in body.get_global_iterator():
		if not isinstance(block, NifFormat.NiGeometry):
			continue
		name = block.name.decode("ascii")
		triangles = block.data.num_triangles if block.data else 0
		triangle_total += triangles
		bones = [bone.name.decode("ascii") for bone in block.skin_instance.bones]
		geometry.append({"name": name, "vertices": block.data.num_vertices,
			"triangles": triangles, "bones": bones})
		vertices.extend(block.data.vertices)
		if bones != ["Body"]:
			failures.append(f"{name} is skinned to {bones}, expected Body")
	if [entry["name"] for entry in geometry] != ["HoverBikeBody"]:
		failures.append("unexpected geometry set: " + ", ".join(
			entry["name"] for entry in geometry))
	if not body.roots or body.roots[0].name.decode("ascii") != "hoverbike":
		failures.append("body root is not named hoverbike")
	if not 22000 <= triangle_total <= 25000:
		failures.append(f"body has {triangle_total} triangles, expected 22000-25000")
	if vertices:
		minimum = [min(getattr(vertex, axis) for vertex in vertices) for axis in ("x", "y", "z")]
		maximum = [max(getattr(vertex, axis) for vertex in vertices) for axis in ("x", "y", "z")]
		dimensions = [maximum[index] - minimum[index] for index in range(3)]
		if abs(minimum[2]) > 0.25:
			failures.append(f"body ground is z={minimum[2]:.3f}, expected zero")
		if not 195 <= dimensions[0] <= 205 or not 94 <= dimensions[1] <= 100 \
				or not 98 <= dimensions[2] <= 104:
			failures.append(f"body dimensions are outside the hover bike contract: {dimensions}")
		if not all(math.isfinite(value) for value in minimum + maximum):
			failures.append("body bounds are not finite")
	else:
		minimum = maximum = dimensions = []
	paths = texture_paths(body)
	expected_paths = {"textures\\drivables\\hoverbike_d.dds",
		"textures\\drivables\\hoverbike_n.dds"}
	if not expected_paths <= set(paths):
		failures.append("body texture paths are incomplete")
	dds = {}
	for filename, fourcc in (("hoverbike_d.dds", b"DXT1"), ("hoverbike_n.dds", b"DXT5")):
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
		if dds[filename]["width"] != 2048 or dds[filename]["height"] != 2048:
			failures.append(f"{filename} is not 2048x2048")
		if dds[filename]["mipmaps"] < 11:
			failures.append(f"{filename} has no complete mip chain")
	with open(args.build_report, encoding="utf-8") as stream:
		build = json.load(stream)
	if (build.get("source_objects"), build.get("source_vertices"),
		build.get("source_triangles")) != (42, 64090, 57552):
		failures.append("build report source contract changed")
	with open(args.conversion_report, encoding="utf-8") as stream:
		conversion = json.load(stream)
	if (conversion.get("geometries"), conversion.get("vertices"),
		conversion.get("triangles")) != (42, 64094, 57552):
		failures.append("DAE conversion contract changed")
	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton_nodes": sorted(skeleton_nodes),
		"geometry": geometry,
		"triangles": triangle_total,
		"bounds": {"minimum": minimum, "maximum": maximum, "dimensions": dimensions},
		"proxy_bounds": proxy_bounds,
		"parked_proxy_bounds": parked_proxy_bounds,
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
