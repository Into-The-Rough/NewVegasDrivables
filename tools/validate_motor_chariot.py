import argparse
import json
import math
import os

from pyffi.formats.nif import NifFormat

from build_fleet_punctures import selected
from build_truck_puncture import validate_wheel


SOURCE_VERTICES = 11764
SOURCE_TRIANGLES = 12524
LENGTH_RANGE = (402.0, 406.0)
WIDTH = 160.42
HEIGHT = 108.41
WHEEL_RADII = {"front": 27.55, "rear": 27.02, "cart": 25.21}
WHEEL_NODES = ("WheelFL", "WheelFR", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R")
FX_SIDES = ("FL", "FR", "RL", "RR", "R2L", "R2R")
TEXTURES = {
	"motor_chariot_cart_d.dds": (b"DXT1", 1024),
	"motor_chariot_cart_n.dds": (b"DXT5", 1024),
	"motor_chariot_tyres_d.dds": (b"DXT1", 1024),
	"motor_chariot_tyres_n.dds": (b"DXT5", 1024),
	"motor_chariot_wood_n.dds": (b"DXT5", 512),
}
VANILLA_TEXTURES = {
	"textures\\vehicles\\motorcycle01.dds",
	"textures\\vehicles\\motorcycle01_n.dds",
	"textures\\clutter\\skeleton\\brahminskeleton.dds",
	"textures\\clutter\\skeleton\\brahminskeleton_n.dds",
	"textures\\creatures\\brahmin\\brahmin.dds",
	"textures\\creatures\\brahmin\\brahmin_n.dds",
	"textures\\dungeons\\utility\\utilitywalkways01.dds",
	"textures\\dungeons\\utility\\utilitywalkways01_n.dds",
	"textures\\architecture\\wasteland\\nvjacobstownwall.dds",
	"textures\\drivables\\motorcycle\\fallout_moto_d.dds",
	"textures\\drivables\\motorcycle\\fallout_moto_n.dds",
	"textures\\effects\\shinydull_e.dds",
	"textures\\drivables\\motorcycle\\fallout_moto_m.dds",
}
MOTO = "textures\\drivables\\motorcycle\\fallout_moto_d.dds"
BRAHMIN = "textures\\creatures\\brahmin\\brahmin.dds"


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def name_of(block):
	return block.name.decode("ascii") if block.name else ""


def texture_paths(data):
	return sorted({texture.decode("ascii").lower()
		for block in data.get_global_iterator()
		if isinstance(block, NifFormat.BSShaderTextureSet)
		for texture in block.textures if texture})


def check_skeleton(skeleton, failures):
	nodes = {name_of(block): block for block in skeleton.get_global_iterator()
		if isinstance(block, NifFormat.NiAVObject) and block.name}
	required = {"skeleton", "Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR",
		"SteerAlignL", "SteerAlignR", "ChariotStand", "ChariotPelvis", "ChariotGripL", "ChariotGripR",
		"ChariotFootL", "ChariotFootR", *WHEEL_NODES}
	required |= {f"TireSmoke{side}" for side in FX_SIDES}
	required |= {f"TireDust{side}" for side in FX_SIDES}
	if not required <= set(nodes):
		failures.append("skeleton nodes absent: " + ", ".join(sorted(required - set(nodes))))
		return nodes
	parents = {name_of(child): name_of(block)
		for block in skeleton.get_global_iterator() if isinstance(block, NifFormat.NiNode)
		for child in block.children if child and child.name}
	for side in ("L", "R"):
		if parents.get(f"WheelF{side}") != f"SteerF{side}":
			failures.append(f"WheelF{side} is not parented to SteerF{side}")
		if parents.get(f"SteerF{side}") != f"SteerAlign{side}":
			failures.append(f"SteerF{side} is not parented to SteerAlign{side}")
		if parents.get(f"SteerAlign{side}") != "RotControl":
			failures.append(f"SteerAlign{side} is not parented to RotControl")
		steer = nodes[f"SteerF{side}"].rotation
		if not (abs(steer.m_11 - 1) < 1e-4 and abs(steer.m_22 - 1) < 1e-4 and abs(steer.m_33 - 1) < 1e-4):
			failures.append(f"SteerF{side} is not identity at rest")
		align = nodes[f"SteerAlign{side}"].rotation
		#nif rows are local axes, the raked z axis leans back toward -x
		if not (align.m_31 < -0.2 and align.m_33 > 0.8 and abs(align.m_22 - 1) < 1e-4):
			failures.append(f"SteerAlign{side} does not lean the steering axis back")
		if parents.get(f"TireSmokeF{side}") != f"SteerF{side}":
			failures.append(f"TireSmokeF{side} is not parented to SteerF{side}")
	for name in ("Body", "WheelRL", "WheelRR", "WheelR2L", "WheelR2R",
			"ChariotStand", "ChariotPelvis", "ChariotGripL", "ChariotGripR", "ChariotFootL", "ChariotFootR",
			"TireSmokeRL", "TireSmokeRR", "TireSmokeR2L", "TireSmokeR2R"):
		if parents.get(name) != "RotControl":
			failures.append(f"{name} is not parented to RotControl")
	bip = nodes["Bip01"].rotation
	if not (abs(bip.m_11 - 1) < 1e-4 and abs(bip.m_22 - 1) < 1e-4 and abs(bip.m_33 - 1) < 1e-4):
		failures.append("Bip01 is not identity")
	bounds = [block for block in skeleton.get_global_iterator()
		if isinstance(block, NifFormat.BSBound)]
	if len(bounds) != 1:
		failures.append(f"skeleton has {len(bounds)} BSBound blocks, expected one")
	else:
		half = bounds[0].dimensions
		if abs(half.x - WIDTH / 2) > 1.0 or not LENGTH_RANGE[0] / 2 <= half.y <= LENGTH_RANGE[1] / 2 \
				or abs(half.z - HEIGHT / 2) > 1.0:
			failures.append("BSBound is not the actor-space vehicle extent")
	body_collision = nodes["Body"].collision_object
	rot_collision = nodes["RotControl"].collision_object
	if not isinstance(body_collision, NifFormat.bhkBlendCollisionObject):
		failures.append("Body has no blend collision object")
	else:
		rigid = body_collision.body
		if body_collision.flags != 41 or not isinstance(rigid, NifFormat.bhkRigidBody) \
				or rigid.havok_col_filter.layer != 8 \
				or not isinstance(rigid.shape, NifFormat.bhkListShape) \
				or len(rigid.shape.sub_shapes) != 4:
			failures.append("Body collision has the wrong four-box biped contract")
	if not isinstance(rot_collision, NifFormat.bhkBlendCollisionObject):
		failures.append("RotControl has no blend collision object")
	else:
		rigid = rot_collision.body
		if rot_collision.flags != 41 or not isinstance(rigid, NifFormat.bhkRigidBodyT) \
				or rigid.havok_col_filter.layer != 7 \
				or not isinstance(rigid.shape, NifFormat.bhkBoxShape):
			failures.append("RotControl collision has the wrong spell-layer box contract")
	return nodes


def check_body(body, conversion, failures):
	expected = {name: (item["triangles"], name.split("_")[0])
		for name, item in conversion["objects"].items()}
	expected_triangles = conversion["output_triangles"]
	geometry = {}
	vertices = []
	for block in body.get_global_iterator():
		if not isinstance(block, NifFormat.NiGeometry):
			continue
		name = name_of(block)
		bones = [name_of(bone) for bone in block.skin_instance.bones] if block.skin_instance else []
		geometry[name] = {"vertices": block.data.num_vertices,
			"triangles": block.data.num_triangles, "bones": bones}
		vertices.extend(block.data.vertices)
		if name in expected:
			if bones != [expected[name][1]]:
				failures.append(f"{name} is skinned to {bones}, expected {expected[name][1]}")
			if block.data.num_triangles != expected[name][0]:
				failures.append(f"{name} has {block.data.num_triangles} triangles, "
					f"expected {expected[name][0]}")
		shader = [prop for prop in block.get_properties()
			if isinstance(prop, NifFormat.BSShaderPPLightingProperty)]
		if len(shader) != 1:
			failures.append(f"{name} does not carry one PP lighting shader")
			continue
		if shader[0].texture_set.textures[0].decode("ascii") == MOTO:
			slots = [texture.decode("ascii") for texture in shader[0].texture_set.textures]
			if int(shader[0].shader_flags) != 0x82000080 or len(slots) < 6 \
					or slots[4] != "textures\\effects\\shinydull_e.dds" \
					or slots[5] != "textures\\drivables\\motorcycle\\fallout_moto_m.dds" \
					or slots[2] or slots[3] or abs(shader[0].environment_map_scale - 0.8) > 1e-4:
				failures.append(f"{name} lost the motorcycle environment finish")
		if shader[0].texture_set.textures[0].decode("ascii") == BRAHMIN:
			alpha = [prop for prop in block.get_properties()
				if isinstance(prop, NifFormat.NiAlphaProperty)]
			stencil = [prop for prop in block.get_properties()
				if isinstance(prop, NifFormat.NiStencilProperty)]
			if len(alpha) != 1 or alpha[0].flags != 4844 or alpha[0].threshold != 80:
				failures.append(f"{name} lost the vanilla brahmin alpha contract")
			if len(stencil) != 1:
				failures.append(f"{name} lost the double-sided stencil")
	if set(geometry) != set(expected):
		failures.append("unexpected geometry set: " + ", ".join(sorted(geometry)))
	total = sum(item["triangles"] for item in geometry.values())
	if total != expected_triangles:
		failures.append(f"body has {total} triangles, expected {expected_triangles}")
	if not body.roots or name_of(body.roots[0]) != "motor_chariot":
		failures.append("body root is not named motor_chariot")
	minimum = maximum = dimensions = []
	if vertices:
		minimum = [min(getattr(vertex, axis) for vertex in vertices) for axis in ("x", "y", "z")]
		maximum = [max(getattr(vertex, axis) for vertex in vertices) for axis in ("x", "y", "z")]
		dimensions = [maximum[index] - minimum[index] for index in range(3)]
		if abs(minimum[2]) > 0.15:
			failures.append(f"body ground is z={minimum[2]:.3f}, expected zero")
		for label, value, wanted in (("length", dimensions[0], conversion["dimensions"][0]),
				("width", dimensions[1], WIDTH), ("height", dimensions[2], HEIGHT)):
			if abs(value - wanted) > 0.5:
				failures.append(f"body {label} is {value:.2f}, expected {wanted:.2f}")
		if not LENGTH_RANGE[0] <= dimensions[0] <= LENGTH_RANGE[1]:
			failures.append(f"body length {dimensions[0]:.2f} is outside {LENGTH_RANGE}")
		if maximum[0] < 90 or minimum[0] > -300:
			failures.append("body is not +X forward with the cart behind")
	paths = set(texture_paths(body))
	expected_paths = {f"textures\\drivables\\{filename}" for filename in TEXTURES} | VANILLA_TEXTURES
	if paths != expected_paths:
		failures.append("body texture paths differ: " + ", ".join(sorted(paths ^ expected_paths)))
	return geometry, {"minimum": minimum, "maximum": maximum, "dimensions": dimensions}, sorted(paths)


DECORATION = ("HeadlightCone", "HeadlampDead", "HeadlampGlow", "RearLamp")


def check_instruments(body, failures):
	if body is None:
		return set()
	clusters = [node for node in body.children if node and node.name == b"MotorChariotInstruments"]
	if len(clusters) != 1 or clusters[0].flags & 1:
		failures.append("instrument cluster is missing or hidden")
		return set()
	cluster = clusters[0]
	for dial in ("Speed", "Fuel"):
		prefix = f"Roadscrambler_{dial}"
		mount = cluster.find(block_name=(prefix + "Mount").encode())
		pivot = cluster.find(block_name=prefix.encode())
		face = cluster.find(block_name=(prefix + "Face").encode())
		needle = cluster.find(block_name=(prefix + "Needle").encode())
		if not mount or not pivot or not face or not needle or mount not in cluster.children \
				or pivot not in mount.children or face not in mount.children or needle not in pivot.children:
			failures.append(f"{dial} is missing its face or movable needle")
			continue
		if not pivot.rotation.is_identity() or pivot.controller or not pivot.flags & 1 \
				or mount.flags & 1 or face.flags & 1 or needle.flags & 1:
			failures.append(f"{dial} has the wrong rest pose or visibility for the dashboard runtime")
		if mount.rotation.m_11 < 0.5 or mount.rotation.m_13 > -0.5:
			failures.append(f"{dial} does not face back and up toward the rider")
		uvs = face.data.uv_sets[0]
		verts = face.data.vertices
		right = min(range(len(verts)), key=lambda i: verts[i].y)
		top = max(range(len(verts)), key=lambda i: verts[i].z)
		if uvs[right].u < 0.99 or uvs[top].v > 0.01:
			failures.append(f"{dial} face is mirrored or upside down")
		shader = next((prop for prop in face.properties
			if isinstance(prop, NifFormat.BSShaderPPLightingProperty)), None)
		texture = f"textures\\drivables\\light_bike_instruments\\{dial.lower()}_worn.dds".encode()
		if not shader or shader.texture_set.textures[0].lower() != texture:
			failures.append(f"{dial} uses the wrong scale artwork")
		tip = max(needle.data.vertices, key=lambda v: v.z)
		if tip.z < verts[top].z * 0.7 or abs(tip.y) > 0.01 or tip.x >= face.translation.x:
			failures.append(f"{dial} needle is misaligned or behind the face")
	return {shape for shape in cluster.tree() if isinstance(shape, NifFormat.NiTriShape)}


def check_onebody(onebody, expected_triangles, failures):
	root = onebody.roots[0] if onebody.roots else None
	if not isinstance(root, NifFormat.BSFadeNode):
		failures.append("one-body root is not a BSFadeNode")
		return
	bodies = [block for block in onebody.get_global_iterator()
		if type(block).__name__.startswith("bhkRigidBody")]
	if len(bodies) != 1 or abs(bodies[0].mass - 850.0) > 0.01 \
			or bodies[0].havok_col_filter.layer != 35:
		failures.append("one-body hull does not carry one 850 kg layer 35 body")
	#the only skins are the six wheel-local tyre puncture rigs
	tyres = []
	try:
		rigs = list(selected(root, "motor_chariot"))
		for wheel, shape, _, prefix, _ in rigs:
			validate_wheel(wheel, shape, prefix)
			tyres.append(shape)
	except (AssertionError, ValueError, StopIteration) as error:
		failures.append(f"tyre puncture rigs are invalid: {error!r}")
		rigs = []
	if len(rigs) != len(WHEEL_NODES):
		failures.append(f"one-body has {len(rigs)} tyre puncture rigs, expected {len(WHEEL_NODES)}")
	stray = [name_of(block) for block in onebody.get_global_iterator()
		if isinstance(block, NifFormat.NiGeometry) and block.skin_instance and block not in tyres]
	if stray:
		failures.append("one-body has skinned geometry outside the tyre rigs: " + ", ".join(stray))
	if bodies and isinstance(bodies[0].shape, NifFormat.bhkConvexVerticesShape):
		floor = min(vertex.z for vertex in bodies[0].shape.vertices) * 7.0
		if not 19.5 <= floor <= 20.5:
			failures.append(f"one-body hull floor is z={floor:.1f}, expected 20 so the tyres carry it")
	nodes = {name_of(block): block for block in onebody.get_global_iterator()
		if isinstance(block, NifFormat.NiNode) and block.name}
	missing = {"Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR", *WHEEL_NODES} - set(nodes)
	if missing:
		failures.append("one-body rig nodes absent: " + ", ".join(sorted(missing)))
	instrument_shapes = check_instruments(nodes.get("Body"), failures)
	total = sum(block.data.num_triangles for block in onebody.get_global_iterator()
		if isinstance(block, NifFormat.NiTriShape)
		and block not in instrument_shapes and not name_of(block).startswith(DECORATION))
	if total != expected_triangles:
		failures.append(f"one-body has {total} triangles, expected {expected_triangles}")
	present = {name_of(block) for block in onebody.get_global_iterator()
		if isinstance(block, NifFormat.NiAVObject)}
	for name in ("HeadlightL", "HeadlightR", "HeadlightConeL", "HeadlampGlowR",
			"BrakeLights", "ReverseLights", "EngineSmoke"):
		if name not in present:
			failures.append(f"one-body is missing {name}")
	return sorted(name_of(shape) for shape in instrument_shapes)


def check_textures(folder, failures):
	dds = {}
	for filename, (fourcc, size) in TEXTURES.items():
		path = os.path.join(folder, filename)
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
	return dds


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--onebody", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--build-report", required=True)
	parser.add_argument("--conversion-report", required=True)
	parser.add_argument("--report", required=True)
	args = parser.parse_args()
	failures = []
	with open(args.conversion_report, encoding="utf-8") as stream:
		conversion = json.load(stream)
	with open(args.build_report, encoding="utf-8") as stream:
		build = json.load(stream)
	skeleton = load_nif(args.skeleton)
	body = load_nif(args.body)
	onebody = load_nif(args.onebody)
	for label, data in (("skeleton", skeleton), ("body", body), ("onebody", onebody)):
		if data.version != 0x14020007 or data.user_version != 11 or data.user_version_2 != 34:
			failures.append(f"{label} has unexpected FNV version fields")
	nodes = check_skeleton(skeleton, failures)
	geometry, bounds, paths = check_body(body, conversion, failures)
	instruments = check_onebody(onebody, conversion["output_triangles"], failures)
	dds = check_textures(args.textures, failures)
	if conversion.get("source_vertices") != SOURCE_VERTICES \
			or conversion.get("source_triangles") != SOURCE_TRIANGLES:
		failures.append("conversion report source contract changed")
	for key, wanted in WHEEL_RADII.items():
		if abs(conversion.get("wheel_radii", {}).get(key, 0) - wanted) > 0.05:
			failures.append(f"{key} wheel radius drifted from {wanted}")
	#skeleton world space is the actor frame, the wheel centres are authored under RotControl
	root = nodes["RotControl"]
	for name in WHEEL_NODES:
		point = conversion.get("wheel_centres", {}).get(name)
		node = nodes.get(name)
		if not point or node is None:
			continue
		world = node.get_transform(root).get_translation()
		if any(abs(value - wanted) > 0.01 for value, wanted in zip((world.x, world.y, world.z), point)):
			failures.append(f"{name} does not sit on its measured wheel centre")
		rotation = node.get_transform(root).get_matrix_33()
		if abs(rotation.m_22 - 1) > 1e-4:
			failures.append(f"{name} spin axis is not the lateral y axis")
	rider = conversion.get("rider", {})
	targets = build.get("rider_targets", {})
	for report_name, node_name in (("pelvis", "ChariotPelvis"), ("grip_l", "ChariotGripL"),
			("grip_r", "ChariotGripR"), ("foot_l", "ChariotFootL"), ("foot_r", "ChariotFootR")):
		point = targets.get(report_name)
		node = nodes.get(node_name)
		if not point or node is None:
			failures.append(f"{node_name} or its build target is missing")
			continue
		actual = [node.translation.x, node.translation.y, node.translation.z]
		if any(abs(value - wanted) > 0.01 for value, wanted in zip(actual, point)):
			failures.append(f"{node_name} does not match its build target")
	if targets and (targets["grip_l"][1] <= 0 or targets["grip_r"][1] >= 0
			or targets["foot_l"][1] <= 0 or targets["foot_r"][1] >= 0):
		failures.append("rider targets are not a left/right pair")
	if targets and abs(targets["foot_l"][2] - rider.get("deck_z", -999)) > 0.01:
		failures.append("foot targets are not on the deck")
	stand = nodes.get("ChariotStand")
	if stand is not None and (abs(stand.translation.x - rider.get("x", 0)) > 0.01
			or abs(stand.translation.z - rider.get("deck_z", 0)) > 0.01):
		failures.append("ChariotStand does not match the measured deck position")
	if build.get("output_triangles") != conversion["output_triangles"]:
		failures.append("build report triangle contract changed")
	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton_nodes": sorted(nodes),
		"geometry": geometry,
		"instrument_geometry": instruments,
		"bounds": bounds,
		"textures": paths,
		"dds": dds,
		"wheel_centres": conversion.get("wheel_centres"),
		"wheel_radii": conversion.get("wheel_radii"),
		"rider": rider,
	}
	os.makedirs(os.path.dirname(args.report), exist_ok=True)
	with open(args.report, "w", encoding="utf-8", newline="\n") as stream:
		json.dump(report, stream, indent=2)
		stream.write("\n")
	if failures:
		raise SystemExit("motor chariot validation failed:\n  " + "\n  ".join(failures))
	print(f"motor chariot validation passed: {len(geometry)} shapes, "
		f"{conversion['output_triangles']} triangles, {len(nodes)} skeleton nodes")


if __name__ == "__main__":
	main()
