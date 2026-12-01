import argparse

import numpy as np
from PIL import Image


def solid_texture(size, colour, seed):
	rng = np.random.default_rng(seed)
	base = np.empty((size, size, 3), dtype=np.float32)
	base[:] = colour
	variation = rng.normal(0.0, 1.4, (size, size, 1))
	return Image.fromarray(np.clip(base + variation, 0, 255).astype(np.uint8), "RGB")


def normal_texture(size, gloss, seed):
	rng = np.random.default_rng(seed)
	height = rng.normal(0.0, 1.0, (size, size)).astype(np.float32)
	dx = np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)
	dy = np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)
	nx = -dx * 0.012
	ny = -dy * 0.012
	nz = np.ones_like(nx)
	length = np.sqrt(nx * nx + ny * ny + nz * nz)
	data = np.stack(((nx / length * 0.5 + 0.5) * 255,
		(ny / length * 0.5 + 0.5) * 255,
		(nz / length * 0.5 + 0.5) * 255,
		np.full_like(nx, gloss)), axis=2).astype(np.uint8)
	return Image.fromarray(data, "RGBA")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--output", required=True)
	args = parser.parse_args()
	from pathlib import Path
	output = Path(args.output)
	output.mkdir(parents=True, exist_ok=True)
	paint = Image.open(args.source).convert("RGB").resize((1024, 1024), Image.Resampling.LANCZOS)
	paint.save(output / "pogo_d.png", optimize=True)
	solid_texture(256, (31, 34, 31), 0x504F474F).save(output / "pogo_rubber_d.png", optimize=True)
	solid_texture(256, (116, 120, 117), 0x4D455441).save(output / "pogo_metal_d.png", optimize=True)
	normal_texture(1024, 52, 0x5041494E).save(output / "pogo_n.png", optimize=True)
	normal_texture(256, 18, 0x52554242).save(output / "pogo_rubber_n.png", optimize=True)
	normal_texture(256, 176, 0x4D45544C).save(output / "pogo_metal_n.png", optimize=True)


if __name__ == "__main__":
	main()
