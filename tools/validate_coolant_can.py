#!/usr/bin/env python3
import argparse
import json
import struct
from pathlib import Path

from pyffi.formats.nif import NifFormat

from validate_vehicle_records import one, record, subrecords


FORM_ID = 0x01000C9F
TEXTURES = {
	"textures\\drivables\\clutter\\coolant_can_d.dds",
	"textures\\drivables\\clutter\\coolant_can_n.dds",
}


def check_dds(path, size, fourcc):
	data = path.read_bytes()
	if data[:4] != b"DDS " or struct.unpack_from("<II", data, 12) != (size, size):
		raise RuntimeError(f"{path.name} is not a {size}x{size} DDS")
	if data[84:88] != fourcc:
		raise RuntimeError(f"{path.name} is not {fourcc.decode()}")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--nif", required=True)
	parser.add_argument("--textures", required=True)
	parser.add_argument("--icon", required=True)
	parser.add_argument("--esp", required=True)
	parser.add_argument("--report", required=True)
	args = parser.parse_args()

	report = json.loads(Path(args.report).read_text())
	if report["visual_triangles"] != 628 or report["collision_triangles"] != 12:
		raise RuntimeError(f"unexpected build report: {report}")

	nif = NifFormat.Data()
	with Path(args.nif).open("rb") as stream:
		nif.read(stream)
	if nif.version != 0x14020007 or nif.user_version != 11 or nif.user_version_2 != 34:
		raise RuntimeError("coolant can NIF is not Fallout New Vegas format")
	blocks = list(nif.get_global_iterator())
	roots = [block for block in blocks if isinstance(block, NifFormat.BSFadeNode)]
	shapes = [block for block in blocks if isinstance(block, NifFormat.NiTriShape)]
	bodies = [block for block in blocks if isinstance(block, NifFormat.bhkRigidBody)]
	flags = [block for block in blocks if isinstance(block, NifFormat.BSXFlags)]
	if len(roots) != 1 or roots[0].name != b"DrvCoolantCan":
		raise RuntimeError("expected one DrvCoolantCan BSFadeNode root")
	if len(shapes) != 1 or shapes[0].data.num_triangles != 628:
		raise RuntimeError("render shape or triangle count changed")
	if len(bodies) != 1 or type(bodies[0].shape).__name__ != "bhkConvexVerticesShape":
		raise RuntimeError("expected one convex dynamic collision body")
	if int(bodies[0].havok_col_filter.layer) != 4 or abs(bodies[0].mass - 4.0) > 0.01:
		raise RuntimeError("dynamic collision layer or mass is invalid")
	if not flags or flags[0].integer_data & 2 == 0:
		raise RuntimeError("BSX Havok flag is missing")

	texture_paths = set()
	for block in blocks:
		if isinstance(block, NifFormat.BSShaderTextureSet):
			texture_paths.update(value.decode().lower() for value in block.textures if value)
	if texture_paths != TEXTURES:
		raise RuntimeError(f"unexpected texture paths: {sorted(texture_paths)}")
	texture_dir = Path(args.textures)
	check_dds(texture_dir / "coolant_can_d.dds", 1024, b"DXT1")
	check_dds(texture_dir / "coolant_can_n.dds", 1024, b"DXT5")
	check_dds(Path(args.icon), 128, b"DXT5")

	subs = subrecords(record(Path(args.esp).read_bytes(), b"MISC", FORM_ID))
	if one(subs, "EDID") != b"DrvReactorCoolant\0":
		raise RuntimeError("coolant can EDID is wrong")
	if one(subs, "OBND") != struct.pack("<6h", -13, -6, 0, 13, 6, 34):
		raise RuntimeError("coolant can OBND is wrong")
	if one(subs, "MODL") != b"drivables\\clutter\\coolant_can.nif\0":
		raise RuntimeError("coolant can model path is wrong")
	if one(subs, "ICON") != b"drivables\\interface\\icons\\coolant_can.dds\0":
		raise RuntimeError("coolant can icon path is wrong")
	print("coolant can passed: 628 triangles, dynamic clutter collision, project-owned paths, icon and MISC record")


if __name__ == "__main__":
	main()
