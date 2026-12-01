#!/usr/bin/env python3

import argparse
import io
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont


ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "mod/textures/interface/drivables/horsewheel"
PREVIEW = ROOT / "assets/work/horse-command-wheel"
DEFAULT_TEXCONV = Path("/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe")
SIZE = 512
SS = 4
ALPHA = 212

SHAPES = {
	"horse": (
		"0 0 576 512",
		"M448 238.1l0-78.1 16 0 9.8 19.6c12.5 25.1 42.2 36.4 68.3 26c20.5-8.2 33.9-28 33.9-50.1L576 80c0-19.1-8.4-36.3-21.7-48l5.7 0c8.8 0 16-7.2 16-16s-7.2-16-16-16L480 0 448 0C377.3 0 320 57.3 320 128l-96 0-20.8 0-54.4 0c-30.7 0-57.6 16.3-72.5 40.8C33.2 174.5 0 211.4 0 256l0 56c0 13.3 10.7 24 24 24s24-10.7 24-24l0-56c0-13.4 6.6-25.2 16.7-32.5c1.6 13 6.3 25.4 13.6 36.4l28.2 42.4c8.3 12.4 6.4 28.7-1.2 41.6c-16.5 28-20.6 62.2-10 93.9l17.5 52.4c4.4 13.1 16.6 21.9 30.4 21.9l33.7 0c21.8 0 37.3-21.4 30.4-42.1l-20.8-62.5c-2.1-6.4-.5-13.4 4.3-18.2l12.7-12.7c13.2-13.2 20.6-31.1 20.6-49.7c0-2.3-.1-4.6-.3-6.9l84 24c4.1 1.2 8.2 2.1 12.3 2.8L320 480c0 17.7 14.3 32 32 32l32 0c17.7 0 32-14.3 32-32l0-164.3c19.2-19.2 31.5-45.7 32-75.7l0-1.9zM496 64a16 16 0 1 1 0 32 16 16 0 1 1 0-32z",
	),
	"horse_head": (
		"0 0 640 512",
		"M64 464l0-147.1c0-108.4 68.3-205.1 170.5-241.3L404.2 15.5C425.6 7.9 448 23.8 448 46.4c0 11-5.5 21.2-14.6 27.3L400 96c48.1 0 91.2 29.8 108.1 74.9l48.6 129.5c11.8 31.4 4.1 66.8-19.6 90.5c-16 16-37.8 25.1-60.5 25.1l-3.4 0c-26.1 0-50.9-11.6-67.6-31.7l-32.3-38.7c-11.7 4.1-24.2 6.4-37.3 6.4c-6.3 0-12.5-.5-18.6-1.5c-3.6-.6-7.2-1.4-10.7-2.3c-28.9-7.8-53.1-26.8-67.8-52.2c-4.4-7.6-14.2-10.3-21.9-5.8s-10.3 14.2-5.8 21.9c24 41.5 68.3 70 119.3 71.9l47.2 70.8c4 6.1 6.2 13.2 6.2 20.4c0 20.3-16.5 36.8-36.8 36.8L112 512c-26.5 0-48-21.5-48-48zM392 224a24 24 0 1 0 0-48 24 24 0 1 0 0 48z",
	),
	"wheat": (
		"0 0 512 512",
		"M505 41c9.4-9.4 9.4-24.6 0-33.9s-24.6-9.4-33.9 0L383 95c-9.4 9.4-9.4 24.6 0 33.9s24.6 9.4 33.9 0l88-88zM305.5 27.3c-6.2-6.2-16.4-6.2-22.6 0L271.5 38.6c-37.5 37.5-37.5 98.3 0 135.8l10.4 10.4-30.5 30.5c-3.4-27.3-15.5-53.8-36.5-74.8l-11.3-11.3c-6.2-6.2-16.4-6.2-22.6 0l-11.3 11.3c-37.5 37.5-37.5 98.3 0 135.8l10.4 10.4-30.5 30.5c-3.4-27.3-15.5-53.8-36.5-74.8L101.8 231c-6.2-6.2-16.4-6.2-22.6 0L67.9 242.3c-37.5 37.5-37.5 98.3 0 135.8l10.4 10.4L9.4 457.4c-12.5 12.5-12.5 32.8 0 45.3s32.8 12.5 45.3 0l68.9-68.9 12.2 12.2c37.5 37.5 98.3 37.5 135.8 0l11.3-11.3c6.2-6.2 6.2-16.4 0-22.6l-11.3-11.3c-21.8-21.8-49.6-34.1-78.1-36.9l31.9-31.9 12.2 12.2c37.5 37.5 98.3 37.5 135.8 0l11.3-11.3c6.2-6.2 6.2-16.4 0-22.6l-11.3-11.3c-21.8-21.8-49.6-34.1-78.1-36.9l31.9-31.9 12.2 12.2c37.5 37.5 98.3 37.5 135.8 0L486.5 231c6.2-6.2 6.2-16.4 0-22.6L475.2 197c-5.2-5.2-10.6-9.8-16.4-13.9L505 137c9.4-9.4 9.4-24.6 0-33.9s-24.6-9.4-33.9 0l-59.4 59.4c-20.6-4.4-42-3.7-62.3 2.1c6.1-21.3 6.6-43.8 1.4-65.3L409 41c9.4-9.4 9.4-24.6 0-33.9s-24.6-9.4-33.9 0L329.1 52.9c-3.7-5-7.8-9.8-12.4-14.3L305.5 27.3z",
	),
	"star": (
		"0 0 576 512",
		"M316.9 18C311.6 7 300.4 0 288.1 0s-23.4 7-28.8 18L195 150.3 51.4 171.5c-12 1.8-22 10.2-25.7 21.7s-.7 24.2 7.9 32.7L137.8 329 113.2 474.7c-2 12 3 24.2 12.9 31.3s23 8 33.8 2.3l128.3-68.5 128.3 68.5c10.8 5.7 23.9 4.9 33.8-2.3s14.9-19.3 12.9-31.3L438.5 329 542.7 225.9c8.6-8.5 11.7-21.2 7.9-32.7s-13.7-19.9-25.7-21.7L381.2 150.3 316.9 18z",
	),
}


def svg_mask(name, width, height):
	viewbox, path = SHAPES[name]
	svg = (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="{viewbox}">'
		f'<path fill="#fff" d="{path}"/></svg>').encode()
	result = subprocess.run([
		"convert", "-background", "none", "svg:-", "-resize",
		f"{int(width)}x{int(height)}", "png:-",
	], input=svg, capture_output=True, check=True)
	return Image.open(io.BytesIO(result.stdout)).convert("RGBA").getchannel("A")


def blank():
	return Image.new("L", (SIZE * SS, SIZE * SS), 0)


def place(target, name, box, rotation=0):
	x, y, width, height = box
	part = svg_mask(name, width * SS, height * SS)
	if rotation:
		part = part.rotate(rotation, Image.Resampling.BICUBIC, expand=True)
	px = int((x + width * 0.5) * SS - part.width * 0.5)
	py = int((y + height * 0.5) * SS - part.height * 0.5)
	layer = blank()
	layer.paste(part, (px, py), part)
	return ImageChops.lighter(target, layer)


def line(draw, points, width):
	draw.line([(int(x * SS), int(y * SS)) for x, y in points], fill=255,
		width=int(width * SS), joint="curve")


def active_icon():
	mask = place(blank(), "horse_head", (48, 100, 370, 296))
	return place(mask, "star", (345, 67, 118, 105), -8)


def feed_icon():
	mask = place(blank(), "horse_head", (14, 70, 340, 272), -12)
	mask = place(mask, "wheat", (310, 198, 142, 142), 8)
	draw = ImageDraw.Draw(mask)
	draw.polygon([(260 * SS, 345 * SS), (468 * SS, 345 * SS),
		(435 * SS, 433 * SS), (293 * SS, 433 * SS)], fill=255)
	draw.line([(270 * SS, 360 * SS), (458 * SS, 360 * SS)], fill=0,
		width=10 * SS)
	return mask


def horse_arrow_icon(wait=False):
	mask = place(blank(), "horse", (24, 104, 360, 320))
	draw = ImageDraw.Draw(mask)
	if wait:
		draw.rounded_rectangle((376 * SS, 174 * SS, 408 * SS, 388 * SS),
			radius=12 * SS, fill=255)
		draw.rounded_rectangle((434 * SS, 174 * SS, 466 * SS, 388 * SS),
			radius=12 * SS, fill=255)
	else:
		line(draw, [(332, 278), (466, 278)], 30)
		draw.polygon([(430 * SS, 222 * SS), (492 * SS, 278 * SS),
			(430 * SS, 334 * SS)], fill=255)
	return mask


def ride_icon():
	mask = place(blank(), "horse", (36, 125, 432, 384))
	draw = ImageDraw.Draw(mask)
	draw.ellipse((226 * SS, 54 * SS, 292 * SS, 120 * SS), fill=255)
	line(draw, [(255, 128), (258, 230)], 43)
	line(draw, [(255, 154), (321, 205), (385, 185)], 24)
	line(draw, [(252, 218), (211, 286), (254, 332)], 26)
	line(draw, [(269, 219), (316, 276), (291, 337)], 26)
	return mask


def untether_icon():
	mask = place(blank(), "horse_head", (22, 66, 330, 264))
	draw = ImageDraw.Draw(mask)
	line(draw, [(300, 275), (339, 294), (359, 322)], 16)
	line(draw, [(382, 345), (413, 363), (430, 363)], 16)
	line(draw, [(354, 305), (342, 331)], 11)
	line(draw, [(386, 333), (372, 358)], 11)
	line(draw, [(435, 204), (435, 440)], 27)
	line(draw, [(393, 216), (479, 216)], 27)
	return mask


def saddlebags_icon():
	mask = blank()
	draw = ImageDraw.Draw(mask)
	draw.rounded_rectangle((48 * SS, 194 * SS, 241 * SS, 424 * SS),
		radius=28 * SS, fill=255)
	draw.rounded_rectangle((271 * SS, 194 * SS, 464 * SS, 424 * SS),
		radius=28 * SS, fill=255)
	line(draw, [(166, 220), (205, 126), (307, 126), (346, 220)], 38)
	draw.polygon([(52 * SS, 213 * SS), (236 * SS, 213 * SS),
		(220 * SS, 282 * SS), (73 * SS, 282 * SS)], fill=255)
	draw.polygon([(276 * SS, 213 * SS), (460 * SS, 213 * SS),
		(439 * SS, 282 * SS), (292 * SS, 282 * SS)], fill=255)
	draw.line([(67 * SS, 288 * SS), (226 * SS, 288 * SS)], fill=0,
		width=10 * SS)
	draw.line([(286 * SS, 288 * SS), (445 * SS, 288 * SS)], fill=0,
		width=10 * SS)
	draw.rounded_rectangle((128 * SS, 270 * SS, 164 * SS, 321 * SS),
		radius=6 * SS, fill=0)
	draw.rounded_rectangle((348 * SS, 270 * SS, 384 * SS, 321 * SS),
		radius=6 * SS, fill=0)
	return mask


def stimpak_icon():
	mask = place(blank(), "horse_head", (18, 150, 300, 240), -6)
	syringe = Image.new("L", (SIZE * SS, SIZE * SS), 0)
	draw = ImageDraw.Draw(syringe)
	draw.rounded_rectangle((236 * SS, 214 * SS, 396 * SS, 282 * SS),
		radius=14 * SS, fill=255)
	draw.rounded_rectangle((252 * SS, 228 * SS, 380 * SS, 268 * SS),
		radius=8 * SS, fill=0)
	for x in (284, 316, 348):
		draw.line([(x * SS, 228 * SS), (x * SS, 246 * SS)], fill=255, width=7 * SS)
	draw.rectangle((396 * SS, 234 * SS, 436 * SS, 262 * SS), fill=255)
	draw.rectangle((436 * SS, 204 * SS, 452 * SS, 292 * SS), fill=255)
	draw.rectangle((202 * SS, 236 * SS, 236 * SS, 260 * SS), fill=255)
	line(draw, [(202, 248), (130, 248)], 6)
	syringe = syringe.rotate(28, Image.Resampling.BICUBIC, center=(320 * SS, 248 * SS))
	moved = blank()
	moved.paste(syringe, (20 * SS, -112 * SS))
	syringe = moved
	return ImageChops.lighter(mask, syringe)


def state_image(mask, selected):
	mask = mask.resize((SIZE, SIZE), Image.Resampling.LANCZOS)
	if selected:
		alpha = mask
	else:
		expanded = mask.filter(ImageFilter.MaxFilter(9))
		contracted = mask.filter(ImageFilter.MinFilter(9))
		alpha = ImageChops.subtract(expanded, contracted)
	alpha = alpha.point(lambda value: min(ALPHA, round(value * ALPHA / 255)))
	image = Image.new("RGBA", (SIZE, SIZE), (255, 255, 255, 0))
	image.putalpha(alpha)
	return image


def windows_path(path):
	return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


def convert_dds(texconv, png, destination):
	destination.parent.mkdir(parents=True, exist_ok=True)
	with tempfile.TemporaryDirectory() as directory:
		temp = Path(directory)
		subprocess.run([
			str(texconv), "-nologo", "-y", "-dx9", "-m", "0",
			"-f", "BC3_UNORM", "-sepalpha", "-o", windows_path(temp),
			windows_path(png),
		], check=True, capture_output=True)
		generated = temp / (png.stem + ".dds")
		destination.write_bytes(generated.read_bytes())


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--texconv", type=Path, default=DEFAULT_TEXCONV)
	args = parser.parse_args()
	icons = {
		"active": active_icon(),
		"feed": feed_icon(),
		"follow": horse_arrow_icon(),
		"wait": horse_arrow_icon(True),
		"ride": ride_icon(),
		"untether": untether_icon(),
		"saddlebags": saddlebags_icon(),
		"stimpak": stimpak_icon(),
	}
	OUTPUT.mkdir(parents=True, exist_ok=True)
	PREVIEW.mkdir(parents=True, exist_ok=True)
	preview = Image.new("RGBA", (SIZE * 4, SIZE * 2), (34, 27, 17, 255))
	font = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 25)
	with tempfile.TemporaryDirectory() as directory:
		temp = Path(directory)
		for index, (name, mask) in enumerate(icons.items()):
			for selected in (False, True):
				suffix = "on" if selected else "off"
				image = state_image(mask, selected)
				png = temp / f"{name}_{suffix}.png"
				image.save(png)
				convert_dds(args.texconv, png, OUTPUT / f"{name}_{suffix}.dds")
			if index < 8:
				x = index % 4 * SIZE
				y = index // 4 * SIZE
				amber = Image.new("RGBA", (SIZE, SIZE), (255, 178, 48, 0))
				amber.putalpha(state_image(mask, False).getchannel("A"))
				preview.alpha_composite(amber, (x, y))
				ImageDraw.Draw(preview).text((x + 16, y + 14), name.upper(),
					font=font, fill=(255, 178, 48, 255))
	preview.save(PREVIEW / "horse_command_icons.png")
	print(f"built {len(icons) * 2} horse command textures in {OUTPUT}")


if __name__ == "__main__":
	main()
