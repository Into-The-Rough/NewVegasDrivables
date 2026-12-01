import argparse
import json
import math
import os

from pyffi.formats.nif import NifFormat


ROOT_NAME = "Scene Root"
ANIMATED_BONES = (
	"CG", "Pelvis", "Spine", "Spine1", "Spine2", "Neck", "Neck1",
	"Neck2", "Head", "Ear L", "Ear R", "Jaw",
	"L Clavicle", "L UpperArm", "L Forearm", "L Hand", "L Finger0",
	"R Clavicle", "R UpperArm", "R Forearm", "R Hand", "R Finger0",
	"L Thigh", "L Calf", "L HorseLink", "L Foot", "L Toe0",
	"R Thigh", "R Calf", "R HorseLink", "R Foot", "R Toe0",
	"Tail01", "Tail02", "Tail03", "Tail04", "Tail05",
)
SOCKETS = {
	"Saddle": (36.698802, 0.0, 111.688605),
	"MountPoint": (37.660860181, 0.000181783, 62.698050359),
	"StirrupL": (32.179899906, -21.349871165, 67.281228315),
	"StirrupR": (32.454420117, 22.820437451, 67.566823121),
}
GEOMETRY = {
	"Horse Body": (5588, 8760, "horse_body"),
	"Horse Eyes": (290, 544, "horse_eye"),
	"Horse Mane1": (1863, 2360, "horse_hair"),
	"Horse Tail": (2307, 2119, "horse_hair"),
	"Saddle": (7635, 8774, "horse_saddle"),
	"Reins Head": (2038, 1918, "horse_saddle"),
	"Tether Lead": (96, 120, "horse_saddle"),
}
ALPHA_GEOMETRY = {"Horse Mane1", "Horse Tail"}
EXPECTED_BOUNDS = {
	"minimum": (-70.26663, -29.26031, 0.0),
	"maximum": (102.01905, 29.32338, 142.02612),
	"dimensions": (172.28568, 58.58368, 142.02612),
}
SOCKET_BASIS = (
	(0.0, 0.0, 1.0),
	(1.0, 0.0, 0.0),
	(0.0, 1.0, 0.0),
)
CLIPS = {
	"idle": ("HAP_Horse_Idle.kf", "HAP_Horse_Idle", 101, 3.3333333, True, 40.0),
	"walk": ("HAP_Horse_Walk_IP.kf", "HAP_Horse_Walk_IP", 33, 1.0666667, True, 40.0),
	"neigh": ("HAP_Horse_Neigh.kf", "HAP_Horse_Neigh", 53, 1.7333333, False, 60.0),
	"idle_head_shake": ("HAP_Horse_Idle_Head_Shake.kf",
		"HAP_Horse_Idle_Head_Shake", 81, 2.6666667, False, 40.0),
	"idle_look": ("HAP_Horse_Idle_Look.kf", "HAP_Horse_Idle_Look",
		101, 3.3333333, False, 40.0),
	"idle_look_opp": ("HAP_Horse_Idle_Look_Opp.kf", "HAP_Horse_Idle_Look_Opp",
		101, 3.3333333, False, 40.0),
	"idle_step": ("HAP_Horse_Idle_Step.kf", "HAP_Horse_Idle_Step",
		156, 5.1666667, False, 40.0),
}
DDS = {
	"horse_body_d.dds": (b"DXT1", 4096, 4096),
	"horse_body_n.dds": (b"DXT5", 4096, 4096),
	"horse_eye_d.dds": (b"DXT1", 1024, 1024),
	"horse_eye_n.dds": (b"DXT5", 1024, 1024),
	"horse_hair_d.dds": (b"DXT5", 1024, 1024),
	"horse_hair_n.dds": (b"DXT5", 1024, 1024),
	"horse_saddle_d.dds": (b"DXT1", 2048, 2048),
	"horse_saddle_n.dds": (b"DXT5", 2048, 2048),
}


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def name(value):
	return value.decode("ascii") if isinstance(value, bytes) else str(value)


def close(actual, expected, tolerance=0.001):
	return abs(actual - expected) <= tolerance


def vector(value):
	return [float(getattr(value, axis)) for axis in "xyz"]


def quaternion(value):
	return [float(value.w), float(value.x), float(value.y), float(value.z)]


def rotation_angle(first, second):
	left = quaternion(first)
	right = quaternion(second)
	denominator = math.sqrt(sum(value * value for value in left)
		* sum(value * value for value in right))
	if denominator == 0:
		return math.inf
	dot = abs(sum(a * b for a, b in zip(left, right))) / denominator
	return math.degrees(2.0 * math.acos(max(0.0, min(1.0, dot))))


def validate_version(label, data, failures):
	if (data.version, data.user_version, data.user_version_2) != (0x14020007, 11, 34):
		failures.append(f"{label} has unexpected FNV version fields")


def identity_transform(node, label, failures):
	if not close(node.scale, 1.0, 0.0001):
		failures.append(f"{label} scale is {node.scale}, expected 1")
	if any(abs(value) > 0.0001 for value in vector(node.translation)):
		failures.append(f"{label} has non-zero root translation")
	rotation = node.rotation.as_list()
	for row in range(3):
		for column in range(3):
			expected = 1.0 if row == column else 0.0
			if not close(rotation[row][column], expected, 0.0001):
				failures.append(f"{label} has non-identity root rotation")
				return


def validate_skeleton(data, failures):
	validate_version("skeleton", data, failures)
	if len(data.roots) != 1 or not isinstance(data.roots[0], NifFormat.BSFadeNode):
		failures.append("skeleton must contain one BSFadeNode root")
		return {}
	root = data.roots[0]
	if name(root.name) != ROOT_NAME:
		failures.append(f"skeleton root is {name(root.name)!r}, expected {ROOT_NAME!r}")
	identity_transform(root, "skeleton root", failures)
	blocks = list(data.get_global_iterator())
	nodes = {name(block.name): block for block in blocks
		if isinstance(block, NifFormat.NiNode) and block.name}
	required = set(ANIMATED_BONES) | set(SOCKETS) | {ROOT_NAME}
	if not required <= set(nodes):
		failures.append("skeleton nodes absent: " + ", ".join(sorted(required - set(nodes))))
	parents = {name(child.name): name(parent.name)
		for parent in nodes.values() for child in parent.children if child and child.name}
	for socket in SOCKETS:
		if parents.get(socket) != "Spine1":
			failures.append(f"{socket} is not parented to Spine1")
	bound_blocks = [block for block in blocks if isinstance(block, NifFormat.BSBound)]
	bound_report = {}
	if len(bound_blocks) != 1:
		failures.append(f"skeleton has {len(bound_blocks)} BSBound blocks, expected 1")
	else:
		bound = bound_blocks[0]
		bound_report = {"center": vector(bound.center), "half_extents": vector(bound.dimensions)}
		expected_centre = [(low + high) * 0.5 for low, high in zip(
			EXPECTED_BOUNDS["minimum"], EXPECTED_BOUNDS["maximum"])]
		expected_half = [value * 0.5 for value in EXPECTED_BOUNDS["dimensions"]]
		if any(not close(a, b, 0.05) for a, b in zip(bound_report["center"], expected_centre)):
			failures.append(f"BSBound centre is wrong: {bound_report['center']!r}")
		if any(not close(a, b, 0.05) for a, b in zip(bound_report["half_extents"], expected_half)):
			failures.append(f"BSBound half-extents are wrong: {bound_report['half_extents']!r}")
	socket_report = {}
	for socket, expected in SOCKETS.items():
		if socket not in nodes:
			continue
		matrix = nodes[socket].get_transform(relative_to=root).as_list()
		position = matrix[3][:3]
		basis = [row[:3] for row in matrix[:3]]
		socket_report[socket] = {"world": position, "basis": basis}
		if any(not close(a, b, 0.002) for a, b in zip(position, expected)):
			failures.append(f"{socket} world position is wrong: {position!r}")
		if any(not close(basis[row][column], SOCKET_BASIS[row][column], 0.0005)
			for row in range(3) for column in range(3)):
			failures.append(f"{socket} has the wrong Unity-to-FNV basis")
	if "Head" in nodes and "Tail05" in nodes:
		head_x = nodes["Head"].get_transform(relative_to=root).m_41
		tail_x = nodes["Tail05"].get_transform(relative_to=root).m_41
		if head_x < 50.0 or tail_x > -20.0:
			failures.append(f"horse skeleton is not +X forward: head={head_x}, tail={tail_x}")
	return {"nodes": sorted(nodes), "bound": bound_report, "sockets": socket_report}


def shader_paths(shape):
	shader = next((prop for prop in shape.properties
		if isinstance(prop, NifFormat.BSShaderPPLightingProperty)), None)
	if not shader or not shader.texture_set:
		return None, []
	return shader, [name(texture).lower() for texture in shader.texture_set.textures if texture]


def validate_body(data, skeleton_nodes, failures):
	validate_version("body", data, failures)
	if len(data.roots) != 1 or type(data.roots[0]) is not NifFormat.NiNode:
		failures.append("body must contain one NiNode root")
		return {}
	root = data.roots[0]
	if name(root.name) != ROOT_NAME:
		failures.append(f"body root is {name(root.name)!r}, expected {ROOT_NAME!r}")
	identity_transform(root, "body root", failures)
	shapes = {name(block.name): block for block in data.get_global_iterator()
		if isinstance(block, NifFormat.NiGeometry)}
	if set(shapes) != set(GEOMETRY):
		failures.append("unexpected geometry set: " + ", ".join(sorted(shapes)))
	points = []
	report = {}
	texture_paths = set()
	for geometry_name, expected in GEOMETRY.items():
		shape = shapes.get(geometry_name)
		if not shape:
			continue
		vertices, triangles, texture_stem = expected
		entry = {
			"vertices": shape.data.num_vertices if shape.data else 0,
			"triangles": shape.data.num_triangles if shape.data else 0,
			"skin_bones": len(shape.skin_instance.bones) if shape.skin_instance else 0,
			"partitions": [],
		}
		report[geometry_name] = entry
		if (entry["vertices"], entry["triangles"]) != (vertices, triangles):
			failures.append(f"{geometry_name} topology changed: "
				f"{entry['vertices']} vertices/{entry['triangles']} triangles")
		if (not shape.skin_instance
			or not isinstance(shape.skin_instance, NifFormat.BSDismemberSkinInstance)):
			failures.append(f"{geometry_name} has no BSDismemberSkinInstance")
			continue
		if shape.skin_instance.skeleton_root is not root:
			actual = name(shape.skin_instance.skeleton_root.name)
			failures.append(f"{geometry_name} skin root is {actual!r}, expected body root")
		bones = [name(bone.name) for bone in shape.skin_instance.bones]
		if not set(bones) <= set(skeleton_nodes):
			failures.append(f"{geometry_name} uses bones absent from skeleton")
		partition = shape.skin_instance.skin_partition
		if not partition:
			failures.append(f"{geometry_name} has no skin partition")
		else:
			for part in partition.skin_partition_blocks:
				part_report = {"vertices": part.num_vertices, "triangles": part.num_triangles,
					"bones": part.num_bones, "weights_per_vertex": part.num_weights_per_vertex}
				entry["partitions"].append(part_report)
				if part.num_bones > 18 or part.num_weights_per_vertex > 4:
					failures.append(f"{geometry_name} exceeds FNV skin partition limits")
				if part.has_vertex_weights:
					for index in range(part.num_vertices):
						total = sum(part.vertex_weights[index][weight]
							for weight in range(part.num_weights_per_vertex))
						if not close(total, 1.0, 0.002):
							failures.append(f"{geometry_name} has a non-normalized skin weight row")
							break
		shader, paths = shader_paths(shape)
		texture_paths.update(paths)
		expected_paths = {
			f"textures\\drivables\\hap_horse\\{texture_stem}_d.dds",
			f"textures\\drivables\\hap_horse\\{texture_stem}_n.dds",
		}
		if not shader or not expected_paths <= set(paths):
			failures.append(f"{geometry_name} has wrong shader texture paths: {paths!r}")
		elif not shader.shader_flags.sf_skinned:
			failures.append(f"{geometry_name} shader is not marked skinned")
		alpha_properties = [prop for prop in shape.properties
			if isinstance(prop, NifFormat.NiAlphaProperty)]
		has_alpha = bool(alpha_properties)
		if has_alpha != (geometry_name in ALPHA_GEOMETRY):
			failures.append(f"{geometry_name} alpha-test property is wrong")
		elif has_alpha and (len(alpha_properties) != 1
			or alpha_properties[0].threshold != 128
			or int(alpha_properties[0].flags) & 0x201 != 0x200):
			failures.append(f"{geometry_name} alpha-test cutoff is not 0.5")
		if (not close(shape.scale, 1.0, 0.0001)
			or any(abs(value) > 0.0001 for value in vector(shape.translation))):
			failures.append(f"{geometry_name} has an unbaked transform")
		if bool(int(shape.flags) & 1) != (geometry_name == "Tether Lead"):
			failures.append(f"{geometry_name} has the wrong default visibility")
		points.extend(vector(vertex) for vertex in shape.data.vertices)
	minimum = [min(point[axis] for point in points) for axis in range(3)] if points else []
	maximum = [max(point[axis] for point in points) for axis in range(3)] if points else []
	dimensions = [high - low for low, high in zip(minimum, maximum)]
	for label, actual in (("minimum", minimum), ("maximum", maximum), ("dimensions", dimensions)):
		if actual and any(not close(a, b, 0.05) for a, b in zip(actual, EXPECTED_BOUNDS[label])):
			failures.append(f"body world {label} is wrong: {actual!r}")
	return {"geometry": report, "bounds": {"minimum": minimum,
		"maximum": maximum, "dimensions": dimensions}, "textures": sorted(texture_paths)}


def validate_kf(label, data, cg_rest, failures):
	validate_version(label, data, failures)
	filename, sequence_name, frames, duration, loop, adjacent_limit = CLIPS[label]
	if len(data.roots) != 1 or not isinstance(data.roots[0], NifFormat.NiControllerSequence):
		failures.append(f"{label} KF must contain one NiControllerSequence")
		return {}
	sequence = data.roots[0]
	if name(sequence.name) != sequence_name:
		failures.append(f"{label} sequence is {name(sequence.name)!r}")
	expected_cycle = (NifFormat.CycleType.CYCLELOOP if loop
		else NifFormat.CycleType.CYCLECLAMP)
	if sequence.cycle_type != expected_cycle:
		failures.append(f"{label} sequence has the wrong cycle type")
	if not close(sequence.start_time, 0.0) or not close(sequence.stop_time, duration, 0.0001):
		failures.append(f"{label} sequence duration is wrong")
	links = {name(link.get_node_name()): link for link in sequence.controlled_blocks}
	if set(links) != set(ANIMATED_BONES) or len(links) != len(sequence.controlled_blocks):
		failures.append(f"{label} controls do not exactly match the 37 horse bones")
	endpoint = []
	adjacent = []
	root_keys = None
	for bone_name, link in links.items():
		if link.priority != 50:
			failures.append(f"{label}/{bone_name} priority is {link.priority}, expected 50")
		interpolator = link.interpolator
		if not isinstance(interpolator, NifFormat.NiTransformInterpolator) or not interpolator.data:
			failures.append(f"{label}/{bone_name} has no transform data")
			continue
		transform = interpolator.data
		if transform.num_rotation_keys != frames or len(transform.quaternion_keys) != frames:
			failures.append(f"{label}/{bone_name} has the wrong rotation key count")
			continue
		if transform.scales.num_keys:
			failures.append(f"{label}/{bone_name} contains animated scale")
		if bone_name == "CG":
			if transform.translations.num_keys != frames:
				failures.append(f"{label}/CG has the wrong translation key count")
			else:
				root_keys = transform.translations.keys
		elif transform.translations.num_keys:
			failures.append(f"{label}/{bone_name} contains non-root translation")
		keys = transform.quaternion_keys
		if not close(keys[0].time, 0.0) or not close(keys[-1].time, duration, 0.0001):
			failures.append(f"{label}/{bone_name} rotation key times are wrong")
		for key in keys:
			values = quaternion(key.value)
			if not all(math.isfinite(value) for value in values):
				failures.append(f"{label}/{bone_name} has non-finite rotation keys")
				break
		endpoint.append((rotation_angle(keys[0].value, keys[-1].value), bone_name))
		adjacent.extend((rotation_angle(first.value, second.value), bone_name, index)
			for index, (first, second) in enumerate(zip(keys, keys[1:])))
	maximum_endpoint = max(endpoint, default=(math.inf, ""))
	maximum_adjacent = max(adjacent, default=(math.inf, "", -1))
	if loop and maximum_endpoint[0] > 0.1:
		failures.append(f"{label} loop endpoint differs by {maximum_endpoint[0]:.3f} degrees "
			f"on {maximum_endpoint[1]}")
	if maximum_adjacent[0] > adjacent_limit:
		failures.append(f"{label} has a {maximum_adjacent[0]:.3f}-degree one-frame jump "
			f"on {maximum_adjacent[1]}")
	root_report = {}
	if root_keys:
		values = [vector(key.value) for key in root_keys]
		minimum = [min(point[axis] for point in values) for axis in range(3)]
		maximum = [max(point[axis] for point in values) for axis in range(3)]
		spans = [high - low for low, high in zip(minimum, maximum)]
		endpoint_distance = math.sqrt(sum((a - b) ** 2
			for a, b in zip(values[0], values[-1])))
		root_report = {"minimum": minimum, "maximum": maximum, "spans": spans,
			"endpoint_distance": endpoint_distance}
		if loop and endpoint_distance > 0.01:
			failures.append(f"{label} CG translation does not close")
		if max(abs(point[0] - cg_rest[0]) for point in values) > 0.01 \
			or max(abs(point[1] - cg_rest[1]) for point in values) > 0.01:
			failures.append(f"{label} CG has horizontal world motion")
		if label == "idle" and max(spans) > 0.01:
			failures.append(f"idle CG moves by {max(spans):.3f} units")
		if label == "walk" and not (4.0 <= spans[2] <= 8.0):
			failures.append(f"walk CG vertical bob is {spans[2]:.3f} units")
	text_keys = []
	if sequence.text_keys:
		text_keys = [(key.time, name(key.value)) for key in sequence.text_keys.text_keys]
	if (len(text_keys) != 2 or text_keys[0][1] != "start" or text_keys[1][1] != "end"
		or not close(text_keys[0][0], 0.0)
		or not close(text_keys[1][0], duration, 0.0001)):
		failures.append(f"{label} text keys are wrong: {text_keys!r}")
	return {
		"sequence": name(sequence.name), "frames": frames, "duration": sequence.stop_time,
		"maximum_endpoint_rotation_degrees": maximum_endpoint[0],
		"endpoint_rotation_bone": maximum_endpoint[1],
		"maximum_adjacent_rotation_degrees": maximum_adjacent[0],
		"adjacent_rotation_bone": maximum_adjacent[1],
		"adjacent_rotation_frame": maximum_adjacent[2],
		"cg_translation": root_report,
	}


def validate_dds(texture_root, failures):
	report = {}
	for filename, (fourcc, width, height) in DDS.items():
		path = os.path.join(texture_root, filename)
		if not os.path.isfile(path):
			failures.append(f"missing {filename}")
			continue
		with open(path, "rb") as stream:
			header = stream.read(128)
		actual = {
			"width": int.from_bytes(header[16:20], "little") if len(header) >= 20 else 0,
			"height": int.from_bytes(header[12:16], "little") if len(header) >= 16 else 0,
			"mipmaps": int.from_bytes(header[28:32], "little") if len(header) >= 32 else 0,
			"fourcc": header[84:88].decode("ascii", errors="replace") if len(header) >= 88 else "",
		}
		report[filename] = actual
		if (header[:4] != b"DDS " or header[84:88] != fourcc
			or actual["width"] != width or actual["height"] != height
			or actual["mipmaps"] <= 1):
			failures.append(f"{filename} has an unexpected DDS header: {actual!r}")
	return report


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--output-root", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--report", required=True)
	args = parser.parse_args()
	failures = []
	skeleton = load_nif(os.path.join(args.output_root, "skeleton.nif"))
	body = load_nif(os.path.join(args.output_root, "horse.nif"))
	skeleton_report = validate_skeleton(skeleton, failures)
	body_report = validate_body(body, skeleton_report.get("nodes", []), failures)
	nodes = {name(block.name): block for block in skeleton.get_global_iterator()
		if isinstance(block, NifFormat.NiNode) and block.name}
	cg_rest = vector(nodes["CG"].get_transform(relative_to=skeleton.roots[0]).get_translation())
	clip_report = {}
	for label, (filename, _, _, _, _, _) in CLIPS.items():
		clip = load_nif(os.path.join(args.output_root, filename))
		clip_report[label] = validate_kf(label, clip, cg_rest, failures)
	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton": skeleton_report,
		"body": body_report,
		"clips": clip_report,
		"dds": validate_dds(args.textures, failures),
	}
	report["passed"] = not failures
	os.makedirs(os.path.dirname(args.report), exist_ok=True)
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
	print(json.dumps(report, indent=2))
	if failures:
		raise SystemExit(1)


if __name__ == "__main__":
	main()
