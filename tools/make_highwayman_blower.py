#!/usr/bin/env python3
"""Compose the Highwayman blower's sheet and fit the blower to the car and its wreck.

build_highwayman_blower.py leaves the blower's geometry and bake layers in
assets/work/highwayman-blower. Each part's finish gives its colour, gloss and
reflection. Occlusion darkens the colour and gathers grime, rust grows from a
noise field through the part's own position, so it runs unbroken across uv
islands, and takes its grain from Poly Haven's Rusty Metal 02 (CC0). Exposed
edges wear to bare metal. The clean sheet is the same parts polished, for the
showroom car.

The sheet takes the Material_007 and Material_008 cells of atlas 3, which the
source blower painted from a few dozen texels. In each model the triangles of
the three source blower cells leave HighwaymanBody3 and the new blower joins
it, so the shape list, the texture sets and the livery's swaps stay as they are."""

import json
import os
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED="0"))

import numpy as np
from PIL import Image
from pyffi.formats.nif import NifFormat as N
from scipy import ndimage

from build_dynamic_wrecks import rebuild
from build_highwayman_lamps import fill, load, root_matrix, texconv
from highwayman_data import ATLAS_LAYOUTS, ATLAS_PADDING, ATLAS_SIZE, atlas_box
from make_highwayman_textures import CHROME_BASE, hulk_image, padded_tile
from reduce_environment_masks import reduce_masks
from reduce_highwayman_normals import reduce_normals


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "assets/work/highwayman-blower"
ATLAS = ROOT / "assets/work/highwayman/textures_png"
DDS = ROOT / "mod/textures/drivables"
MESHES = ROOT / "mod/meshes/drivables/highwayman"
PHOTO = ROOT / "assets/source/polyhaven-rusty-metal-02/rusty_metal_02_diff_2k.jpg"
MODELS = ("highwayman_onebody.nif", "highwayman_hulk.nif")
SHAPE = b"HighwaymanBody3"
ATLAS_INDEX = 3
SOURCE_CELLS = ("Material_006", "Material_007", "Material_008")
SHEET_CELLS = ("Material_007", "Material_008")
SEED = 11
#colour, rust, gloss, reflection, edge wear, grime
RUSTY = {
	"case": ((0.43, 0.43, 0.41), 0.42, 0.5, 0.1, 0.8, 0.6),
	"hat": ((0.31, 0.13, 0.08), 0.85, 0.4, 0.03, 0.9, 0.45),
	"steel": ((0.16, 0.16, 0.17), 0.6, 0.4, 0.05, 0.6, 0.35),
	"brass": ((0.58, 0.42, 0.18), 0.15, 0.55, 0.12, 0.3, 0.6),
	"rubber": ((0.06, 0.06, 0.06), 0.0, 0.15, 0.0, 0.0, 0.3),
	"soot": ((0.05, 0.045, 0.04), 0.0, 0.05, 0.0, 0.0, 0.0),
}
CLEAN = {
	"case": ((0.62, 0.63, 0.64), 0.0, 0.85, 0.45, 0.0, 0.2),
	"hat": ((CHROME_BASE * 3,) * 3, 0.0, 0.95, 0.85, 0.0, 0.15),
	"steel": ((0.3, 0.3, 0.32), 0.0, 0.7, 0.3, 0.0, 0.15),
	"brass": ((0.78, 0.58, 0.24), 0.0, 0.8, 0.35, 0.0, 0.2),
	"rubber": ((0.06, 0.06, 0.06), 0.0, 0.2, 0.0, 0.0, 0.1),
	"soot": ((0.05, 0.045, 0.04), 0.0, 0.05, 0.0, 0.0, 0.0),
}
RUST = np.array((0.36, 0.17, 0.08), np.float32)
PHOTO_TINT = np.array((0.78, 0.42, 0.24), np.float32)
BARE_METAL = np.array((0.62, 0.61, 0.6), np.float32)
METAL_GLOSS = 0.45
#photo tiles per game unit
PHOTO_SCALE = 1 / 34
OCCLUSION_FLOOR = 0.42
EDGE_GAIN = 5.0
GLOSS_RUST, GLOSS_GRIME = 0.8, 0.4


def noise(points, scale, rng, octaves=4):
	#value noise through a wrapped random volume, so it follows the part and not its uv
	total = np.zeros(points.shape[:-1], np.float32)
	weight = 0.0
	for octave in range(octaves):
		volume = rng.random((32, 32, 32), dtype=np.float32)
		coords = (points * (scale * 2 ** octave)).reshape(-1, 3).T % 32
		total += ndimage.map_coordinates(volume, coords, order=1, mode="grid-wrap").reshape(total.shape) * 0.5 ** octave
		weight += 0.5 ** octave
	return total / weight


def photo_layer(points, normals):
	photo = np.asarray(Image.open(PHOTO).convert("RGB").resize((1024, 1024), Image.Resampling.LANCZOS), np.float32) / 255
	facing = np.abs(normals).argmax(-1)
	layer = np.zeros(points.shape, np.float32)
	for axis, (a, b) in enumerate(((1, 2), (0, 2), (0, 1))):
		chosen = facing == axis
		u = (points[..., a][chosen] * PHOTO_SCALE % 1 * 1024).astype(int) % 1024
		v = (points[..., b][chosen] * PHOTO_SCALE % 1 * 1024).astype(int) % 1024
		layer[chosen] = photo[v, u]
	return layer


def fill_gutters(image, filled):
	_, (iy, ix) = ndimage.distance_transform_edt(~filled, return_indices=True)
	return image[iy, ix]


def compose(layers, finishes):
	names = [str(name) for name in layers["finishes"]]
	kind = np.round(layers["finish"][..., 0] * 8).astype(int)
	filled = (kind > 0) & (np.abs(layers["finish"][..., 0] * 8 - kind) < 0.05)
	table = np.array([(0,) * 8] + [(*finishes[name][0], *finishes[name][1:]) for name in names], np.float32)[kind * filled]
	colour, rust, gloss, mirror, wear, grime = table[..., :3], table[..., 3], table[..., 4], table[..., 5], table[..., 6], table[..., 7]
	low, high = np.asarray(layers["low"], np.float32), np.asarray(layers["high"], np.float32)
	points = low + layers["position"] * (high - low)
	shading, rounded = layers["shading"] * 2 - 1, layers["rounded"] * 2 - 1
	occlusion = layers["occlusion"][..., 0]
	rng = np.random.default_rng(SEED)
	broad, fine, speck = noise(points, 0.09, rng), noise(points, 0.5, rng, 3), noise(points, 2.2, rng, 2)
	photo = photo_layer(points, shading)
	value = photo @ np.array((0.299, 0.587, 0.114), np.float32)
	edge = np.clip((1 - (shading * rounded).sum(-1)) * EDGE_GAIN, 0, 1)
	exposed = np.clip((occlusion - 0.55) / 0.3, 0, 1)
	hidden = np.clip((0.8 - occlusion) / 0.6, 0, 1)
	dirt = hidden * grime
	paint = colour * (1 + 0.16 * (broad - 0.5))[..., None] * (1 - 0.7 * dirt)[..., None]
	rusted = np.clip((broad * 0.55 + fine * 0.3 + speck * 0.15 + hidden * 0.3 + edge * 0.12 - (1.02 - 0.5 * rust)) * 7, 0, 1) * (rust > 0)
	paint = paint * (1 - rusted[..., None]) + (value[..., None] * PHOTO_TINT * 0.75 + RUST * 0.25) * rusted[..., None]
	worn = np.clip(edge * exposed * (0.35 + speck) * 1.3, 0, 1) * wear * (1 - 0.6 * rusted)
	paint = paint * (1 - worn[..., None]) + BARE_METAL * (0.85 + 0.3 * (fine - 0.5))[..., None] * worn[..., None]
	paint *= (1 + np.clip((value - ndimage.gaussian_filter(value, 3)) * 1.6, -0.2, 0.2) * (rust > 0))[..., None]
	paint *= (OCCLUSION_FLOOR + (1 - OCCLUSION_FLOOR) * occlusion)[..., None]
	dull = (1 - GLOSS_RUST * rusted) * (1 - GLOSS_GRIME * dirt)
	shine = gloss * dull * (1 - worn) + METAL_GLOSS * worn
	reflect = mirror * dull
	normal = layers["tangent"].copy()
	normal[..., 1] = 1 - normal[..., 1]
	normal = np.where(filled[..., None], normal, np.array((0.5, 0.5, 1), np.float32))
	paint, normal, shine, reflect = (fill_gutters(sheet, filled) for sheet in (paint, normal, shine, reflect))
	return paint, np.concatenate([normal, shine[..., None]], -1), reflect


def to_image(array, mode):
	return Image.fromarray((np.clip(array, 0, 1) * 255 + 0.5).astype(np.uint8), mode)


def sheet_box():
	boxes = [atlas_box(cell) for cell in SHEET_CELLS]
	assert all(box[0] == ATLAS_INDEX for box in boxes) and boxes[1][1] == boxes[0][1] + boxes[0][3] and boxes[1][2] == boxes[0][2]
	return boxes[0][1], boxes[0][2], boxes[0][3] + boxes[1][3], boxes[0][4]


def paint_cells(stem, diffuse, normal, mask):
	left, top, width, height = sheet_box()
	sheets = {"d": to_image(np.concatenate([diffuse, np.ones(diffuse.shape[:2] + (1,), np.float32)], -1), "RGBA"),
		"n": to_image(normal, "RGBA"), "m": to_image(mask, "L")}
	for kind, tile in sheets.items():
		path = ATLAS / f"{stem}_{kind}.png"
		sheet = Image.open(path).convert(tile.mode)
		sheet.paste(padded_tile(tile, (width, height)), (left, top))
		sheet.save(path, optimize=True)
	return sheets


def sheet_uv(uv):
	#blender uv on the blower's own sheet to nif uv in the atlas, v down
	left, top, width, height = sheet_box()
	return np.stack([(left + ATLAS_PADDING + uv[:, 0] * (width - ATLAS_PADDING * 2)) / ATLAS_SIZE,
		(top + ATLAS_PADDING + (1 - uv[:, 1]) * (height - ATLAS_PADDING * 2)) / ATLAS_SIZE], 1)


def source_blower(uv, triangles):
	centre = uv[triangles].mean(1)
	chosen = np.zeros(len(triangles), bool)
	for cell in SOURCE_CELLS:
		_, left, top, width, height = atlas_box(cell)
		chosen |= ((centre[:, 0] >= left / ATLAS_SIZE) & (centre[:, 0] < (left + width) / ATLAS_SIZE)
			& (centre[:, 1] >= top / ATLAS_SIZE) & (centre[:, 1] < (top + height) / ATLAS_SIZE))
	return chosen


def fit(path, record):
	model = load(path)
	shape = next(b for b in model.blocks if isinstance(b, N.NiTriShape) and b.name == SHAPE)
	data = shape.data
	matrix = root_matrix(shape, model.roots[0])
	inverse = np.linalg.inv(matrix[:3, :3])
	points = np.array([v.as_list() for v in data.vertices])
	uv = np.array([[t.u, t.v] for t in data.uv_sets[0]])
	kept = {name: np.array([t.as_list() for t in getattr(data, name)]) for name in ("normals", "tangents", "bitangents")}
	triangles = np.array(list(data.get_triangles()))
	old = source_blower(uv, triangles)
	used = np.unique(triangles[~old])
	remap = np.full(len(points), -1)
	remap[used] = np.arange(len(used))
	blower = np.array(record["triangles"]) + len(used)
	fill(shape, np.concatenate([points[used], (np.array(record["vertices"]) - matrix[3, :3]) @ inverse]),
		np.concatenate([kept["normals"][used], np.array(record["normals"]) @ inverse]),
		[tuple(t) for t in np.concatenate([remap[triangles[~old]], blower]).tolist()],
		np.concatenate([uv[used], sheet_uv(np.array(record["uv"]))]), tangents=True)
	#the rest of the body keeps its exported normals and frames to the bit
	for name, values in kept.items():
		array = getattr(shape.data, name)
		for i, old_index in enumerate(used):
			array[i].x, array[i].y, array[i].z = values[old_index]
	with path.open("wb") as stream:
		model.write(stream)
	return int(old.sum()), len(blower)


def main():
	layers = np.load(WORK / "layers.npz")
	record = json.loads((WORK / "geometry.json").read_text())
	for stem, finishes in (("highwayman_3", RUSTY), ("highwayman_clean_3", CLEAN)):
		sheets = paint_cells(stem, *compose(layers, finishes))
		for kind, tile in sheets.items():
			tile.save(WORK / f"{stem}_blower_{kind}.png")
	hulk_image(Image.open(ATLAS / "highwayman_3_d.png").convert("RGBA")).save(ATLAS / "highwayman_3_hulk_d.png", optimize=True)
	for name, format, alpha in (("highwayman_3_d", "BC1_UNORM", True), ("highwayman_3_hulk_d", "BC1_UNORM", True),
			("highwayman_3_n", "BC3_UNORM", True), ("highwayman_3_m", "BC1_UNORM", False),
			("highwayman_clean_3_d", "BC1_UNORM", True), ("highwayman_clean_3_n", "BC3_UNORM", True),
			("highwayman_clean_3_m", "BC1_UNORM", False)):
		texconv(name, format, alpha)
	reduce_masks(DDS, DDS, ("highwayman_3_m.dds",))
	reduce_normals(DDS, DDS, ("highwayman_3_n.dds", "highwayman_clean_3_n.dds"))
	for name in MODELS:
		removed, added = fit(MESHES / name, record)
		print(f"{name}: {removed} source blower triangles out, {added} in")
	rebuild("highwayman", False, folder=MESHES)


if __name__ == "__main__":
	main()
