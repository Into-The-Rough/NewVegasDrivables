#!/usr/bin/env python3
"""Paint the skatepark's two metals: worn yellow enamel for the flat rails and bare galvanised steel for the ramp lips,
handrails and hardware.

usage: python3 tools/build_skatepark_textures.py
both tile in each direction. the enamel is chipped to rust, the steel is brushed along its length with a little bloom.
"""
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

from build_stunt_set_piece_textures import TEXCONV, fbm, smooth

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "mod/textures/drivables/skatepark"
SIZE = 512
SEED = 13112026
YELLOW = np.array([0.74, 0.55, 0.10])
RUST = np.array([0.36, 0.19, 0.09])
DARK_RUST = np.array([0.18, 0.10, 0.06])
STEEL = np.array([0.46, 0.47, 0.48])
SCUFF = np.array([0.62, 0.63, 0.64])


def normal_of(height, strength):
	gy, gx = np.gradient(np.pad(height, 1, mode="wrap"))
	gx, gy = gx[1:-1, 1:-1] * strength, gy[1:-1, 1:-1] * strength
	normal = np.dstack((-gx, gy, np.ones(height.shape)))
	return normal / np.linalg.norm(normal, axis=2, keepdims=True)


def enamel(rng):
	shape = (SIZE, SIZE)
	#chips where a broad mask and fine noise agree, a rail's are small and many
	wear = fbm(rng, shape, (6, 6)) * 0.4 + fbm(rng, shape, (24, 24), 4) * 0.6
	chips = smooth(0.60, 0.65, wear)
	pits = fbm(rng, shape, (32, 32), 3)
	rust = RUST[None, None, :] * (1 - pits[..., None]) + DARK_RUST[None, None, :] * pits[..., None]
	#board wheels and trucks leave pale scuffs along the paint
	scuff = smooth(0.62, 0.80, fbm(rng, shape, (48, 3), 3)) * (1 - chips)
	grime = fbm(rng, shape, (6, 6)) * 0.5 + fbm(rng, shape, (48, 48), 3) * 0.5
	colour = YELLOW[None, None, :] * (0.84 + 0.16 * fbm(rng, shape, (32, 32), 3))[..., None]
	colour = colour * (1 - scuff[..., None] * 0.35) + SCUFF[None, None, :] * (scuff[..., None] * 0.35)
	colour = colour * (1 - chips[..., None]) + rust * chips[..., None]
	colour *= (0.72 + 0.28 * (1 - grime))[..., None]
	height = (1 - chips) * 0.6 + pits * chips * 0.25 + fbm(rng, shape, (48, 48), 2) * 0.08
	gloss = 0.26 * (1 - chips) + 0.05 * chips
	return np.clip(colour, 0, 1), normal_of(height, 6), gloss


def steel(rng):
	shape = (SIZE, SIZE)
	#brushed along the tube, with the dull patchwork zinc leaves and rust starting where it has worn through
	brush = fbm(rng, shape, (96, 2), 3)
	patch = fbm(rng, shape, (10, 10), 4)
	bloom = smooth(0.66, 0.78, fbm(rng, shape, (8, 8)) * 0.5 + fbm(rng, shape, (40, 40), 3) * 0.5)
	grime = fbm(rng, shape, (5, 5)) * 0.6 + fbm(rng, shape, (64, 64), 2) * 0.4
	colour = STEEL[None, None, :] * (0.78 + 0.16 * brush + 0.14 * patch)[..., None]
	colour = colour * (1 - bloom[..., None] * 0.6) + RUST[None, None, :] * (bloom[..., None] * 0.6)
	colour *= (0.78 + 0.22 * (1 - grime))[..., None]
	height = brush * 0.25 + (1 - bloom) * 0.2 + fbm(rng, shape, (64, 64), 2) * 0.1
	gloss = 0.42 * (1 - bloom) + 0.08 * bloom
	return np.clip(colour, 0, 1), normal_of(height, 3), gloss


def write(image, name, texture_format, work):
	png = work / f"{name}.png"
	image.save(png)
	OUT.mkdir(parents=True, exist_ok=True)
	command = [str(TEXCONV), "-nologo", "-y", "-dx9", "-m", "0", "-f", texture_format,
		"-o", subprocess.check_output(["wslpath", "-w", str(OUT)]).decode().strip(),
		subprocess.check_output(["wslpath", "-w", str(png)]).decode().strip()]
	subprocess.run(command, check=True, capture_output=True)
	if not (OUT / f"{name}.dds").exists():
		raise RuntimeError(f"texconv did not write {name}.dds")


def main():
	rng = np.random.default_rng(SEED)
	with tempfile.TemporaryDirectory() as folder:
		work = Path(folder)
		for name, painter in (("skatepark_rail", enamel), ("skatepark_steel", steel)):
			diffuse, normal, gloss = painter(rng)
			write(Image.fromarray(np.uint8(diffuse * 255 + 0.5)), name, "BC1_UNORM", work)
			rgba = np.dstack((normal * 0.5 + 0.5, gloss))
			write(Image.fromarray(np.uint8(np.clip(rgba, 0, 1) * 255 + 0.5), "RGBA"), f"{name}_n", "BC3_UNORM", work)
			print(f"wrote {OUT / name}.dds and {name}_n.dds")


if __name__ == "__main__":
	main()
