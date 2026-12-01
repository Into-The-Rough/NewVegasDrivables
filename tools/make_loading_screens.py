#!/usr/bin/env python3
# manifest: TOML [[screen]] tables with id, source, optional focus_x/focus_y (0..1), zoom (>=1), tip, grade (false for renders)

import argparse
import csv
import struct
import subprocess
import sys
import tempfile
import tomllib
import zlib
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont


ROOT = Path(__file__).resolve().parents[1]
DDS_DIR = ROOT / "mod/textures/interface/loading/drivables"
TEXTURE_PREFIX = "interface\\loading\\drivables\\"
PREVIEWS = ROOT / "build/loading_previews"
DEFAULT_TEXCONV = Path("/mnt/d/Modding/FNVEdit 4.1.5f/Edit Scripts/Texconvx64.exe")

#the loading menu stretches the texture over the whole screen
DISPLAY_ASPECT = 16 / 9
WIDTHS = (2048, 1024)

LUMA = np.array((0.2126, 0.7152, 0.0722), np.float32)
SATURATION = 0.9
CONTRAST = 0.22
BLACK_LIFT = np.array((0.035, 0.028, 0.02), np.float32)
WARM_HIGHLIGHT = np.array((1.06, 1.01, 0.9), np.float32)
VIGNETTE_STRENGTH = 0.26
VIGNETTE_INNER = 0.42
GRAIN = 0.022
BORDER = 6
BORDER_COLOUR = (36, 27, 19)

SHEET_TILE = (850, 400)
SHEET_COLUMNS = 2
SHEET_GAP = 16
SHEET_BACKGROUND = (20, 17, 14)
SHEET_TEXT = (214, 196, 160)


def windows_path(path):
	return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


def load_manifest(path):
	screens = tomllib.loads(path.read_text(encoding="utf-8")).get("screen", [])
	if not screens:
		sys.exit(f"{path}: no [[screen]] entries")
	seen = set()
	for screen in screens:
		for key in ("id", "source"):
			if key not in screen:
				sys.exit(f"{path}: entry missing '{key}': {screen}")
		if screen["id"] in seen:
			sys.exit(f"{path}: duplicate id '{screen['id']}'")
		seen.add(screen["id"])
		source = Path(screen["source"])
		screen["source"] = source if source.is_absolute() else path.parent / source
		for key in ("focus_x", "focus_y"):
			value = screen.setdefault(key, 0.5)
			if not 0 <= value <= 1:
				sys.exit(f"{screen['id']}: {key} must be 0..1")
		if screen.setdefault("zoom", 1.0) < 1:
			sys.exit(f"{screen['id']}: zoom must be >= 1")
		screen.setdefault("tip", "")
		screen.setdefault("grade", True)
	return screens


def crop_box(size, focus_x, focus_y, zoom):
	width, height = size
	crop_w = min(width, height * DISPLAY_ASPECT) / zoom
	crop_h = crop_w / DISPLAY_ASPECT
	left = min(max(focus_x * width - crop_w / 2, 0), width - crop_w)
	top = min(max(focus_y * height - crop_h / 2, 0), height - crop_h)
	return (left, top, left + crop_w, top + crop_h)


def pick_width(screen, crop_w, widths):
	for width in widths:
		if round(crop_w) >= width:
			if width != widths[0]:
				print(f"warning: {screen['id']}: crop is {crop_w:.0f} px wide, too small for "
					f"{widths[0]}, using {width} x {width // 2}")
			return width
	sys.exit(f"{screen['id']}: crop is {crop_w:.0f} px wide, too small for {widths[-1]} without upscaling")


def smoothstep(edge0, edge1, x):
	t = np.clip((x - edge0) / (edge1 - edge0), 0, 1)
	return t * t * (3 - 2 * t)


def grade(image, seed):
	x = np.asarray(image, np.float32) / 255
	height, width = x.shape[:2]
	luma = x @ LUMA
	x = np.clip(luma[..., None] + (x - luma[..., None]) * SATURATION, 0, 1)
	x += (smoothstep(0, 1, x) - x) * CONTRAST
	luma = x @ LUMA
	x *= 1 + (WARM_HIGHLIGHT - 1) * (luma * luma)[..., None]
	x = BLACK_LIFT + x * (1 - BLACK_LIFT)
	v, u = np.meshgrid(np.linspace(-1, 1, height, dtype=np.float32),
		np.linspace(-1, 1, width, dtype=np.float32), indexing="ij")
	radius = np.sqrt((u * u + v * v) / 2)
	x *= (1 - VIGNETTE_STRENGTH * smoothstep(VIGNETTE_INNER, 1, radius))[..., None]
	luma = np.clip(x @ LUMA, 0, 1)
	noise = np.random.default_rng(seed).standard_normal((height, width), np.float32)
	x += (noise * GRAIN * (0.35 + 2.6 * luma * (1 - luma)))[..., None]
	graded = Image.fromarray((np.clip(x, 0, 1) * 255 + 0.5).astype(np.uint8), "RGB")
	border = max(1, round(BORDER * width / 2048))
	ImageDraw.Draw(graded).rectangle((0, 0, width - 1, height - 1), outline=BORDER_COLOUR, width=border)
	return graded


def convert_dds(texconv, png, directory):
	directory.mkdir(parents=True, exist_ok=True)
	with tempfile.TemporaryDirectory() as temp:
		result = subprocess.run([
			str(texconv), "-nologo", "-y", "-m", "1", "-f", "BC1_UNORM",
			"-o", windows_path(temp), windows_path(png),
		], capture_output=True, text=True)
		generated = list(Path(temp).iterdir())
		if result.returncode or len(generated) != 1:
			sys.exit(f"texconv failed on {png}:\n{result.stdout}{result.stderr}")
		# this texconv writes an upper-case .DDS extension
		destination = directory / (png.stem + ".dds")
		destination.write_bytes(normalise_header(generated[0].read_bytes()))
	return destination


def normalise_header(dds):
	# match vanilla and the common loading-screen packs: no mip-count flag and a zero depth
	header = bytearray(dds[:128])
	flags = struct.unpack_from("<I", header, 8)[0] & ~0x20000
	struct.pack_into("<I", header, 8, flags)
	struct.pack_into("<I", header, 24, 0)
	return bytes(header) + dds[128:]


def check_dds(path, width, height):
	header = path.read_bytes()[:128]
	assert header[:4] == b"DDS ", path
	dds_height, dds_width = struct.unpack_from("<2I", header, 12)
	mips = struct.unpack_from("<I", header, 28)[0]
	fourcc = header[84:88]
	assert (dds_width, dds_height, fourcc) == (width, height, b"DXT1") and mips <= 1, \
		f"{path}: {dds_width} x {dds_height} {fourcc} mips {mips}"


def contact_sheet(previews, path):
	tile_w, tile_h = SHEET_TILE
	font = ImageFont.load_default(size=22)
	label_h = 34
	columns = min(SHEET_COLUMNS, len(previews))
	rows = -(-len(previews) // columns)
	sheet = Image.new("RGB", (SHEET_GAP + columns * (tile_w + SHEET_GAP),
		SHEET_GAP + rows * (tile_h + label_h + SHEET_GAP)), SHEET_BACKGROUND)
	draw = ImageDraw.Draw(sheet)
	for index, (name, image) in enumerate(previews):
		x = SHEET_GAP + index % columns * (tile_w + SHEET_GAP)
		y = SHEET_GAP + index // columns * (tile_h + label_h + SHEET_GAP)
		sheet.paste(image.resize(SHEET_TILE, Image.LANCZOS), (x, y))
		draw.text((x, y + tile_h + 6), name, fill=SHEET_TEXT, font=font)
	sheet.save(path)


def main():
	parser = argparse.ArgumentParser(description="Build loading-screen DDS textures from screenshots or renders.")
	parser.add_argument("manifest", type=Path)
	parser.add_argument("--previews", type=Path, default=PREVIEWS, help="preview PNGs, CSV and contact sheet")
	parser.add_argument("--dds-dir", type=Path, default=DDS_DIR, help="DDS output folder")
	parser.add_argument("--small", action="store_true", help="1024 x 512 instead of 2048 x 1024")
	parser.add_argument("--texconv", type=Path, default=DEFAULT_TEXCONV)
	args = parser.parse_args()

	screens = load_manifest(args.manifest)
	widths = WIDTHS[1:] if args.small else WIDTHS
	args.previews.mkdir(parents=True, exist_ok=True)
	previews = []
	rows = []
	for screen in screens:
		with Image.open(screen["source"]) as source:
			source = source.convert("RGB")
			box = crop_box(source.size, screen["focus_x"], screen["focus_y"], screen["zoom"])
			width = pick_width(screen, box[2] - box[0], widths)
			# the 2:1 texture is stretched back over a 16:9 screen, so the crop is squeezed into it
			texture = source.resize((width, width // 2), Image.LANCZOS, box=box)
		graded = grade(texture, zlib.crc32(screen["id"].encode())) if screen["grade"] else texture
		png = args.previews / (screen["id"] + ".png")
		graded.save(png)
		dds = convert_dds(args.texconv, png, args.dds_dir)
		check_dds(dds, width, width // 2)
		previews.append((screen["id"], graded))
		rows.append((screen["id"], TEXTURE_PREFIX + screen["id"] + ".dds", screen["tip"]))
		print(f"{screen['id']}: {width} x {width // 2} -> {dds}")

	with open(args.previews / "loading_screens.csv", "w", newline="", encoding="utf-8") as handle:
		writer = csv.writer(handle)
		writer.writerow(("id", "dds", "tip"))
		writer.writerows(rows)
	contact_sheet(previews, args.previews / "contact_sheet.png")
	print(f"previews, CSV and contact sheet in {args.previews}")


if __name__ == "__main__":
	main()
