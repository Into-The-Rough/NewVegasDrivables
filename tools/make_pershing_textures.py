#!/usr/bin/env python3
"""FNV textures for the M26 Pershing from its PBR sheets.

One 2048 atlas covers the whole tank. The base colour is the diffuse, the
OpenGL normal map turns DirectX with the inverted roughness in its alpha as
gloss, the metallic and roughness sheets become a cube map mask, and the
wreck diffuse is charred the way the other fleet hulks are."""

import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageOps

from make_hotrod_replacement_textures import wreck_diffuse


SIZE = 2048
GLOSS_SCALE = 0.75
MASK_SCALE = 0.45


def environment_mask(roughness, metallic):
	return np.clip((1.0 - roughness) * (0.25 + 0.75 * metallic) * MASK_SCALE, 0.0, 1.0)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True, help="folder holding Base_color, Normal, Rug and Metalic png")
	parser.add_argument("--output", required=True)
	args = parser.parse_args()
	source = Path(args.source)
	output = Path(args.output)
	output.mkdir(parents=True, exist_ok=True)
	base = Image.open(source / "Base_color.png").convert("RGB").resize((SIZE, SIZE), Image.Resampling.LANCZOS)
	normal = Image.open(source / "Normal.png").convert("RGB").resize((SIZE, SIZE), Image.Resampling.LANCZOS)
	roughness = Image.open(source / "Rug.png").convert("L").resize((SIZE, SIZE), Image.Resampling.LANCZOS)
	metallic = Image.open(source / "Metalic.png").convert("L").resize((SIZE, SIZE), Image.Resampling.LANCZOS)
	gloss = ImageChops.invert(roughness).point(lambda v: int(v * GLOSS_SCALE))
	r, g, b = normal.split()
	normal = Image.merge("RGB", (r, ImageOps.invert(g), b))
	normal.putalpha(gloss)
	mask = environment_mask(np.asarray(roughness).astype(np.float32) / 255.0,
		np.asarray(metallic).astype(np.float32) / 255.0)
	manifest = []
	base.save(output / "pershing_d.png", optimize=True)
	manifest.append("pershing_d.png|DXT1|diffuse")
	normal.save(output / "pershing_n.png", optimize=True)
	manifest.append("pershing_n.png|DXT5|normal")
	Image.fromarray((mask * 255).astype(np.uint8), "L").save(output / "pershing_m.png", optimize=True)
	manifest.append("pershing_m.png|DXT1|mask")
	wreck_diffuse(base).save(output / "pershing_hulk_d.png", optimize=True)
	manifest.append("pershing_hulk_d.png|DXT1|diffuse")
	(output / "manifest.txt").write_text("\n".join(manifest) + "\n", encoding="utf-8")
	print(f"{output}: {len(manifest)} sheets")


if __name__ == "__main__":
	main()
