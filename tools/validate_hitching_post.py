#!/usr/bin/env python3
import argparse
import json
import struct
from pathlib import Path

from pyffi.formats.nif import NifFormat


TEXTURES = {
	"textures\\drivables\\hap_horse\\hitching_post_d.dds",
	"textures\\drivables\\hap_horse\\hitching_post_n.dds",
}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--nif", required=True)
	parser.add_argument("--diffuse", required=True)
	parser.add_argument("--normal", required=True)
	parser.add_argument("--report", required=True)
	args = parser.parse_args()

	report = json.loads(Path(args.report).read_text(encoding="utf-8"))
	if report.get("schema") != "drivables-hitching-post-v1" \
			or report.get("source_triangles") != 1981946 \
			or report.get("visual_triangles") != 5000 \
			or report.get("collision_triangles") != 300 \
			or report.get("scale") != 140.0:
		raise RuntimeError(f"unexpected build report: {report}")
	minimum, maximum = report["visual_bounds"]
	if any(abs(value - expected) > 1.0 for value, expected in zip(
			minimum, (-133.1, -10.8, 0.0))):
		raise RuntimeError(f"unexpected minimum bounds: {minimum}")
	if any(abs(value - expected) > 1.0 for value, expected in zip(
			maximum, (133.1, 10.8, 74.5))):
		raise RuntimeError(f"unexpected maximum bounds: {maximum}")

	nif = NifFormat.Data()
	with Path(args.nif).open("rb") as stream:
		nif.read(stream)
	if len(nif.roots) != 1 or not isinstance(nif.roots[0], NifFormat.BSFadeNode):
		raise RuntimeError("hitching post must have one BSFadeNode root")
	root = nif.roots[0]
	if root.collision_object is None or root.collision_object.target is not root:
		raise RuntimeError("hitching-post collision is not owned by its root")
	blocks = list(nif.get_global_iterator())
	shapes = [block for block in blocks if isinstance(block, NifFormat.NiTriShape)]
	bodies = [block for block in blocks if isinstance(block, NifFormat.bhkRigidBody)]
	flags = [block for block in blocks if isinstance(block, NifFormat.BSXFlags)]
	if len(shapes) != 1 or shapes[0].data.num_triangles != 5000:
		raise RuntimeError("render shape or triangle count changed")
	if len(bodies) != 1 or type(bodies[0].shape).__name__ != "bhkMoppBvTreeShape":
		raise RuntimeError("expected one fixed MOPP collision body")
	body = bodies[0]
	if body.havok_col_filter.layer != 1 or body.motion_system != 7 \
			or body.quality_type != 1 or body.mass != 0:
		raise RuntimeError("fixed collision body properties are invalid")
	if not flags or flags[0].integer_data & 2 == 0:
		raise RuntimeError("BSX Havok flag is missing")
	if body.shape.mopp_data_size == 0 \
			or body.shape.shape.data.num_triangles != 300:
		raise RuntimeError("MOPP data or collision triangle count changed")

	texture_paths = set()
	for block in blocks:
		if isinstance(block, NifFormat.BSShaderTextureSet):
			texture_paths.update(
				value.decode().lower() for value in block.textures if value)
	if texture_paths != TEXTURES:
		raise RuntimeError(f"unexpected texture paths: {sorted(texture_paths)}")

	for path, fourcc in ((Path(args.diffuse), b"DXT1"),
			(Path(args.normal), b"DXT5")):
		header = path.read_bytes()[:128]
		if len(header) != 128 or header[:4] != b"DDS " \
				or struct.unpack_from("<II", header, 12) != (1024, 1024) \
				or header[84:88] != fourcc:
			raise RuntimeError(f"invalid DDS: {path}")
	print("hitching post passed: 5,000 render triangles, 300 collision triangles")


if __name__ == "__main__":
	main()
