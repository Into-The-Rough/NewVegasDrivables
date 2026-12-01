#!/usr/bin/env python3
"""Compose the showroom Highwayman sheets: clean teal paint, a white roof, the embossed
badge kept in relief and a readable number plate.

The paint starts from make_highwayman_clean's filled layers, so no hole or scrape
survives, and is laid down as flat colour shaded only by the car's own occlusion
and panel seams, with a fine flake grain. The roof is every upward face above the
drip rail, read from the bake's face positions. The HIGHWAYMAN badge is found by
drawing its text through the bake's source to sheet affine and keeps the bake's
full relief there. Worn paint in the source darkens and dulls the showroom paint
through one wear scalar. The chrome cells come from
atlas 0 as on the C sheet. The number plate gets a sheet of its own: the original
art resampled for the untouched car, and a redrawn plate for the showroom car,
both through the planar mapping remap_highwayman_plate.py gives the plate faces.
The side pipes and the blower, rust on the source, become chrome on copies of
atlases 2 and 3."""

import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageOps
from scipy import ndimage

import make_highwayman_body as body_sheet
from highwayman_data import ATLAS_LAYOUTS, atlas_box
from make_highwayman_textures import chrome, padded_tile
from make_highwayman_body import ATLAS, DDS, SIZE, SOURCE_SIZE, WORK, chrome_cell, coverage, edge_masks, fill_gutters, \
	load, pixel, quad, texconv, to_image
from make_highwayman_clean import BODY, TRIM, MASK_SIZE, clean_interior, clean_layers
from reduce_highwayman_normals import reduce_normals


SOURCE = body_sheet.SOURCE
PLATE, PLATE_CLEAN = "highwayman_plate", "highwayman_plate_clean"
PLATE_SIZE = (1024, 320)
PLATE_TEXTURE_SIZE = (1024, 512)
#plate face extents in the bumper frame, y across the car, z up
PLATE_Y, PLATE_Z = (-71.07, -28.32), (-11.16, 2.21)
#the plate island on the source Humber sheet, pixels, the plate's z runs along x
PLATE_SOURCE_X, PLATE_SOURCE_Y = (1841.4, 1874.3), (124.0, 228.9)
FONTS = Path("/mnt/c/Windows/Fonts")
#paint, srgb
TEAL = (0.08, 0.40, 0.37)
ROOF = (0.74, 0.74, 0.72)
#roof: every uv island holding an upward face this high, hull units, plus the sliver
#islands at the header corners and window surrounds that sit as high and do not face down
ROOF_Z, ROOF_UP = 108.0, 0.6
SLIVER_Z, SLIVER_UP, SLIVER_FACES = 98.0, -0.4, 30
#source materials that go chrome on the showroom car, with their atlas
CHROMED = (("Truba", 2), ("Material_007", 3))
OCCLUSION_DEPTH = 0.3
SEAM_DEPTH = 0.3
FLAKE = 0.025
#share of the baked surface relief kept on open paint, seams keep all of it
RELIEF = 0.6
#fine grain of the source paint carried into the colour
DETAIL = 0.3
DETAIL_RADIUS = 8
#one wear scalar from where the source paint darkens against its own panel drives colour, gloss and sheen together
WEAR_RADIUS = 64
WEAR_SPAN = 0.1
WEAR_DARKEN = 0.25
GLOSS_WEAR = 0.35
SHEEN_WEAR = 0.6
#texels around the embossed badge lettering that keep the full baked relief
BADGE_MARGIN = 12
SEED = 11
#normal alpha gloss and reflection mask for paint and roof
GLOSS = {"paint": 0.88, "roof": 0.86}
REFLECT = {"paint": 0.22, "roof": 0.18}
#the badge on the source Korpus sheet, pixels, reads upward along y
BADGE_TEXT = "HIGHWAYMAN"
BADGE_SOURCE_BOX = (1735, 450, 1755, 562)
BADGE_FONT = "georgiab.ttf"
PLATE_FONTS = ("ARIALNB.TTF", "FREESCPT.TTF")
PLATE_PAPER = (0.86, 0.86, 0.84)
PLATE_STATE = (0.72, 0.42, 0.14)
PLATE_INK = (0.08, 0.08, 0.09)


def srgb(colour):
	return np.array(colour, np.float32)


def uv_islands(new):
	#faces joined through shared sheet corners, label per face
	corners = np.round(new.reshape(-1, 2) * SIZE * 4).astype(np.int64)
	_, vertex = np.unique(corners, axis=0, return_inverse=True)
	vertex = vertex.reshape(-1, 3)
	parent = np.arange(vertex.max() + 1)

	def find(a):
		while parent[a] != a:
			parent[a] = parent[parent[a]]
			a = parent[a]
		return a

	for a, b, c in vertex:
		for x, y in ((a, b), (b, c)):
			ra, rb = find(x), find(y)
			if ra != rb:
				parent[rb] = ra
	return np.array([find(a) for a in vertex[:, 0]])


def roof_mask(layout):
	position, new = layout["position"], layout["new"]
	normal = np.cross(position[:, 1] - position[:, 0], position[:, 2] - position[:, 0])
	normal /= np.linalg.norm(normal, axis=1)[:, None] + 1e-9
	height = position[:, :, 2].mean(1)
	#the headliner is the same roof seen from below, so downward faces up there join it
	seeds = (height > ROOF_Z) & (np.abs(normal[:, 2]) > ROOF_UP)
	islands = uv_islands(new)
	_, index, counts = np.unique(islands, return_inverse=True, return_counts=True)
	chosen = np.isin(islands, np.unique(islands[seeds]))
	chosen |= (height > SLIVER_Z) & (normal[:, 2] > SLIVER_UP) & (counts[index] < SLIVER_FACES)
	image = Image.new("L", (SIZE, SIZE), 0)
	draw = ImageDraw.Draw(image)
	for corners in new[chosen]:
		px, py = pixel(corners)
		draw.polygon(list(zip(px, py)), fill=255)
	return ndimage.binary_dilation(np.asarray(image) > 0, iterations=2)


def badge_affine(layout):
	#source uv to new uv for the faces under the badge, a similarity the bake guarantees
	source, new = layout["source"], layout["new"]
	centroid = source.mean(1)
	x, y = centroid[:, 0] * SOURCE_SIZE, (1 - centroid[:, 1]) * SOURCE_SIZE
	x0, y0, x1, y1 = BADGE_SOURCE_BOX
	chosen = (x > x0 - 12) & (x < x1 + 12) & (y > y0 - 12) & (y < y1 + 12)
	a = source[chosen].reshape(-1, 2)
	b = new[chosen].reshape(-1, 2)
	matrix = np.linalg.lstsq(np.c_[a, np.ones(len(a))], b, rcond=None)[0]
	residual = float(np.abs(np.c_[a, np.ones(len(a))] @ matrix - b).max() * SIZE)
	assert residual < 0.5, residual
	return matrix


def badge_layer(layout):
	#the text drawn upright on a source scale canvas, then carried onto the sheet
	matrix = badge_affine(layout)
	x0, y0, x1, y1 = BADGE_SOURCE_BOX
	scale = 16
	height, width = (y1 - y0) * scale, (x1 - x0) * scale
	canvas = Image.new("L", (height, width), 0)
	draw = ImageDraw.Draw(canvas)
	font = ImageFont.truetype(str(FONTS / BADGE_FONT), int(width * 0.7))
	box = draw.textbbox((0, 0), BADGE_TEXT, font=font)
	text_width = box[2] - box[0]
	if text_width > height * 0.92:
		font = ImageFont.truetype(str(FONTS / BADGE_FONT), int(font.size * height * 0.92 / text_width))
		box = draw.textbbox((0, 0), BADGE_TEXT, font=font)
	draw.text(((height - (box[2] - box[0])) / 2 - box[0], (width - (box[3] - box[1])) / 2 - box[1]), BADGE_TEXT,
		font=font, fill=255)
	#the island is mirrored on the car, so the sheet holds the text backwards, reading up source y
	canvas = ImageOps.mirror(canvas).rotate(-90, expand=True)
	#canvas pixel (cx, cy) sits at source pixel (x0 + cx / scale, y0 + cy / scale)
	sheet = Image.new("L", (SIZE, SIZE), 0)
	#PIL affine takes output pixel to input pixel: new px -> source uv -> canvas px
	a = np.array([[matrix[0, 0], matrix[1, 0], matrix[2, 0]], [matrix[0, 1], matrix[1, 1], matrix[2, 1]], [0, 0, 1]])
	source_to_new_px = np.array([[SIZE, 0, 0], [0, -SIZE, SIZE], [0, 0, 1]]) @ a \
		@ np.array([[1 / SOURCE_SIZE, 0, 0], [0, -1 / SOURCE_SIZE, 1], [0, 0, 1]])
	canvas_to_source_px = np.array([[1 / scale, 0, x0], [0, 1 / scale, y0], [0, 0, 1]])
	forward = source_to_new_px @ canvas_to_source_px
	inverse = np.linalg.inv(forward)
	sheet = canvas.transform((SIZE, SIZE), Image.Transform.AFFINE, tuple(inverse[:2].ravel()),
		resample=Image.Resampling.BICUBIC)
	return np.asarray(sheet, np.float32) / 255


def plate_mapping(size):
	#plate sheet pixel to source Humber pixel, the plate's y runs along the source rows
	width, height = size
	u = (np.arange(width) + 0.5) / width
	v = (np.arange(height) + 0.5) / height
	sx = PLATE_SOURCE_X[0] + v[:, None] * (PLATE_SOURCE_X[1] - PLATE_SOURCE_X[0])
	sy = PLATE_SOURCE_Y[0] + (1 - u[None, :]) * (PLATE_SOURCE_Y[1] - PLATE_SOURCE_Y[0])
	return np.broadcast_to(sx, (height, width)), np.broadcast_to(sy, (height, width))


def plate_original():
	albedo = np.asarray(Image.open(SOURCE / "Humber_albedo.jpeg").convert("RGB"), np.float32) / 255
	sx, sy = plate_mapping(PLATE_SIZE)
	out = np.stack([ndimage.map_coordinates(albedo[..., c], [sy - 0.5, sx - 0.5], order=1, mode="nearest")
		for c in range(3)], -1)
	return out


def plate_clean():
	width, height = PLATE_SIZE
	image = Image.new("RGB", PLATE_SIZE, tuple(int(c * 255) for c in PLATE_PAPER))
	draw = ImageDraw.Draw(image)
	border = int(height * 0.045)
	draw.rounded_rectangle((border, border, width - border, height - border), radius=int(height * 0.08),
		outline=tuple(int(c * 255) for c in PLATE_INK), width=int(height * 0.03))
	state = ImageFont.truetype(str(FONTS / PLATE_FONTS[0]), int(height * 0.22))
	town = ImageFont.truetype(str(FONTS / PLATE_FONTS[1]), int(height * 0.7))
	for text, font, y, colour in (("CALIFORNIA", state, height * 0.08, PLATE_STATE), ("ARROYO", town, height * 0.26, PLATE_INK)):
		box = draw.textbbox((0, 0), text, font=font)
		draw.text(((width - (box[2] - box[0])) / 2 - box[0], y - box[1]), text, font=font,
			fill=tuple(int(c * 255) for c in colour))
	#brushed paper grain and a soft shadow under the ink
	rgb = np.asarray(image, np.float32) / 255
	rng = np.random.default_rng(SEED)
	grain = ndimage.gaussian_filter(rng.standard_normal((height, width)).astype(np.float32), 0.8)
	rgb = np.clip(rgb * (1 + 0.025 * grain)[..., None], 0, 1)
	return rgb


def plate_sheets():
	width, height = PLATE_SIZE
	normal = np.zeros((height, width, 4), np.float32)
	normal[..., :3] = (0.5, 0.5, 1.0)
	normal[..., 3] = 0.55
	mask = np.full((height, width), 0.25, np.float32)
	sheets = {
		f"{PLATE}_d": to_image(plate_original(), "RGB"),
		f"{PLATE_CLEAN}_d": to_image(plate_clean(), "RGB"),
		f"{PLATE}_n": to_image(normal, "RGBA"),
		f"{PLATE}_m": to_image(mask, "L"),
	}
	return {name: image.resize(PLATE_TEXTURE_SIZE, Image.Resampling.BILINEAR) for name, image in sheets.items()}


GLASS = "highwayman_glass"
GLASS_CLEAN = "highwayman_glass_clean"
GLASS_SIZE = 256


def glass_sheets():
	#the shipped glass is one tint under crack stars, so the clean glass is that tint alone at the uncracked opacity
	shipped = np.asarray(Image.open(DDS / f"{GLASS}_d.dds").convert("RGBA"), np.float32) / 255
	island = shipped[..., :3].max(2) > 0.05
	tint = np.percentile(shipped[island, :3], 70, axis=0)
	opacity = float(np.percentile(shipped[island, 3], 30))
	diffuse = np.empty((GLASS_SIZE, GLASS_SIZE, 4), np.float32)
	diffuse[..., :3], diffuse[..., 3] = tint, opacity
	normal = np.empty((GLASS_SIZE, GLASS_SIZE, 4), np.float32)
	normal[..., :3], normal[..., 3] = (0.5, 0.5, 1.0), 1.0
	mask = np.full((GLASS_SIZE, GLASS_SIZE), float(np.asarray(Image.open(DDS / f"{GLASS}_m.dds").convert("L")).max()) / 255, np.float32)
	return {f"{GLASS_CLEAN}_d": to_image(diffuse, "RGBA"), f"{GLASS_CLEAN}_n": to_image(normal, "RGBA"), f"{GLASS_CLEAN}_m": to_image(mask, "L")}


def chromed_atlases():
	#atlases 2 and 3 as built, with the rusty cells replaced by the chrome finish
	sheets = {}
	for material, atlas in CHROMED:
		stems = sheets.setdefault(atlas, {kind: Image.open(ATLAS / f"highwayman_{atlas}_{kind}.png").convert(mode)
			for kind, mode in (("d", "RGBA"), ("n", "RGBA"), ("m", "L"))})
		albedo = Image.open(SOURCE / f"{material}_albedo.jpeg").convert("RGB")
		roughness = Image.open(SOURCE / f"{material}_roughness.jpeg").convert("L").resize(albedo.size)
		metallic_path = SOURCE / f"{material}_metallic.jpeg"
		metallic = (Image.open(metallic_path).convert("L").resize(albedo.size) if metallic_path.is_file()
			else Image.new("L", albedo.size, 255))
		diffuse, gloss, mask = chrome(*(np.asarray(sheet).astype(np.float32) / 255.0 for sheet in (albedo, roughness, metallic)))
		diffuse.putalpha(Image.new("L", albedo.size, 255))
		normal = Image.open(SOURCE / f"{material}_normal.jpeg").convert("RGB").resize(albedo.size)
		r, g, b = normal.split()
		normal = Image.merge("RGB", (r, ImageOps.invert(g), b))
		normal.putalpha(gloss)
		_, left, top, width, height = atlas_box(material)
		for kind, image in (("d", diffuse), ("n", normal), ("m", mask)):
			stems[kind].paste(padded_tile(image, (width, height)), (left, top))
	return {f"highwayman_clean_{atlas}_{kind}": image for atlas, stems in sheets.items() for kind, image in stems.items()}


def compose(layers, preview=None):
	report = json.loads((WORK / "layout.json").read_text(encoding="utf-8"))
	layout = np.load(WORK / "layout.npz")
	cells = report["cells"]
	body = coverage(layout["new"])
	reserved = {name: quad(corners) for name, corners in cells.items()}
	for cell in reserved.values():
		body &= ~cell
	normal = layers["normal"].copy()
	body &= normal.max(2) > 0
	occlusion = load("occlusion", "L")
	roof = roof_mask(layout) & body
	badge = ndimage.binary_dilation(badge_layer(layout) > 0.1, iterations=BADGE_MARGIN) & body
	convex, concave = edge_masks()
	relief = np.where(badge, 1, np.clip(RELIEF + convex + concave, 0, 1))[..., None]
	vector = (normal * 2 - 1) * relief + np.array((0, 0, 1), np.float32) * (1 - relief)
	vector /= np.maximum(np.linalg.norm(vector, axis=-1, keepdims=True), 1e-6)
	normal = np.where(body[..., None], vector * 0.5 + 0.5, normal)
	rng = np.random.default_rng(SEED)
	flake = ndimage.gaussian_filter(rng.standard_normal((SIZE, SIZE)).astype(np.float32), 0.7)
	shade = (1 - OCCLUSION_DEPTH * (1 - occlusion)) * (1 - SEAM_DEPTH * np.clip(concave, 0, 1)) * (1 + FLAKE * flake)
	value = layers["albedo"].mean(2)
	grain = value / np.maximum(ndimage.gaussian_filter(value, DETAIL_RADIUS), 1e-3)
	wear = np.clip((ndimage.gaussian_filter(value, WEAR_RADIUS) - ndimage.gaussian_filter(value, 2)) / WEAR_SPAN, 0, 1) * body
	shade = shade * np.where(body, 1 + DETAIL * (np.clip(grain, 0.7, 1.3) - 1), 1) * (1 - WEAR_DARKEN * wear)
	colour = np.where(roof[..., None], srgb(ROOF), srgb(TEAL))
	paint = colour * shade[..., None]
	diffuse = np.where(body[..., None], paint, 0)
	diffuse = np.where(reserved["patch"][..., None], srgb(TEAL) * 0.9, diffuse)
	gloss = np.where(roof, GLOSS["roof"], GLOSS["paint"]) * (1 - GLOSS_WEAR * wear)
	normal[..., 1] = 1 - normal[..., 1]
	normal = np.concatenate([normal, gloss[..., None]], -1)
	mask = np.where(roof, REFLECT["roof"], REFLECT["paint"]) * (0.85 + 0.15 * occlusion) * (1 - SHEEN_WEAR * wear)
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
	if preview:
		to_image(roof.astype(np.float32), "L").resize((1024, 1024)).save(preview / "roof.png")
		to_image(badge.astype(np.float32), "L").crop((1400, 1750, 2000, 2050)).save(preview / "badge.png")
	return diffuse, normal, mask, int(roof.sum())


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--preview", type=Path)
	parser.add_argument("--no-dds", action="store_true")
	parser.add_argument("--glass-only", action="store_true")
	args = parser.parse_args()
	if args.glass_only:
		for name, image in glass_sheets().items():
			image.save(ATLAS / f"{name}.png", optimize=True)
			if not args.no_dds:
				texconv(ATLAS / f"{name}.png", "BC1_UNORM" if name.endswith("_m") else "BC3_UNORM", not name.endswith("_m"))
		print("clean glass sheets written")
		return
	if args.preview:
		args.preview.mkdir(parents=True, exist_ok=True)
	layers, counts = clean_layers()
	diffuse, normal, mask, roof = compose(layers, args.preview)
	opaque = np.concatenate([diffuse, np.ones(diffuse.shape[:2] + (1,), np.float32)], -1)
	sheets = {
		f"{BODY}_d": to_image(opaque, "RGBA"),
		f"{BODY}_n": to_image(normal, "RGBA"),
		f"{BODY}_m": to_image(mask, "L").resize((MASK_SIZE, MASK_SIZE), Image.Resampling.BOX),
		f"{TRIM}_d": clean_interior(),
	}
	sheets.update(plate_sheets())
	sheets.update(chromed_atlases())
	sheets.update(glass_sheets())
	for name, image in sheets.items():
		image.save(ATLAS / f"{name}.png", optimize=True)
	print(f"showroom sheet: {counts}, roof texels {roof}")
	if args.no_dds:
		return
	for name, (format, alpha) in {f"{BODY}_d": ("BC1_UNORM", True), f"{BODY}_n": ("BC3_UNORM", True),
			f"{BODY}_m": ("BC1_UNORM", False), f"{TRIM}_d": ("BC1_UNORM", True), f"{PLATE}_d": ("BC1_UNORM", False),
			f"{PLATE_CLEAN}_d": ("BC1_UNORM", False), f"{PLATE}_n": ("BC3_UNORM", True),
			f"{PLATE}_m": ("BC1_UNORM", False), "highwayman_clean_2_d": ("BC3_UNORM", True),
			"highwayman_clean_2_n": ("BC3_UNORM", True), "highwayman_clean_2_m": ("BC1_UNORM", False),
			"highwayman_clean_3_d": ("BC1_UNORM", True), "highwayman_clean_3_n": ("BC3_UNORM", True),
			"highwayman_clean_3_m": ("BC1_UNORM", False), f"{GLASS_CLEAN}_d": ("BC3_UNORM", True),
			f"{GLASS_CLEAN}_n": ("BC3_UNORM", True), f"{GLASS_CLEAN}_m": ("BC1_UNORM", False)}.items():
		texconv(ATLAS / f"{name}.png", format, alpha)
	reduce_normals(DDS, DDS, (f"{BODY}_n.dds", 'highwayman_clean_2_n.dds', 'highwayman_clean_3_n.dds'))


if __name__ == "__main__":
	main()
