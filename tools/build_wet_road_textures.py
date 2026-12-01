"""Wet twins of the road textures the race tracks use: darker, glossier, with standing water painted in.

The plugin swaps a road shape onto its twin while the ground is wet (drivables/WetRoads.cpp).
Sources are the vanilla strip from Fallout - Textures2.bsa and the Repconn Arena asphalt.
"""
import argparse
import io
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'mod/textures/drivables/wet'
DARKEN, PUDDLE_DARKEN = 0.70, 0.80
#how far the wet normal leans to flat, and the gloss a wet road carries outside standing water
FLATTEN, GLOSS = 0.55, 150
#share of the surface under standing water
COVER = 0.16


def puddles(size):
	"""Tileable blotches, 1 inside standing water, soft at the rim."""
	v, u = np.mgrid[0:size, 0:size] / size
	rng = np.random.default_rng(20261127)
	field = np.zeros((size, size))
	for _ in range(9):
		fx, fy = rng.integers(1, 5, 2) * rng.choice([-1, 1], 2)
		field += rng.uniform(0.5, 1.0) * np.cos(2 * np.pi * (fx * u + fy * v) + rng.uniform(0, 2 * np.pi))
	edge = np.quantile(field, 1 - COVER)
	soft = (field - edge) / (0.12 * field.std()) + 0.5
	soft = np.clip(soft, 0, 1)
	return soft * soft * (3 - 2 * soft)


def diffuse(image):
	rgba = np.asarray(image.convert('RGBA')).astype(np.float64)
	mask = puddles(rgba.shape[0])[..., None]
	rgb = rgba[..., :3]
	grey = rgb.mean(axis=2, keepdims=True)
	#wet tarmac loses a little colour as well as light
	rgb = (rgb * 0.85 + grey * 0.15) * DARKEN
	rgb *= 1 - (1 - PUDDLE_DARKEN) * mask
	return Image.fromarray(np.dstack([rgb, rgba[..., 3:]]).round().clip(0, 255).astype(np.uint8), 'RGBA')


def normal(image):
	rgba = np.asarray(image.convert('RGBA')).astype(np.float64)
	mask = puddles(rgba.shape[0])
	flat = np.array([128.0, 128.0, 255.0])
	lean = (FLATTEN + (1 - FLATTEN) * mask)[..., None]
	rgb = rgba[..., :3] * (1 - lean) + flat * lean
	gloss = np.maximum(rgba[..., 3], GLOSS) * (1 - mask) + 255 * mask
	return Image.fromarray(np.dstack([rgb, gloss]).round().clip(0, 255).astype(np.uint8), 'RGBA')


def write(image, path, compression):
	levels = image.size[0].bit_length()
	with tempfile.TemporaryDirectory() as tmp:
		png = Path(tmp) / 'wet.png'
		image.save(png)
		path.parent.mkdir(parents=True, exist_ok=True)
		subprocess.run(['convert', str(png), '-define', f'dds:compression={compression}',
			'-define', f'dds:mipmaps={levels - 1}', str(path)], check=True)
	check = Image.open(path)
	assert check.size == image.size, path


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument('--bsa', default='/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Textures2.bsa')
	args = parser.parse_args()
	bsa = BSAReader(args.bsa)
	strip = Image.open(io.BytesIO(bsa.extract('textures\\landscape\\roads\\roadwastelandstrip01.dds')))
	strip_n = Image.open(io.BytesIO(bsa.extract('textures\\landscape\\roads\\roadwasteland01_n.dds')))
	arena = Image.open(ROOT / 'mod/textures/drivables/repconn_arena/asphalt.dds')
	arena_n = Image.open(ROOT / 'mod/textures/drivables/repconn_arena/asphalt_n.dds')
	write(diffuse(strip), OUT / 'roadwastelandstrip01.dds', 'dxt1')
	write(normal(strip_n), OUT / 'roadwasteland01_n.dds', 'dxt5')
	write(diffuse(arena), OUT / 'repconn_asphalt.dds', 'dxt1')
	write(normal(arena_n), OUT / 'repconn_asphalt_n.dds', 'dxt5')
	for path in sorted(OUT.glob('*.dds')):
		print(path.relative_to(ROOT), path.stat().st_size)


if __name__ == '__main__':
	main()
