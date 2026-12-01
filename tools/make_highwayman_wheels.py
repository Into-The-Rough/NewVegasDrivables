#!/usr/bin/env python3
"""Compose the Highwayman wheel sheets from projected donor wheels.

remap_highwayman_wheels.py lays every wheel across one sheet: u is the angle
around the axle folded at the top and bottom of the wheel, v is the distance
along highwayman_wheel_profile.PROFILE from the hub centre over the dish, the
rim lip, the sidewall and the tread, and back inside to the barrel.
bake_highwayman_wheels.py casts a ray from each texel at a donor wheel and
records the hit: its normal in the sheet frame, its material and its uv. This
turns those records into sheets. The showroom wheel comes from the Classic
Wheel by kryoxshade, a modelled pressed steel wheel with a chrome cap whose
materials are flat colours, so each material is given a finish here. The
weathered wheel comes from the photogrammetry scan by hoxsvl, whose colour,
roughness and occlusion maps are read at the hit uv."""

import argparse
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	env = os.environ.copy()
	env["PYTHONHASHSEED"] = "0"
	os.execve(sys.executable, [sys.executable] + sys.argv, env)

import numpy as np
from PIL import Image
from scipy import ndimage

from highwayman_wheel_profile import SEGMENTS, profile_lengths, segment_of
from make_highwayman_body import ATLAS, ROOT, texconv, to_image


WORK = ROOT / "assets/work/highwayman-wheels"
SOURCE = ROOT / "assets/source"
#finish per donor material: kind, srgb colour (None reads the donor texture)
CLASSIC = {
	"Cw-Rubber": ("rubber", (0.075, 0.075, 0.08)),
	"Material.002": ("chrome", (0.76, 0.76, 0.78)),
	"Material.001": ("paint", (0.66, 0.64, 0.55)),
	"Material.003": ("paint", (0.66, 0.64, 0.55)),
}
SCAN_TEXTURES = SOURCE / "wheel-lowpoly/original/textures"
SCAN_STEMS = {"colour": "hoxsvl_wheel_v1_Diffuse.png", "roughness": "hoxsvl_wheel_v1_Roughness.png", "occlusion": "hoxsvl_wheel_v1_AO.png"}
GLOSS = {"rubber": 0.4, "paint": 0.5, "chrome": 0.95, "steel": 0.3, "worn": 0.22}
REFLECT = {"rubber": 0.05, "paint": 0.18, "chrome": 0.85, "steel": 0.08, "worn": 0.04}
#fine relief read from the scan's own shading, as the scan mesh is coarse
SCAN_BUMP = 0.35
SCAN_LIFT = 1.1
HUB_ROWS = 2.5


def load_projection(name):
	data = np.load(WORK / f"{name}.npz")
	return {key: data[key] for key in data.files}


def fill_missing(sheet, hit):
	if hit.all():
		return sheet
	_, nearest = ndimage.distance_transform_edt(~hit, return_indices=True)
	return sheet[nearest[0], nearest[1]]


def read_texture(path, uv, mode="RGB"):
	image = np.asarray(Image.open(path).convert(mode), np.float32) / 255
	height, width = image.shape[:2]
	x = np.clip(uv[..., 0] % 1.0 * (width - 1), 0, width - 1)
	y = np.clip((1 - uv[..., 1] % 1.0) * (height - 1), 0, height - 1)
	if image.ndim == 2:
		return ndimage.map_coordinates(image, [y, x], order=1, mode="nearest")
	return np.stack([ndimage.map_coordinates(image[..., c], [y, x], order=1, mode="nearest") for c in range(image.shape[2])], -1)


def encode_normal(vector):
	vector = vector / np.maximum(np.linalg.norm(vector, axis=-1, keepdims=True), 1e-6)
	return vector * 0.5 + 0.5


def bump_from(value, strength):
	#a shading map turned into relief: darker pits sink
	size = value.shape[0]
	detail = value - ndimage.gaussian_filter(value, 6)
	gy, gx = np.gradient(detail * strength * size / 64)
	return gx, gy


def zones(size):
	_, cumulative = profile_lengths()
	s = (np.arange(size) + 0.5) / size * cumulative[-1]
	names = np.array(SEGMENTS)[segment_of(s)]
	return np.repeat(names[:, None], size, 1), s


def finish_sheets(colour, normal, kind, hit, s):
	gloss = np.vectorize(GLOSS.get)(kind).astype(np.float32)
	mask = np.vectorize(REFLECT.get)(kind).astype(np.float32)
	colour, normal, gloss, mask = (fill_missing(sheet, hit) for sheet in (colour, normal, gloss, mask))
	hub = s < HUB_ROWS
	colour[hub] = colour[hub].reshape(-1, 3).mean(0)
	normal[hub] = (0.5, 0.5, 1.0)
	return np.clip(colour, 0, 1), np.clip(np.concatenate([normal, gloss[..., None]], -1), 0, 1), np.clip(mask, 0, 1)


def classic_sheets():
	data = load_projection("classic")
	hit, names = data["hit"], [str(n) for n in data["materials"]]
	size = hit.shape[0]
	zone, s = zones(size)
	kind = np.full(hit.shape, "paint", dtype="<U6")
	colour = np.zeros(hit.shape + (3,), np.float32)
	for index, name in enumerate(names):
		material_kind, rgb = CLASSIC.get(name, ("paint", (0.5, 0.5, 0.5)))
		where = hit & (data["material"] == index)
		kind[where] = material_kind
		colour[where] = rgb
	normal = encode_normal(data["normal"])
	return finish_sheets(colour, normal, kind, hit, s)


def scan_sheets():
	data = load_projection("scan")
	hit, uv = data["hit"], data["uv"]
	size = hit.shape[0]
	zone, s = zones(size)
	colour = read_texture(SCAN_TEXTURES / SCAN_STEMS["colour"], uv)
	occlusion = read_texture(SCAN_TEXTURES / SCAN_STEMS["occlusion"], uv, "L")
	roughness = read_texture(SCAN_TEXTURES / SCAN_STEMS["roughness"], uv, "L")
	colour = np.clip(colour * SCAN_LIFT * (0.7 + 0.3 * occlusion)[..., None], 0, 1)
	rubber = np.isin(zone, ("sidewall", "shoulder", "tread"))
	kind = np.where(rubber, "worn", "steel").astype("<U6")
	value = colour.mean(2)
	gx, gy = bump_from(value, SCAN_BUMP)
	vector = data["normal"].copy()
	vector[..., 0] -= gx
	vector[..., 1] -= gy
	normal = encode_normal(vector)
	colour, normal_sheet, mask = finish_sheets(colour, normal, kind, hit, s)
	gloss = fill_missing(np.clip(1 - roughness, 0, 1) * np.where(rubber, 0.55, 0.5), hit)
	normal_sheet[..., 3] = gloss
	return colour, normal_sheet, mask


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--no-dds", action="store_true")
	args = parser.parse_args()
	sheets = {}
	for stem, build in (("highwayman_wheel", scan_sheets), ("highwayman_wheel_clean", classic_sheets)):
		colour, normal, mask = build()
		opaque = np.concatenate([colour, np.ones(colour.shape[:2] + (1,), np.float32)], -1)
		sheets[f"{stem}_d"] = (to_image(opaque, "RGBA"), "BC1_UNORM", True)
		sheets[f"{stem}_n"] = (to_image(normal, "RGBA"), "BC3_UNORM", True)
		sheets[f"{stem}_m"] = (to_image(mask, "L"), "BC1_UNORM", False)
	for name, (image, _, _) in sheets.items():
		image.save(ATLAS / f"{name}.png", optimize=True)
	print(f"wheel sheets: {len(sheets)} written at {sheets['highwayman_wheel_d'][0].size[0]}")
	if args.no_dds:
		return
	for name, (_, format, alpha) in sheets.items():
		texconv(ATLAS / f"{name}.png", format, alpha)


if __name__ == "__main__":
	main()
