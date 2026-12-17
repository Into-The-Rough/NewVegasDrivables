#!/usr/bin/env python3
"""Compose the Highwayman body sheet from bake_highwayman_body.py's layers.

The paint is the source body paint with its value range widened, then weathered
by the car's own shape: grime where the occlusion bake is dark and in concave
creases, bare metal chipped along convex edges, rust rising from the sills. The
rust freckles and fine grain come from Poly Haven's Rusty Metal 02 (CC0),
projected onto the car and tinted to its colours. The source bullet holes are
redrawn crisp where the source paints them. The chrome cells are atlas 0's,
scaled into the squares the bake packed for them, and the clean rust patch keeps
the source paint with no weathering. Normal, gloss and environment mask follow
make_highwayman_textures.py, so the body sheet drops into the atlas 0 slots.

The shipped diffuse is the hand repaint in assets/source/highwayman-body-repaint,
with the fuel cap and the engine bay's patch cell of the composed sheet put back
and a mip chain added. The composed diffuse still makes the hulk."""

import argparse
import json
import math
import re
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

from highwayman_data import ATLAS_LAYOUTS, ATLAS_PADDING, ATLAS_SIZE, atlas_box
from make_highwayman_textures import environment_mask, hulk_image
from reduce_environment_masks import reduce_masks
from reduce_highwayman_normals import reduce_normals


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "assets/work/highwayman-body"
ATLAS = ROOT / "assets/work/highwayman/textures_png"
SOURCE = ROOT / "assets/source/fallout-2-highwayman/original/textures"
DDS = ROOT / "mod/textures/drivables"
TEXCONV = Path("/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe")
REPAINT = ROOT / "assets/source/highwayman-body-repaint/highwayman_body_d.dds"
FUEL_CAP = ROOT / "drivables/HighwaymanFuelCap.h"
#the cap is kept whole to this share of its radius and faded out by the second
CAP_KEEP, CAP_FADE = 0.9, 1.05
DDS_HEADER = 128
SIZE = 4096
#body texels kept from the bake, inside its 8 px margin, the rest is filled from them
COVER_MARGIN = 3
SEED = 7
GRADE_SIGMA = 76.8
GRADE_LOW, GRADE_DETAIL, GRADE_SATURATION = 1.8, 2.3, 1.25
GRADE_GAIN = 0.9
#the bake's roughness carries none of the painted corrosion, so the finish dulls where the composer paints it
PAINT_GLOSS = 0.75
METAL_GLOSS = 0.45
GLOSS_CORROSION = 0.8
GLOSS_GRIME = 0.4
RUST = (0.36, 0.17, 0.08)
PHOTO_TINT = (0.78, 0.42, 0.24)
BARE_METAL = (0.62, 0.61, 0.6)
#holes the source paints this large or larger, in source pixels, are redrawn
HOLE_RADIUS = 3.4
HOLE_SCALE = 1.15 * 1.5
HOLE_RING = (0.72, 0.71, 0.70)
HOLE_CORE = (0.05, 0.04, 0.04)
HOLE_HALO = (0.33, 0.17, 0.09)
SOURCE_SIZE = 2048


def load(name, mode="RGB", size=SIZE):
	image = Image.open(WORK / f"{name}.png").convert(mode)
	if image.size[0] != size:
		image = image.resize((size, size), Image.Resampling.BICUBIC)
	return np.asarray(image, dtype=np.float32) / 255


def to_image(array, mode):
	return Image.fromarray((np.clip(array, 0, 1) * 255 + 0.5).astype(np.uint8), mode)


def luminance(rgb):
	return rgb @ np.array([0.299, 0.587, 0.114], np.float32)


def pixel(uv):
	#blender uv to sheet pixel, y down
	return uv[..., 0] * SIZE, (1 - uv[..., 1]) * SIZE


def coverage(triangles):
	image = Image.new("L", (SIZE, SIZE), 0)
	draw = ImageDraw.Draw(image)
	for corners in triangles:
		x, y = pixel(corners)
		draw.polygon(list(zip(x, y)), fill=255)
	return ndimage.binary_dilation(np.asarray(image) > 0, iterations=COVER_MARGIN)


def quad(corners):
	image = Image.new("L", (SIZE, SIZE), 0)
	x, y = pixel(np.array(corners))
	ImageDraw.Draw(image).polygon(list(zip(x, y)), fill=255)
	return np.asarray(image) > 0


def grade(albedo, mask):
	value = luminance(albedo)
	mean = value[mask].mean()
	low = ndimage.gaussian_filter(value, GRADE_SIGMA)
	graded = mean * GRADE_GAIN + (low - mean) * GRADE_LOW + (value - low) * GRADE_DETAIL
	ratio = np.where(value > 1e-3, graded / np.maximum(value, 1e-3), 1)[..., None]
	out = albedo * ratio
	grey = luminance(out)[..., None]
	return grey + (out - grey) * GRADE_SATURATION


class Noise:
	def __init__(self):
		self.rng = np.random.default_rng(SEED)

	def __call__(self, scale, octaves):
		total = np.zeros((SIZE, SIZE), np.float32)
		amplitude, weight = 1.0, 0.0
		for octave in range(octaves):
			step = max(1, int(scale / 2 ** octave))
			small = self.rng.standard_normal((SIZE // step + 2, SIZE // step + 2)).astype(np.float32)
			grown = np.asarray(Image.fromarray(small).resize((small.shape[1] * step, small.shape[0] * step),
				Image.Resampling.BICUBIC))[:SIZE, :SIZE]
			total += grown * amplitude
			weight += amplitude
			amplitude *= 0.5
		total /= weight
		return (total - total.mean()) / total.std()


def edge_masks():
	convex, concave = Image.new("F", (SIZE, SIZE), 0), Image.new("F", (SIZE, SIZE), 0)
	draw = {1.0: ImageDraw.Draw(convex), -1.0: ImageDraw.Draw(concave)}
	for ax, ay, bx, by, angle, sign, faces in np.load(WORK / "edges.npy"):
		strength = float(np.clip((angle - math.radians(20)) / math.radians(50), 0.2, 1.0)) * (0.6 if faces == 1 else 1.0)
		draw[sign].line([(ax * SIZE, (1 - ay) * SIZE), (bx * SIZE, (1 - by) * SIZE)], fill=strength, width=10)
	return ndimage.gaussian_filter(np.asarray(convex), 3), ndimage.gaussian_filter(np.asarray(concave), 5)


def source_holes():
	albedo = np.asarray(Image.open(SOURCE / "Korpus_albedo.jpeg").convert("RGB"), dtype=np.float32) / 255
	value, low = albedo.max(2), albedo.min(2)
	saturation = (value - low) / np.maximum(value, 1e-3)
	background = ndimage.median_filter(value, size=31)
	mask = ndimage.binary_opening(((value - background) > 0.18) & (saturation < 0.2) & (background > 0.15))
	labels, count = ndimage.label(mask)
	holes = []
	for index, box in enumerate(ndimage.find_objects(labels)):
		area = float((labels[box] == index + 1).sum())
		height, width = box[0].stop - box[0].start, box[1].stop - box[1].start
		radius = math.sqrt(area / math.pi)
		if 12 <= area <= 400 and 0.5 < height / width < 2 and area / (height * width) > 0.5 and radius >= HOLE_RADIUS:
			y, x = ndimage.center_of_mass(mask, labels, index + 1)
			holes.append((x, y, radius))
	return holes


def draw_holes(paint, layout):
	source, new, position = layout["source"], layout["new"], layout["position"]
	count = 0
	for x, y, radius in source_holes():
		point = np.array([x / SOURCE_SIZE, 1 - y / SOURCE_SIZE])
		a, b, c = source[:, 0], source[:, 1], source[:, 2]
		v0, v1, v2 = b - a, c - a, point - a
		den = v0[:, 0] * v1[:, 1] - v1[:, 0] * v0[:, 1]
		valid = np.abs(den) > 1e-12
		safe = np.where(valid, den, 1)
		l1 = np.where(valid, (v2[:, 0] * v1[:, 1] - v1[:, 0] * v2[:, 1]) / safe, -1)
		l2 = np.where(valid, (v0[:, 0] * v2[:, 1] - v2[:, 0] * v0[:, 1]) / safe, -1)
		for t in np.flatnonzero(valid & (l1 >= -1e-4) & (l2 >= -1e-4) & (l1 + l2 <= 1 + 1e-4)):
			centre = new[t, 0] + l1[t] * (new[t, 1] - new[t, 0]) + l2[t] * (new[t, 2] - new[t, 0])
			area = 0.5 * np.linalg.norm(np.cross(position[t, 1] - position[t, 0], position[t, 2] - position[t, 0]))
			density = []
			for sheet, size in ((source, SOURCE_SIZE), (new, SIZE)):
				e1, e2 = sheet[t, 1] - sheet[t, 0], sheet[t, 2] - sheet[t, 0]
				density.append(math.sqrt(abs(e1[0] * e2[1] - e1[1] * e2[0]) / 2 * size ** 2 / max(area, 1e-9)))
			r = radius / density[0] * density[1] * HOLE_SCALE
			cx, cy = centre[0] * SIZE, (1 - centre[1]) * SIZE
			k = int(r * 2) + 3
			y0, y1 = max(0, int(cy) - k), min(SIZE, int(cy) + k)
			x0, x1 = max(0, int(cx) - k), min(SIZE, int(cx) + k)
			yy, xx = np.mgrid[y0:y1, x0:x1].astype(np.float32)
			theta = np.arctan2(yy - cy, xx - cx)
			ragged = 1 + 0.07 * np.sin(theta * 3 + count) + 0.05 * np.sin(theta * 7 + 2 * count) \
				+ 0.04 * np.sin(theta * 13 + 3 * count)
			d = np.hypot(xx - cx, yy - cy) / (r * ragged)
			region = paint[y0:y1, x0:x1]
			halo = np.clip(1 - (d * 1.5 - 1) / 1.2, 0, 1) * (d * 1.5 > 1)
			region = region * (1 - 0.35 * halo[..., None]) + np.array(HOLE_HALO) * 0.35 * halo[..., None]
			ring = np.clip((1 - d) * 6, 0, 1)
			region = region * (1 - ring[..., None]) + np.array(HOLE_RING) * ring[..., None]
			core = np.clip((0.42 - d) * 10, 0, 1)
			region = region * (1 - core[..., None]) + np.array(HOLE_CORE) * core[..., None]
			paint[y0:y1, x0:x1] = region
			count += 1
	return count


def chrome_cell(sheet, material, corners, channels):
	#atlas 0's cell, padding included, mapped into its packed square
	_, left, top, width, _ = atlas_box(material)
	inner = width - ATLAS_PADDING * 2
	c0, c1, c3 = (np.array(corners[i]) for i in (0, 1, 3))
	pad = ATLAS_PADDING / inner
	lo, hi = -pad, 1 + pad
	square = np.array([c0 + lo * (c1 - c0) + lo * (c3 - c0), c0 + hi * (c1 - c0) + lo * (c3 - c0),
		c0 + hi * (c1 - c0) + hi * (c3 - c0), c0 + lo * (c1 - c0) + hi * (c3 - c0)])
	mask = quad(square)
	ys, xs = np.nonzero(mask)
	uv = np.stack([(xs + 0.5) / SIZE, 1 - (ys + 0.5) / SIZE], -1)
	basis = np.stack([c1 - c0, c3 - c0], 1)
	local = np.linalg.solve(basis, (uv - c0).T).T
	sx = left + ATLAS_PADDING + local[:, 0] * inner - 0.5
	sy = top + ATLAS_PADDING + (1 - local[:, 1]) * inner - 0.5
	values = sheet if sheet.ndim == 3 else sheet[..., None]
	out = np.zeros((len(xs), values.shape[2]), np.float32)
	for channel in range(values.shape[2]):
		out[:, channel] = ndimage.map_coordinates(values[..., channel], [sy, sx], order=1, mode="nearest")
	return mask, ys, xs, out[:, :channels] if sheet.ndim == 3 else out[:, 0]


def fill_gutters(image, filled):
	_, (iy, ix) = ndimage.distance_transform_edt(~filled, return_indices=True)
	return image[iy, ix]


def compose(layers=None, redraw_holes=True):
	#layers overrides the bake's sheets by name, holes are redrawn where the source paints them
	def layer(name, mode="RGB"):
		return layers[name].copy() if layers and name in layers else load(name, mode)

	report = json.loads((WORK / "layout.json").read_text(encoding="utf-8"))
	layout = np.load(WORK / "layout.npz")
	cells = report["cells"]
	body = coverage(layout["new"])
	reserved = {name: quad(corners) for name, corners in cells.items()}
	for mask in reserved.values():
		body &= ~mask
	albedo = layer("albedo")
	normal = layer("normal")
	#texels the bake never reached, on slivers with no 3d area, are filled like gutters
	body &= normal.max(2) > 0
	occlusion = layer("occlusion", "L")
	height = layer("height", "L")
	roughness = layer("roughness", "L")
	metallic = layer("metallic", "L")
	photo = layer("photo")
	base = grade(albedo, body)
	noise = Noise()
	convex, concave = edge_masks()
	chips = noise(10, 4)
	wear = np.clip((convex * 1.6 - 0.35) * 3, 0, 1) * np.clip((chips * 0.9 + 0.2) * 3, 0, 1) * (occlusion > 0.6)
	grime = np.clip(concave * 1.2 + (1 - occlusion) * 1.1, 0, 1)
	low = np.clip((0.42 - height) / 0.3, 0, 1)
	broad = noise(60, 5)
	rust = np.clip((low * 1.3 + broad * 0.45 + (1 - occlusion) * 0.4 - 0.75) * 3, 0, 1) \
		* np.clip(noise(5, 3) * 0.6 + 0.6, 0, 1)
	paint = base * (0.55 + 0.45 * (1 - grime))[..., None]
	peak, floor = photo.max(2), photo.min(2)
	freckles = np.clip(((peak - floor) / np.maximum(peak, 1e-3) - 0.25) * 3, 0, 1)
	corrosion = np.clip(freckles * np.clip(rust * 1.2 + low * 0.3, 0, 1) * 1.3, 0, 1)
	paint = paint * (1 - corrosion[..., None]) + (luminance(photo)[..., None] * np.array(PHOTO_TINT)) * corrosion[..., None]
	grain = luminance(photo)
	paint *= (1 + np.clip((grain - ndimage.gaussian_filter(grain, 3)) * 1.6, -0.2, 0.2))[..., None]
	metal = np.array(BARE_METAL, np.float32) * (0.85 + 0.15 * chips[..., None].clip(-1, 1))
	paint = paint * (1 - wear[..., None]) + metal * wear[..., None]
	holes = draw_holes(paint, layout) if redraw_holes else 0
	diffuse = np.where(body[..., None], paint, 0)
	diffuse = np.where(reserved["patch"][..., None], base, diffuse)
	normal[..., 1] = 1 - normal[..., 1]
	dull = (1 - GLOSS_CORROSION * corrosion) * (1 - GLOSS_GRIME * grime)
	gloss = (np.minimum(1 - roughness, PAINT_GLOSS) * dull) * (1 - wear) + METAL_GLOSS * wear
	normal = np.concatenate([normal, np.where(body, gloss, 1 - roughness)[..., None]], -1)
	mask = environment_mask(roughness, metallic) * np.where(body, dull, 1)
	filled = body | reserved["patch"]
	atlas_diffuse = np.asarray(Image.open(ATLAS / "highwayman_d.png").convert("RGB"), dtype=np.float32) / 255
	atlas_normal = np.asarray(Image.open(ATLAS / "highwayman_n.png").convert("RGBA"), dtype=np.float32) / 255
	atlas_mask = np.asarray(Image.open(ATLAS / "highwayman_m.png").convert("L"), dtype=np.float32) / 255
	for material in ATLAS_LAYOUTS[0]:
		if material not in cells:
			continue
		area, ys, xs, values = chrome_cell(atlas_diffuse, material, cells[material], 3)
		diffuse[ys, xs] = values
		_, _, _, values = chrome_cell(atlas_normal, material, cells[material], 4)
		normal[ys, xs] = values
		_, _, _, values = chrome_cell(atlas_mask, material, cells[material], 1)
		mask[ys, xs] = values
		filled |= area
	diffuse, normal, mask = (fill_gutters(sheet, filled) for sheet in (diffuse, normal, mask))
	return diffuse, normal, mask, holes, report


def fuel_cap():
	number = r"([\d.]+)f?\s*/\s*(\d+)"
	match = re.search(r"\{kShape,\s*" + r",\s*".join([number] * 3) + r"\s*\}", FUEL_CAP.read_text())
	return [float(match[i]) / float(match[i + 1]) for i in (1, 3, 5)]


def repaint(composed):
	source = REPAINT.read_bytes()
	paint = np.asarray(Image.open(REPAINT).convert("RGB"), dtype=np.float32) / 255
	size = paint.shape[0]
	u, v, radius = fuel_cap()
	yy, xx = np.mgrid[0:size, 0:size]
	distance = np.hypot(xx + 0.5 - u * size, yy + 0.5 - v * size) / (radius * size)
	keep = np.clip((CAP_FADE - distance) / (CAP_FADE - CAP_KEEP), 0, 1)
	#the engine bay is tinted from the patch cell, so it stays the bare material
	patch = quad(json.loads((WORK / "layout.json").read_text(encoding="utf-8"))["cells"]["patch"])
	patch = ndimage.binary_dilation(patch, iterations=ATLAS_PADDING).astype(np.uint8) * 255
	keep = np.maximum(keep, np.asarray(Image.fromarray(patch).resize((size, size), Image.Resampling.BOX), dtype=np.float32) / 255)
	original = np.asarray(to_image(composed, "RGB").resize((size, size), Image.Resampling.BOX), dtype=np.float32) / 255
	paint = paint * (1 - keep[..., None]) + original * keep[..., None]
	with tempfile.TemporaryDirectory() as folder:
		png = Path(folder) / REPAINT.with_suffix(".png").name
		to_image(paint, "RGB").save(png)
		texconv(png, "BC1_UNORM", True)
	target = DDS / REPAINT.name
	built = target.read_bytes()
	#blocks nothing was put back into keep the repaint's own bytes, only the mips are new
	shape = (size // 4, size // 4, 8)
	count = shape[0] * shape[1] * 8
	blocks = np.frombuffer(built, np.uint8, count, DDS_HEADER).reshape(shape).copy()
	kept = keep.reshape(size // 4, 4, size // 4, 4).max((1, 3)) == 0
	blocks[kept] = np.frombuffer(source, np.uint8, count, DDS_HEADER).reshape(shape)[kept]
	target.write_bytes(built[:DDS_HEADER] + blocks.tobytes() + built[DDS_HEADER + count:])


def texconv(png, format, alpha):
	command = [str(TEXCONV), "-nologo", "-y", "-dx9", "-m", "0", "-f", format]
	if alpha:
		command.append("-sepalpha")
	command += ["-o", subprocess.check_output(["wslpath", "-w", str(DDS)], text=True).strip(),
		subprocess.check_output(["wslpath", "-w", str(png)], text=True).strip()]
	subprocess.run(command, check=True, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--no-dds", action="store_true")
	args = parser.parse_args()
	diffuse, normal, mask, holes, report = compose()
	opaque = np.concatenate([diffuse, np.ones(diffuse.shape[:2] + (1,), np.float32)], -1)
	sheets = {
		"highwayman_body_d": to_image(opaque, "RGBA"),
		"highwayman_body_n": to_image(normal, "RGBA"),
		"highwayman_body_m": to_image(mask, "L"),
	}
	sheets["highwayman_body_hulk_d"] = hulk_image(sheets["highwayman_body_d"])
	for name, image in sheets.items():
		image.save(ATLAS / f"{name}.png", optimize=True)
	print(f"body sheet: {report['texels_per_unit']:.2f} texels per unit, {holes} holes redrawn")
	if args.no_dds:
		return
	for name, (format, alpha) in {"highwayman_body_hulk_d": ("BC1_UNORM", True),
			"highwayman_body_n": ("BC3_UNORM", True), "highwayman_body_m": ("BC1_UNORM", False)}.items():
		texconv(ATLAS / f"{name}.png", format, alpha)
	repaint(diffuse)
	reduce_masks(DDS, DDS, ('highwayman_body_m.dds',))
	reduce_normals(DDS, DDS, ('highwayman_body_n.dds',))


if __name__ == "__main__":
	main()
