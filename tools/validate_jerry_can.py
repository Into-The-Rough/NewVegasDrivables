#!/usr/bin/env python3
import argparse
import json
import struct
from pathlib import Path

from pyffi.formats.nif import NifFormat

from validate_vehicle_records import one, record, subrecords


FORM_ID = 0x01000AE2
TEXTURES = {
	"textures\\drivables\\clutter\\jerry_can_d.dds",
	"textures\\drivables\\clutter\\jerry_can_n.dds",
}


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
	minimum, maximum = report["visual_bounds"]
	for actual, expected in zip(minimum, (-12.242125, -5.855, 0.0)):
		if abs(actual - expected) > 0.02:
			raise RuntimeError(f"visual minimum changed: {minimum}")
	for actual, expected in zip(maximum, (12.242125, 5.855, 34.0)):
		if abs(actual - expected) > 0.02:
			raise RuntimeError(f"visual maximum changed: {maximum}")

	nif = NifFormat.Data()
	with Path(args.nif).open("rb") as stream:
		nif.read(stream)
	if nif.version != 0x14020007 or nif.user_version != 11 or nif.user_version_2 != 34:
		raise RuntimeError("jerry can NIF is not Fallout New Vegas format")
	blocks = list(nif.get_global_iterator())
	shapes = [block for block in blocks if isinstance(block, NifFormat.NiTriShape)]
	bodies = [block for block in blocks if isinstance(block, NifFormat.bhkRigidBody)]
	flags = [block for block in blocks if isinstance(block, NifFormat.BSXFlags)]
	if len(shapes) != 1 or shapes[0].data.num_triangles != 628:
		raise RuntimeError("render shape or triangle count changed")
	if len(bodies) != 1 or type(bodies[0].shape).__name__ != "bhkConvexVerticesShape":
		raise RuntimeError("expected one convex dynamic collision body")
	body = bodies[0]
	if int(body.havok_col_filter.layer) != 4 or abs(body.mass - 4.0) > 0.01:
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
	for filename, fourcc in (("jerry_can_d.dds", b"DXT1"), ("jerry_can_n.dds", b"DXT5")):
		texture = (texture_dir / filename).read_bytes()
		if texture[:4] != b"DDS " or struct.unpack_from("<II", texture, 12) != (1024, 1024):
			raise RuntimeError(f"{filename} is not a 1024x1024 DDS")
		if texture[84:88] != fourcc:
			raise RuntimeError(f"{filename} has the wrong compression")

	esp = Path(args.esp).read_bytes()
	subs = subrecords(record(esp, b"MISC", FORM_ID))
	if one(subs, "EDID") != b"DrvJerrycan\0":
		raise RuntimeError("jerry can EDID is wrong")
	if one(subs, "OBND") != struct.pack("<6h", -13, -6, 0, 13, 6, 34):
		raise RuntimeError("jerry can OBND is wrong")
	if one(subs, "MODL") != b"drivables\\clutter\\jerry_can.nif\0":
		raise RuntimeError("jerry can model path is wrong")
	if one(subs, "ICON") != b"drivables\\interface\\icons\\jerry_can.dds\0":
		raise RuntimeError("jerry can icon path is wrong")

	icon = Path(args.icon).read_bytes()
	if icon[:4] != b"DDS " or struct.unpack_from("<II", icon, 12) != (128, 128):
		raise RuntimeError("jerry can icon is not a 128x128 DDS")
	if icon[84:88] != b"DXT5":
		raise RuntimeError("jerry can icon is not BC3/DXT5")
	print("jerry can passed: 628 triangles, dynamic clutter collision, project-owned paths and icon")


if __name__ == "__main__":
	main()
