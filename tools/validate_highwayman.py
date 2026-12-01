import argparse
import json
import math
import struct
from pathlib import Path
from wreck_asset_contract import valid_hulk_collision

from pyffi.formats.nif import NifFormat
from highwayman_data import ATLAS_LAYOUTS


EXPECTED_SKINS = {
	"HighwaymanBody0": "Body",
	"HighwaymanBody1": "Body",
	"HighwaymanBody2": "Body",
	"HighwaymanBody3": "Body",
	"HighwaymanGlassFront": "Body",
	"HighwaymanGlassLeft": "Body",
	"HighwaymanGlassRight": "Body",
	"HighwaymanFloor": "Body",
	"HighwaymanWheelFL": "WheelFL",
	"HighwaymanWheelFR": "WheelFR",
	"HighwaymanWheelRL": "WheelRL",
	"HighwaymanWheelRR": "WheelRR",
}


def texture_name(atlas, kind):
	suffix = "" if atlas == 0 else f"_{atlas}"
	return f"highwayman{suffix}_{kind}.dds"


ENVIRONMENT_TEXTURE = "textures\\effects\\shinydull_e.dds"
BODY_TEXTURES = {
	f"textures\\drivables\\{texture_name(atlas, kind)}"
	for atlas in range(len(ATLAS_LAYOUTS)) for kind in ("d", "n", "m")
} | {ENVIRONMENT_TEXTURE}
HULK_TEXTURES = {
	f"textures\\drivables\\{texture_name(atlas, kind)}"
	for atlas in range(len(ATLAS_LAYOUTS)) for kind in ("hulk_d", "n")
}
DDS_FORMATS = {
	texture_name(atlas, kind): ("DXT5" if kind == "n" or (atlas == 2 and kind != "m") else "DXT1")
	for atlas in range(len(ATLAS_LAYOUTS)) for kind in ("d", "n", "m", "hulk_d")
}


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def blocks(data):
	return list(data.get_global_iterator())


def block_name(block):
	value = block.name
	return value.decode("ascii") if isinstance(value, bytes) else str(value)


def texture_paths(data):
	return {
		texture.decode("ascii").lower()
		for block in blocks(data)
		if isinstance(block, NifFormat.BSShaderTextureSet)
		for texture in block.textures
		if texture
	}


def validate_version(data, label, failures):
	version = (int(data.version), int(data.user_version), int(data.user_version_2))
	if version != (0x14020007, 11, 34):
		failures.append(f"{label} version is {version}")


def winding_counts(geometry):
	data = geometry.data
	counts = {"aligned": 0, "opposed": 0, "degenerate": 0}
	for triangle in data.triangles:
		indices = (int(triangle.v_1), int(triangle.v_2), int(triangle.v_3))
		a, b, c = (data.vertices[index] for index in indices)
		ab = (b.x - a.x, b.y - a.y, b.z - a.z)
		ac = (c.x - a.x, c.y - a.y, c.z - a.z)
		cross = (
			ab[1] * ac[2] - ab[2] * ac[1],
			ab[2] * ac[0] - ab[0] * ac[2],
			ab[0] * ac[1] - ab[1] * ac[0],
		)
		normals = [data.normals[index] for index in indices]
		average = (
			sum(normal.x for normal in normals),
			sum(normal.y for normal in normals),
			sum(normal.z for normal in normals),
		)
		dot = sum(cross[axis] * average[axis] for axis in range(3))
		if dot > 1e-8:
			counts["aligned"] += 1
		elif dot < -1e-8:
			counts["opposed"] += 1
		else:
			counts["degenerate"] += 1
	return counts


def validate_dds(path, expected_fourcc, failures):
	data = path.read_bytes()
	if len(data) < 128 or data[:4] != b"DDS ":
		failures.append(f"{path.name} is not a DDS")
		return None
	height, width = struct.unpack_from("<II", data, 12)
	mipmaps = struct.unpack_from("<I", data, 28)[0]
	fourcc = data[84:88]
	if (width, height) != (4096, 4096):
		failures.append(f"{path.name} is {width}x{height}")
	if mipmaps != 13:
		failures.append(f"{path.name} has {mipmaps} mip levels")
	if fourcc.decode("ascii") != expected_fourcc:
		failures.append(f"{path.name} uses {fourcc!r}, expected {expected_fourcc}")
	return {
		"width": width,
		"height": height,
		"mipmaps": mipmaps,
		"fourcc": fourcc.decode("ascii"),
	}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--skeleton", required=True)
	parser.add_argument("--body", required=True)
	parser.add_argument("--hulk", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--build-report", required=True)
	parser.add_argument("--report", required=True)
	args = parser.parse_args()
	failures = []
	build_report = json.loads(Path(args.build_report).read_text(encoding="utf-8"))
	basis = build_report.get("source_to_game_basis")
	determinant = build_report.get("source_to_game_determinant")
	if basis != [[0.0, 0.0, 1.0], [1.0, 0.0, 0.0], [0.0, 1.0, 0.0]]:
		failures.append(f"source-to-game basis is {basis}")
	if determinant is None or not math.isclose(determinant, 1.0, abs_tol=1e-6):
		failures.append(f"source-to-game basis determinant is {determinant}, expected +1")
	for name, centre in build_report.get("wheel_centres", {}).items():
		if (name.endswith("L") and centre[1] <= 0) or (name.endswith("R") and centre[1] >= 0):
			failures.append(f"{name} has wrong lateral sign in build report: {centre}")
	skeleton = load_nif(args.skeleton)
	body = load_nif(args.body)
	hulk = load_nif(args.hulk)
	for label, data in (("skeleton", skeleton), ("body", body), ("hulk", hulk)):
		validate_version(data, label, failures)

	skeleton_blocks = blocks(skeleton)
	nodes = {block_name(block): block for block in skeleton_blocks if isinstance(block, NifFormat.NiNode)}
	required = {"Bip01", "Base", "RotControl", "Body", "SteerFL", "SteerFR",
		"WheelFL", "WheelFR", "WheelRL", "WheelRR", "DrvFootrestL", "DrvFootrestR"}
	if not required <= set(nodes):
		failures.append(f"skeleton nodes are {sorted(nodes)}")
	parents = {
		block_name(child): block_name(parent)
		for parent in skeleton_blocks if isinstance(parent, NifFormat.NiNode)
		for child in parent.children if child and getattr(child, "name", None)
	}
	for side in ("L", "R"):
		if parents.get(f"WheelF{side}") != f"SteerF{side}":
			failures.append(f"WheelF{side} is parented to {parents.get(f'WheelF{side}')}")
		wheel = nodes.get(f"WheelF{side}")
		if wheel and any(abs(value) > 0.03 for value in
			(float(wheel.translation.x), float(wheel.translation.y), float(wheel.translation.z))):
			failures.append(f"WheelF{side} is not centred under its steering node")
		if parents.get(f"DrvFootrest{side}") != "Body":
			failures.append(f"DrvFootrest{side} is parented to {parents.get(f'DrvFootrest{side}')}")
	root = skeleton.roots[0] if skeleton.roots else None
	footrest_report = {}
	if root:
		for side, expected in (("L", (-48.0, 45.0, 23.0)),
				("R", (-28.0, 45.0, 23.0))):
			node = nodes.get(f"DrvFootrest{side}")
			if not node:
				continue
			world = node.get_transform(root).get_translation()
			actual = [float(world.x), float(world.y), float(world.z)]
			footrest_report[side] = actual
			if not all(math.isclose(value, wanted, abs_tol=0.05)
				for value, wanted in zip(actual, expected)):
				failures.append(f"DrvFootrest{side} world is {actual}, expected {expected}")
	for name in ("SteerFL", "WheelRL"):
		if name in nodes and float(nodes[name].translation.y) <= 0:
			failures.append(f"{name} is not on game-left +Y")
	for name in ("SteerFR", "WheelRR"):
		if name in nodes and float(nodes[name].translation.y) >= 0:
			failures.append(f"{name} is not on game-right -Y")
	if len(skeleton.roots) != 1 or not isinstance(skeleton.roots[0], NifFormat.BSFadeNode):
		failures.append("skeleton root is not one BSFadeNode")
	bounds = [block for block in skeleton_blocks if isinstance(block, NifFormat.BSBound)]
	bound_report = None
	if len(bounds) != 1:
		failures.append(f"skeleton has {len(bounds)} BSBound blocks")
	else:
		bound = bounds[0]
		centre = [float(bound.center.x), float(bound.center.y), float(bound.center.z)]
		dimensions = [float(bound.dimensions.x), float(bound.dimensions.y), float(bound.dimensions.z)]
		minimum = build_report["bounds"]["minimum"]
		maximum = build_report["bounds"]["maximum"]
		model_centre = [(left + right) * 0.5 for left, right in zip(minimum, maximum)]
		model_dimensions = [(right - left) * 0.5 for left, right in zip(minimum, maximum)]
		expected_centre = [model_centre[1], model_centre[0], model_centre[2]]
		expected_dimensions = [model_dimensions[1], model_dimensions[0], model_dimensions[2]]
		if not all(math.isclose(actual, expected, abs_tol=0.04)
			for actual, expected in zip(centre, expected_centre)):
			failures.append(f"skeleton bound centre is {centre}, expected {expected_centre}")
		if not all(math.isclose(actual, expected, abs_tol=0.04)
			for actual, expected in zip(dimensions, expected_dimensions)):
			failures.append(f"skeleton bound dimensions are {dimensions}, expected {expected_dimensions}")
		bound_report = {"centre": centre, "dimensions": dimensions}
	if any(isinstance(block, (NifFormat.bhkCollisionObject, NifFormat.bhkRigidBody, NifFormat.bhkShape))
		for block in skeleton_blocks):
		failures.append("skeleton contains an unexpected Havok body")

	body_geometries = [block for block in blocks(body) if isinstance(block, NifFormat.NiGeometry)]
	geometry_report = {}
	for geometry in body_geometries:
		name = block_name(geometry)
		bones = [block_name(bone) for bone in geometry.skin_instance.bones] if geometry.skin_instance else []
		expected = EXPECTED_SKINS.get(name)
		if bones != [expected]:
			failures.append(f"{name} is skinned to {bones}, expected {expected}")
		winding = winding_counts(geometry)
		if winding["aligned"] <= winding["opposed"]:
			failures.append(f"{name} winding is {winding}")
		geometry_report[name] = {
			"vertices": int(geometry.data.num_vertices),
			"triangles": int(geometry.data.num_triangles),
			"bones": bones,
			"alpha": any(isinstance(prop, NifFormat.NiAlphaProperty) for prop in geometry.properties),
			"winding": winding,
		}
	if set(geometry_report) != set(EXPECTED_SKINS):
		failures.append(f"body geometries are {sorted(geometry_report)}")
	alpha_shapes = {name for name, item in geometry_report.items() if item["alpha"]}
	if alpha_shapes != {"HighwaymanGlassFront", "HighwaymanGlassLeft",
			"HighwaymanGlassRight"}:
		failures.append(f"body alpha geometries are {sorted(alpha_shapes)}")
	triangles = sum(item["triangles"] for item in geometry_report.values())
	vertices = sum(item["vertices"] for item in geometry_report.values())
	if geometry_report.get("HighwaymanFloor", {}).get("triangles") != 12:
		failures.append(f"floor geometry is {geometry_report.get('HighwaymanFloor')}")
	if triangles != 37332 or triangles != build_report["render_triangles"]:
		failures.append(f"body has {triangles} triangles")
	if vertices != build_report["render_vertices"]:
		failures.append(f"body has {vertices} vertices")
	if texture_paths(body) != BODY_TEXTURES:
		failures.append(f"body textures are {sorted(texture_paths(body))}")

	hulk_blocks = blocks(hulk)
	hulk_geometries = [block for block in hulk_blocks if isinstance(block, NifFormat.NiGeometry)]
	hulk_triangles = sum(int(geometry.data.num_triangles) for geometry in hulk_geometries)
	if {block_name(geometry) for geometry in hulk_geometries} != set(EXPECTED_SKINS):
		failures.append(f"hulk geometries are {sorted(block_name(geometry) for geometry in hulk_geometries)}")
	if hulk_triangles != triangles:
		failures.append(f"hulk has {hulk_triangles} triangles")
	hulk_alpha = {block_name(geometry) for geometry in hulk_geometries
		if any(isinstance(prop, NifFormat.NiAlphaProperty) for prop in geometry.properties)}
	if hulk_alpha != {"HighwaymanGlassFront", "HighwaymanGlassLeft",
			"HighwaymanGlassRight"}:
		failures.append(f"hulk alpha geometries are {sorted(hulk_alpha)}")
	collision_objects = [block for block in hulk_blocks if isinstance(block, NifFormat.bhkCollisionObject)]
	rigid_bodies = [block for block in hulk_blocks if isinstance(block, NifFormat.bhkRigidBody)]
	box_shapes = [block for block in hulk_blocks if isinstance(block, NifFormat.bhkBoxShape)]
	if not valid_hulk_collision(collision_objects, rigid_bodies, box_shapes):
		failures.append(f"hulk collision is {len(collision_objects)}/{len(rigid_bodies)}/{len(box_shapes)}")
	if texture_paths(hulk) != HULK_TEXTURES:
		failures.append(f"hulk textures are {sorted(texture_paths(hulk))}")

	texture_dir = Path(args.textures)
	dds = {name: validate_dds(texture_dir / name, fourcc, failures)
		for name, fourcc in DDS_FORMATS.items()}
	report = {
		"passed": not failures,
		"failures": failures,
		"skeleton_nodes": sorted(nodes),
		"footrests": footrest_report,
		"skeleton_bound": bound_report,
		"geometry": geometry_report,
		"triangles": triangles,
		"vertices": vertices,
		"body_textures": sorted(texture_paths(body)),
		"hulk_triangles": hulk_triangles,
		"hulk_collision": {
			"objects": len(collision_objects),
			"rigid_bodies": len(rigid_bodies),
			"box_shapes": len(box_shapes),
		},
		"hulk_textures": sorted(texture_paths(hulk)),
		"dds": dds,
	}
	Path(args.report).parent.mkdir(parents=True, exist_ok=True)
	Path(args.report).write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
	print(json.dumps(report, indent=2))
	if failures:
		raise RuntimeError("; ".join(failures))


if __name__ == "__main__":
	main()
