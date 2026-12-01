#!/usr/bin/env python3
"""Paint the weathered red and cream stripe texture the Thunderdome hoops and rings wear, and its lettered boards.

usage: python3 tools/build_stunt_set_piece_textures.py
one stripe pair per texture width, the height wraps round the tube. chipped paint shows rust, rust runs
streak down the bands, the normal map carries the chips and the alpha keeps the paint matt.
"""
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "mod/textures/drivables/stunts"
TEXCONV = Path("/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe")
WIDTH, HEIGHT = 1024, 256
SEED = 10112026
RED = np.array([0.50, 0.12, 0.09])
CREAM = np.array([0.78, 0.72, 0.58])
RUST = np.array([0.36, 0.19, 0.09])
DARK_RUST = np.array([0.18, 0.10, 0.06])


def noise(rng, shape, cells):
	"""tileable value noise, cells per axis"""
	grid = rng.random((cells[0], cells[1]))
	y = np.linspace(0, cells[0], shape[0], endpoint=False)
	x = np.linspace(0, cells[1], shape[1], endpoint=False)
	y0, x0 = np.floor(y).astype(int), np.floor(x).astype(int)
	fy, fx = y - y0, x - x0
	fy, fx = fy * fy * (3 - 2 * fy), fx * fx * (3 - 2 * fx)
	y1, x1 = (y0 + 1) % cells[0], (x0 + 1) % cells[1]
	a = grid[np.ix_(y0, x0)]
	b = grid[np.ix_(y0, x1)]
	c = grid[np.ix_(y1, x0)]
	d = grid[np.ix_(y1, x1)]
	fx, fy = fx[None, :], fy[:, None]
	return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy


def fbm(rng, shape, base, octaves=5):
	total, weight, amplitude = np.zeros(shape), 0.0, 1.0
	for octave in range(octaves):
		cells = (base[0] * 2 ** octave, base[1] * 2 ** octave)
		total += noise(rng, shape, cells) * amplitude
		weight += amplitude
		amplitude *= 0.5
	return total / weight


def smooth(edge0, edge1, x):
	t = np.clip((x - edge0) / (edge1 - edge0), 0, 1)
	return t * t * (3 - 2 * t)


def paint():
	rng = np.random.default_rng(SEED)
	shape = (HEIGHT, WIDTH)
	u = np.arange(WIDTH)[None, :] / WIDTH
	#two bands with a soft painted edge, the boundary wanders a little like hand masking
	wobble = (fbm(rng, shape, (2, 8), 3) - 0.5) * 0.02
	band = smooth(0.49, 0.51, (u + wobble) % 1.0) * (1 - smooth(0.99, 1.0, (u + wobble) % 1.0))
	paint_colour = RED[None, None, :] * (1 - band[..., None]) + CREAM[None, None, :] * band[..., None]
	#paint wear: chips where a broad mask and fine noise agree, rust under them
	wear = fbm(rng, shape, (4, 16)) * 0.45 + fbm(rng, shape, (16, 64), 4) * 0.55
	#paint wears first along the masked edges between the bands
	edge = np.exp(-(((u + wobble) % 0.5) - 0.0) ** 2 / 0.0004) + np.exp(-(((u + wobble) % 0.5) - 0.5) ** 2 / 0.0004)
	chips = smooth(0.58, 0.64, wear + edge * 0.12)
	pits = fbm(rng, shape, (16, 64), 3)
	rust = RUST[None, None, :] * (1 - pits[..., None]) + DARK_RUST[None, None, :] * pits[..., None]
	#rust runs streak along the tube's length below the chips
	streak = np.zeros(shape)
	column = fbm(rng, (1, WIDTH), (1, 96), 3)[0]
	for shift in range(1, 40):
		streak = np.maximum(streak, np.roll(chips, shift, axis=0) * (1 - shift / 40) * column[None, :])
	stain = np.clip(streak * 0.7, 0, 1)
	grime = fbm(rng, shape, (4, 16)) * 0.5 + fbm(rng, shape, (32, 128), 3) * 0.5
	paint_colour = paint_colour * (0.86 + 0.14 * fbm(rng, shape, (24, 96), 3))[..., None]
	colour = paint_colour * (1 - stain[..., None] * 0.55) + rust * (stain[..., None] * 0.55)
	colour = colour * (1 - chips[..., None]) + rust * chips[..., None]
	colour *= (0.70 + 0.30 * (1 - grime))[..., None]
	#the tube's underside sits in shadow and gathers dirt
	v = np.arange(HEIGHT)[:, None] / HEIGHT
	colour *= (0.88 + 0.12 * np.cos((v - 0.25) * 2 * np.pi) * 0.5 + 0.06)[..., None]
	diffuse = np.clip(colour, 0, 1)
	#height: paint stands proud of rust, pits dent the rust
	height = (1 - chips) * 0.6 + pits * chips * 0.25 + fbm(rng, shape, (32, 128), 2) * 0.08
	gy, gx = np.gradient(np.pad(height, 1, mode="wrap"))
	gx, gy = gx[1:-1, 1:-1] * 6, gy[1:-1, 1:-1] * 6
	normal = np.dstack((-gx, gy, np.ones(shape)))
	normal /= np.linalg.norm(normal, axis=2, keepdims=True)
	#matt chipped enamel, bare rust duller still
	gloss = 0.22 * (1 - chips) + 0.05 * chips
	return diffuse, normal, gloss


#the boards are a speedway hoarding: fat red lettering outlined in navy on cream, chequered flags at the ends. the
#faces are Cooper Black and Britannic Bold as installed with Windows and Office, only the painted picture ships
FONTS = Path("/mnt/c/Windows/Fonts")
DISPLAY, PLAIN = FONTS / "COOPBL.TTF", FONTS / "BRITANIC.TTF"
BOARD_CREAM, BOARD_RED, BOARD_NAVY = (224, 209, 168), (158, 31, 23), (26, 41, 77)
#the name boards: two columns of eight cells, the last left bare. the same names in the same order as build_stunt_set_pieces
SIGNS = ("TABLETOP", "GAP JUMP", "RING OF FIRE", "TWIST", "BARREL ROLL", "BIG LOOP", "LOOP", "QUARTER PIPES", "TRUCK JUMP",
	"FIRE GATES", "HANGAR", "KNIFE EDGE", "CRUSH YARD", "SKATEPARK", "AIRSTRIP")
SIGN_COLUMNS, SIGN_ROWS = 2, 8
#the arrival board: its title, then what lies each way from the arrival
BOARD_TITLE = "THE THUNDERDOME"
BOARD_LINES = (("NORTH", "TABLETOP   GAP JUMP   RING OF FIRE   FIRE GATES"),
	("NORTH EAST", "TWIST   BARREL ROLL   LOOPS   CRUSH YARD"),
	("EAST", "AIRSTRIP"),
	("WEST", "TRUCK JUMP   SKATEPARK   QUARTER PIPES"),
	("NORTH WEST", "KNIFE EDGE   HANGAR"))


def fitted(face, text, width, height):
	size = int(height)
	while size > 8:
		font = ImageFont.truetype(str(face), size)
		box = font.getbbox(text)
		if box[2] - box[0] <= width and box[3] - box[1] <= height:
			return font
		size -= 2
	return ImageFont.truetype(str(face), 8)


def chequers(pen, x, y, square, count):
	for i in range(count):
		for j in range(count):
			if (i + j) % 2 == 0:
				pen.rectangle((x + i * square, y + j * square, x + (i + 1) * square - 1, y + (j + 1) * square - 1), fill=BOARD_NAVY)


def lettered(size, draw, seed):
	"""a painted board laid by draw, worn like the stripes: chips to rust, grime, a matt gloss"""
	rng = np.random.default_rng(seed)
	image = Image.new("RGB", size, BOARD_CREAM)
	draw(ImageDraw.Draw(image))
	colour = np.asarray(image, dtype=float) / 255.0
	shape = (size[1], size[0])
	cells = lambda n: (max(2, n * shape[0] // 256), max(2, n * shape[1] // 256))
	wear = fbm(rng, shape, cells(4)) * 0.45 + fbm(rng, shape, cells(16), 4) * 0.55
	chips = smooth(0.69, 0.74, wear)
	pits = fbm(rng, shape, cells(16), 3)
	rust = RUST[None, None, :] * (1 - pits[..., None]) + DARK_RUST[None, None, :] * pits[..., None]
	grime = fbm(rng, shape, cells(2)) * 0.5 + fbm(rng, shape, cells(16), 3) * 0.5
	colour = colour * (0.90 + 0.10 * fbm(rng, shape, cells(12), 3))[..., None]
	colour = colour * (1 - chips[..., None]) + rust * chips[..., None]
	colour *= (0.78 + 0.22 * (1 - grime))[..., None]
	height = (1 - chips) * 0.6 + pits * chips * 0.25
	gy, gx = np.gradient(np.pad(height, 1, mode="wrap"))
	normal = np.dstack((-gx[1:-1, 1:-1] * 5, gy[1:-1, 1:-1] * 5, np.ones(shape)))
	normal /= np.linalg.norm(normal, axis=2, keepdims=True)
	return np.clip(colour, 0, 1), normal, 0.20 * (1 - chips) + 0.05 * chips


def sign_sheet():
	size = 1024
	cell_w, cell_h = size // SIGN_COLUMNS, size // SIGN_ROWS
	bar, square = int(cell_h * 0.085), int(cell_h * 0.12)

	def draw(pen):
		for index, text in enumerate(SIGNS):
			x, y = (index // SIGN_ROWS) * cell_w, (index % SIGN_ROWS) * cell_h
			pen.rectangle((x, y, x + cell_w - 1, y + bar), fill=BOARD_NAVY)
			pen.rectangle((x, y + cell_h - bar - 1, x + cell_w - 1, y + cell_h - 1), fill=BOARD_NAVY)
			for left in (x + int(cell_w * 0.035), x + int(cell_w * 0.965) - square * 3):
				chequers(pen, left, y + cell_h // 2 - square * 3 // 2, square, 3)
			pen.text((x + cell_w / 2, y + cell_h / 2), text, font=fitted(DISPLAY, text, cell_w * 0.70, cell_h * 0.46), fill=BOARD_RED,
				anchor="mm", stroke_width=max(2, cell_h // 60), stroke_fill=BOARD_NAVY)
	return lettered((size, size), draw, SEED + 1)


def arrival_board():
	width, height = 1024, 512
	square = int(height * 0.035)

	def draw(pen):
		pen.rectangle((0, 0, width, int(height * 0.035)), fill=BOARD_NAVY)
		pen.rectangle((0, int(height * 0.965), width, height), fill=BOARD_NAVY)
		pen.text((width / 2, height * 0.15), BOARD_TITLE, font=fitted(DISPLAY, BOARD_TITLE, width * 0.74, height * 0.12), fill=BOARD_RED,
			anchor="mm", stroke_width=4, stroke_fill=BOARD_NAVY)
		for left in (int(width * 0.04), int(width * 0.96) - square * 3):
			chequers(pen, left, int(height * 0.10), square, 3)
		pen.line((width * 0.07, height * 0.26, width * 0.93, height * 0.26), fill=BOARD_NAVY, width=5)
		way = fitted(DISPLAY, "NORTH WEST", width * 0.25, height * 0.055)
		for index, (heading, text) in enumerate(BOARD_LINES):
			y = height * (0.36 + index * 0.118)
			pen.text((width * 0.07, y), heading, font=way, fill=BOARD_RED, anchor="lm")
			pen.text((width * 0.36, y), text, font=fitted(PLAIN, text, width * 0.57, height * 0.052), fill=BOARD_NAVY, anchor="lm")
	return lettered((width, height), draw, SEED + 2)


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
	diffuse, normal, gloss = paint()
	with tempfile.TemporaryDirectory() as folder:
		work = Path(folder)
		write(Image.fromarray(np.uint8(diffuse * 255 + 0.5)), "stunt_stripes", "BC1_UNORM", work)
		rgba = np.dstack((normal * 0.5 + 0.5, gloss))
		write(Image.fromarray(np.uint8(np.clip(rgba, 0, 1) * 255 + 0.5), "RGBA"), "stunt_stripes_n", "BC3_UNORM", work)
		for name, painter in (("stunt_signs", sign_sheet), ("stunt_board", arrival_board)):
			diffuse, normal, gloss = painter()
			write(Image.fromarray(np.uint8(diffuse * 255 + 0.5)), name, "BC1_UNORM", work)
			rgba = np.dstack((normal * 0.5 + 0.5, gloss))
			write(Image.fromarray(np.uint8(np.clip(rgba, 0, 1) * 255 + 0.5), "RGBA"), f"{name}_n", "BC3_UNORM", work)
	print(f"wrote {OUT / 'stunt_stripes.dds'}, stunt_signs.dds, stunt_board.dds and their normal maps")


if __name__ == "__main__":
	main()
