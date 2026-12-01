import argparse
import json
import math
import os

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
	#the rider's hand and foot sockets come from add_hopper_rider_sockets.py after a rig rebuild
	sockets = ("DrvGripL", "DrvGripR", "DrvFootrestL", "DrvFootrestR")
	required_nodes = {"skeleton", "Bip01", "Base", "RotControl", "Body",
		"HopperSeat", "HopperContact", *sockets}
	if not required_nodes <= skeleton_nodes:
		failures.append("skeleton nodes absent: " + ", ".join(sorted(required_nodes - skeleton_nodes)))
	parents = {child.name.decode("ascii"): block.name.decode("ascii")
		for block in skeleton.get_global_iterator() if isinstance(block, NifFormat.NiNode)
		for child in block.children if child and child.name}
	for name in ("Body", "HopperSeat", "HopperContact", *sockets):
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
		body_rigid = body_collision.body
		if body_collision.flags != 41 or not isinstance(body_rigid, NifFormat.bhkRigidBody):
			failures.append("Body collision has the wrong object or rigid-body contract")
		elif body_rigid.havok_col_filter.layer != 8 \
				or not isinstance(body_rigid.shape, NifFormat.bhkListShape) \
				or len(body_rigid.shape.sub_shapes) != 3:
			failures.append("Body collision is not the expected three-box biped shape")
	if not isinstance(rot_collision, NifFormat.bhkBlendCollisionObject):
		failures.append("RotControl has no blend collision object")
	else:
		rot_rigid = rot_collision.body
		if rot_collision.flags != 41 or not isinstance(rot_rigid, NifFormat.bhkRigidBodyT) \
				or rot_rigid.havok_col_filter.layer != 7 \
				or not isinstance(rot_rigid.shape, NifFormat.bhkBoxShape):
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
	if [entry["name"] for entry in geometry] != ["HopperBody"]:
		failures.append("unexpected geometry set: " + ", ".join(entry["name"] for entry in geometry))
	if not body.roots or body.roots[0].name.decode("ascii") != "hopper":
		failures.append("body root is not named hopper")
	if not 9000 <= triangle_total <= 14000:
		failures.append(f"body has {triangle_total} triangles, expected 9000-14000")
	if vertices:
		minimum = [min(getattr(vertex, axis) for vertex in vertices) for axis in ("x", "y", "z")]
		maximum = [max(getattr(vertex, axis) for vertex in vertices) for axis in ("x", "y", "z")]
		dimensions = [maximum[index] - minimum[index] for index in range(3)]
		if abs(minimum[2]) > 0.15:
			failures.append(f"body ground is z={minimum[2]:.3f}, expected zero")
		if not 64.0 <= dimensions[2] <= 76.0:
			failures.append(f"body height is {dimensions[2]:.3f}, expected 64-76")
		if not all(math.isfinite(value) for value in minimum + maximum):
			failures.append("body bounds are not finite")
	else:
		minimum = maximum = dimensions = []
	paths = texture_paths(body)
	expected_paths = {"textures\\drivables\\hopper_d.dds", "textures\\drivables\\hopper_n.dds"}
	if not expected_paths <= set(paths):
		failures.append("body texture paths are incomplete")
	dds = {}
	for filename, fourcc in (("hopper_d.dds", b"DXT1"), ("hopper_n.dds", b"DXT5")):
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
		if dds[filename]["width"] != 1024 or dds[filename]["height"] != 1024:
			failures.append(f"{filename} is not 1024x1024")
		if dds[filename]["mipmaps"] < 10:
			failures.append(f"{filename} has no complete mip chain")
	with open(args.build_report, encoding="utf-8") as stream:
		build = json.load(stream)
	if build.get("source_vertices") != 151598 or build.get("source_triangles") != 274283:
		failures.append("build report source contract changed")
	if (build.get("source_components"), build.get("retained_components"),
		build.get("retained_source_triangles")) != (297, 219, 221473):
		failures.append("build report extraction contract changed")
	if build.get("repaired_holes") != 6 or build.get("repair_faces") != 4:
		failures.append("packaging cutout repair contract changed")
	if not 26.5 <= build.get("ball_radius", 0) <= 28.0:
		failures.append("fitted inner ball radius is out of range")
	uv_contract = {}
	centre = build.get("ball_centre", [])
	for block in body.get_global_iterator():
		if not isinstance(block, NifFormat.NiGeometry) or not block.data:
			continue
		if len(centre) != 3 or block.data.num_uv_sets != 1 \
				or len(block.data.uv_sets[0]) != block.data.num_vertices:
			failures.append(f"{block.name!r} has no complete spherical UV set")
			continue
		max_u_error = 0.0
		max_v_error = 0.0
		for vertex, uv in zip(block.data.vertices, block.data.uv_sets[0]):
			x = vertex.x - centre[0]
			y = vertex.y - centre[1]
			z = vertex.z - centre[2]
			length = max(math.sqrt(x * x + y * y + z * z), 0.0001)
			expected_u = math.atan2(y, x) / (2.0 * math.pi) + 0.5
			expected_v = 0.5 - math.asin(max(-1.0, min(1.0, z / length))) / math.pi
			max_u_error = max(max_u_error,
				abs((uv.u - expected_u + 0.5) % 1.0 - 0.5))
			max_v_error = max(max_v_error, abs(uv.v - expected_v))
		uv_contract[block.name.decode("ascii")] = {
			"max_u_error": max_u_error,
			"max_v_error": max_v_error,
		}
		if max_u_error > 0.002 or max_v_error > 0.002:
			failures.append(f"{block.name!r} no longer uses the spherical UV contract")
	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton_nodes": sorted(skeleton_nodes),
		"geometry": geometry,
		"triangles": triangle_total,
		"bounds": {"minimum": minimum, "maximum": maximum, "dimensions": dimensions},
		"textures": paths,
		"dds": dds,
		"uv_contract": uv_contract,
	}
	os.makedirs(os.path.dirname(args.report), exist_ok=True)
	with open(args.report, "w", encoding="utf-8") as stream:
		json.dump(report, stream, indent=2)
	print(json.dumps(report, indent=2))
	if failures:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
