import argparse

import numpy as np
from PIL import Image


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--albedo", required=True)
	parser.add_argument("--paint", required=True)
	parser.add_argument("--diffuse", required=True)
	parser.add_argument("--normal-gloss", required=True)
	args = parser.parse_args()
	size = 1024
	source = np.asarray(Image.open(args.albedo).convert("RGB"), dtype=np.float32)
	red = (source[:, :, 0] > 80) & (source[:, :, 0] > source[:, :, 1] * 1.35) \
		& (source[:, :, 0] > source[:, :, 2] * 1.25)
	if red.sum() < source.shape[0] * source.shape[1] * 0.4:
		raise RuntimeError("source atlas no longer contains enough red hopper material")
	rng = np.random.default_rng(0x484F5050)
	diffuse = Image.open(args.paint).convert("RGB").resize(
		(size, size), Image.Resampling.LANCZOS)
	diffuse.save(args.diffuse, optimize=True)
	#keep the established normal-map sequence independent of the paint source
	rng.normal(0.0, 0.010, (size, size, 1))
	height = rng.normal(0.0, 1.0, (size, size)).astype(np.float32)
	dx = np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)
	dy = np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)
	nx = -dx * 0.018
	ny = -dy * 0.018
	nz = np.ones_like(nx)
	length = np.sqrt(nx * nx + ny * ny + nz * nz)
	normal = np.stack(((nx / length * 0.5 + 0.5) * 255,
		(ny / length * 0.5 + 0.5) * 255,
		(nz / length * 0.5 + 0.5) * 255,
		np.full_like(nx, 38)), axis=2).astype(np.uint8)
	Image.fromarray(normal, "RGBA").save(args.normal_gloss, optimize=True)


if __name__ == "__main__":
	main()
