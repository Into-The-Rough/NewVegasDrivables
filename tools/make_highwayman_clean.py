#!/usr/bin/env python3
"""Compose the clean Highwayman sheets: the C paint without its bullet holes and scrapes.

The holes and the diagonal bonnet scratch are found on the baked source paint as
bright grey marks standing above the local paint. The strafed strip beside the
fuel cap is a box on the source sheet, carried onto the bake through its face
map. Every mark is filled in albedo, roughness, metallic and normal before the
weathering runs, so rust, grime and edge chips land as on the C sheet and no
hole is redrawn. The fill takes its low frequencies from the surrounding paint
and its grain from a clean donor square. The interior door cards on atlas 1
lose their chipped mottling the same way and go out as a second diffuse."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

import make_highwayman_body as body_sheet
from highwayman_data import atlas_box
from reduce_highwayman_normals import reduce_normals
from make_highwayman_body import ATLAS, DDS, SIZE, SOURCE_SIZE, WORK, load, pixel, quad, texconv, to_image


BODY = "highwayman_clean_body"
TRIM = "highwayman_clean_1"
MASK_SIZE = 2048
#scrapes on the source Korpus sheet, pixels, y down: the strafed strip beside the fuel cap and
#the diagonal bonnet scratch
SCRAPES = (
	((340, 1690), (560, 1690), (560, 2048), (340, 2048)),
	((516, 1300), (464, 1280), (344, 1590), (396, 1610)),
)
#marks brighter than the local paint by this much, grey, are holes or scratches
HOLE_BRIGHT, HOLE_SATURATION, HOLE_AREA, HOLE_GROW = 0.18, 0.2, (25, 3000), 8
HOLE_INSET = 6
SCRATCH_BRIGHT, SCRATCH_SATURATION, SCRATCH_INSET, SCRATCH_GROW = 0.12, 0.16, 6, 3
MIN_AREA = 25
#the fuel cap and the badge are darker than any paint
DARK = 0.12
BACKGROUND_SCALE, BACKGROUND_SIZE = 4, 15
#fills take the paint tone from this close in near their edge and from wider out deep inside
LOW_SIGMA, DEEP_SIGMA, DEEP_START, DEEP_RANGE = 12, 48, 8, 24
DONOR = 384
#interior door cards: texels below this share of the cell's brightness are chipped
CARD_LIGHT_PERCENTILE = 55


def saturation(albedo):
	value, low = albedo.max(2), albedo.min(2)
	return value, (value - low) / np.maximum(value, 1e-3)


def nearest(source):
	_, (iy, ix) = ndimage.distance_transform_edt(~source, return_indices=True)
	return iy, ix


def background(value, body):
	iy, ix = nearest(body)
	filled = Image.fromarray(value[iy, ix])
	small = np.asarray(filled.resize((SIZE // BACKGROUND_SCALE,) * 2, Image.Resampling.BOX))
	median = ndimage.median_filter(small, size=BACKGROUND_SIZE)
	return np.asarray(Image.fromarray(median).resize((SIZE, SIZE), Image.Resampling.BILINEAR))


def components(mask, area, round=False):
	labels, count = ndimage.label(mask)
	keep = np.zeros(count + 1, bool)
	for index, box in enumerate(ndimage.find_objects(labels)):
		pixels = labels[box] == index + 1
		size = int(pixels.sum())
		if not area[0] <= size <= area[1]:
			continue
		if round:
			height, width = pixels.shape
			if not (0.5 < height / width < 2 and size / (height * width) > 0.45):
				continue
		keep[index + 1] = True
	return keep[labels]


def marks(albedo, body):
	value, chroma = saturation(albedo)
	bright = value - background(value, body)
	inside = ndimage.distance_transform_edt(body)
	holes = ndimage.binary_opening(body & (bright > HOLE_BRIGHT) & (chroma < HOLE_SATURATION) & (inside > HOLE_INSET))
	holes = ndimage.binary_dilation(components(holes, HOLE_AREA, round=True), iterations=HOLE_GROW)
	scratches = ndimage.binary_opening(body & (bright > SCRATCH_BRIGHT) & (chroma < SCRATCH_SATURATION)
		& (inside > SCRATCH_INSET))
	scratches = ndimage.binary_dilation(components(scratches, (MIN_AREA, SIZE * SIZE)), iterations=SCRATCH_GROW)
	return holes, scratches


def scrapes(layout):
	#faces whose source centroid sits in a scrape polygon, drawn where the bake put them
	source, new = layout["source"], layout["new"]
	centroid = source.mean(1)
	x, y = centroid[:, 0] * SOURCE_SIZE, (1 - centroid[:, 1]) * SOURCE_SIZE
	authored = Image.new("L", (SOURCE_SIZE, SOURCE_SIZE), 0)
	for polygon in SCRAPES:
		ImageDraw.Draw(authored).polygon(polygon, fill=255)
	authored = np.asarray(authored) > 0
	chosen = authored[np.clip(y.astype(int), 0, SOURCE_SIZE - 1), np.clip(x.astype(int), 0, SOURCE_SIZE - 1)]
	image = Image.new("L", (SIZE, SIZE), 0)
	draw = ImageDraw.Draw(image)
	for corners in new[chosen]:
		px, py = pixel(corners)
		draw.polygon(list(zip(px, py)), fill=255)
	return ndimage.binary_dilation(np.asarray(image) > 0, iterations=2)


def donor_block(sheet, clean):
	distance = ndimage.distance_transform_edt(clean)
	cy, cx = np.unravel_index(int(distance.argmax()), distance.shape)
	half = min(DONOR // 2, int(distance[cy, cx]) - 2)
	block = sheet[cy - half:cy + half, cx - half:cx + half]
	detail = block - ndimage.gaussian_filter(block, (LOW_SIGMA, LOW_SIGMA) + (0,) * (block.ndim - 2))
	rows, columns = sheet.shape[:2]
	reps = (rows // detail.shape[0] + 1, columns // detail.shape[1] + 1) + (1,) * (block.ndim - 2)
	return np.tile(detail, reps)[:rows, :columns], (cy, cx, half)


def fill(sheet, mask, clean, grain):
	iy, ix = nearest(clean)
	spread = sheet[iy, ix]
	extra = (0,) * (sheet.ndim - 2)
	near = ndimage.gaussian_filter(spread, (LOW_SIGMA, LOW_SIGMA) + extra)
	deep = ndimage.gaussian_filter(spread, (DEEP_SIGMA, DEEP_SIGMA) + extra)
	weight = np.clip((ndimage.distance_transform_edt(mask) - DEEP_START) / DEEP_RANGE, 0, 1)
	if sheet.ndim == 3:
		weight = weight[..., None]
	low = near * (1 - weight) + deep * weight
	filled = low + grain if grain is not None else low
	return np.where(mask if sheet.ndim == 2 else mask[..., None], np.clip(filled, 0, 1), sheet)


def clean_layers(preview=None):
	layout = np.load(WORK / "layout.npz")
	albedo = load("albedo")
	normal = load("normal")
	roughness = load("roughness", "L")
	metallic = load("metallic", "L")
	report = json.loads((WORK / "layout.json").read_text(encoding="utf-8"))
	body = normal.max(2) > 0
	for corners in report["cells"].values():
		body &= ~quad(corners)
	holes, scratches = marks(albedo, body)
	strip = scrapes(layout) & body
	value = albedo.max(2)
	dark = value < DARK
	mask = (holes | scratches | strip) & body & ~dark
	clean = body & ~mask & ~dark
	grain, donor = donor_block(albedo, clean)
	layers = {
		"albedo": fill(albedo, mask, clean, grain),
		"roughness": fill(roughness, mask, clean, donor_block(roughness, clean)[0]),
		"metallic": fill(metallic, mask, clean, None),
		"normal": fill(normal, mask, clean, None),
	}
	counts = {"holes": int(holes.sum()), "scratches": int(scratches.sum()), "strip": int(strip.sum()),
		"filled": int(mask.sum()), "donor": donor}
	if preview:
		overlay = albedo.copy()
		overlay[scratches & mask] = (0, 1, 0)
		overlay[strip & mask] = (0, 0.4, 1)
		overlay[holes & mask] = (1, 0, 0)
		cy, cx, half = donor
		overlay[cy - half:cy + half, cx - half:cx - half + 4] = (1, 1, 0)
		for name, sheet in (("overlay", overlay), ("clean", layers["albedo"]), ("normal", layers["normal"])):
			image = to_image(sheet, "RGB")
			image.resize((2048, 2048)).save(preview / f"{name}.png")
			image.crop((2000, 2600, 3000, 3600)).save(preview / f"{name}_b.png")
			image.crop((0, 2200, 1400, 3600)).save(preview / f"{name}_a.png")
	return layers, counts


def clean_interior():
	atlas = Image.open(ATLAS / "highwayman_1_d.png").convert("RGBA")
	_, left, top, width, height = atlas_box("Interior")
	cell = np.asarray(atlas.crop((left, top, left + width, top + height)).convert("RGB"), dtype=np.float32) / 255
	luminance = body_sheet.luminance(cell)
	present = luminance > 0.02
	light = present & (luminance >= np.percentile(luminance[present], CARD_LIGHT_PERCENTILE))
	grain, _ = donor_block(cell, light)
	cell = fill(cell, present & ~light, light, grain)
	atlas.paste(to_image(cell, "RGB"), (left, top))
	return atlas


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--preview", type=Path)
	parser.add_argument("--no-dds", action="store_true")
	args = parser.parse_args()
	if args.preview:
		args.preview.mkdir(parents=True, exist_ok=True)
	layers, counts = clean_layers(args.preview)
	diffuse, normal, mask, _, report = body_sheet.compose(layers, redraw_holes=False)
	opaque = np.concatenate([diffuse, np.ones(diffuse.shape[:2] + (1,), np.float32)], -1)
	sheets = {
		f"{BODY}_d": to_image(opaque, "RGBA"),
		f"{BODY}_n": to_image(normal, "RGBA"),
		f"{BODY}_m": to_image(mask, "L").resize((MASK_SIZE, MASK_SIZE), Image.Resampling.BOX),
		f"{TRIM}_d": clean_interior(),
	}
	for name, image in sheets.items():
		image.save(ATLAS / f"{name}.png", optimize=True)
	print(f"clean sheet: {report['texels_per_unit']:.2f} texels per unit, {counts}")
	if args.no_dds:
		return
	for name, (format, alpha) in {f"{BODY}_d": ("BC1_UNORM", True), f"{BODY}_n": ("BC3_UNORM", True),
			f"{BODY}_m": ("BC1_UNORM", False), f"{TRIM}_d": ("BC1_UNORM", True)}.items():
		texconv(ATLAS / f"{name}.png", format, alpha)
	reduce_normals(DDS, DDS, (f"{BODY}_n.dds",))


if __name__ == "__main__":
	main()
