#!/usr/bin/env python3

import argparse
import math
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont


ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "mod/textures/interface/drivables/vehiclewheel"
PREVIEW = ROOT / "assets/work/vehicle-command-wheel"
DEFAULT_TEXCONV = Path("/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe")
SIZE = 512
SS = 4
ALPHA = 212


def blank():
	return Image.new("L", (SIZE * SS, SIZE * SS), 0)


def scaled_box(box):
	return tuple(int(value * SS) for value in box)


def line(draw, points, width, fill=255):
	draw.line([(int(x * SS), int(y * SS)) for x, y in points], fill=fill,
		width=int(width * SS), joint="curve")


def drive_icon():
	mask = blank()
	draw = ImageDraw.Draw(mask)
	draw.ellipse(scaled_box((82, 82, 430, 430)), fill=255)
	draw.ellipse(scaled_box((132, 132, 380, 380)), fill=0)
	draw.ellipse(scaled_box((217, 217, 295, 295)), fill=255)
	line(draw, [(256, 236), (256, 126)], 34)
	line(draw, [(238, 266), (146, 342)], 34)
	line(draw, [(274, 266), (366, 342)], 34)
	return mask


def repair_icon():
	mask = blank()
	draw = ImageDraw.Draw(mask)
	line(draw, [(145, 386), (354, 177)], 70)
	draw.ellipse(scaled_box((80, 321, 210, 451)), fill=255)
	draw.ellipse(scaled_box((119, 360, 171, 412)), fill=0)
	draw.ellipse(scaled_box((286, 72, 436, 222)), fill=255)
	draw.polygon([
		(346 * SS, 130 * SS), (451 * SS, 61 * SS),
		(470 * SS, 152 * SS), (387 * SS, 205 * SS),
	], fill=0)
	return mask


def refuel_icon():
	mask = blank()
	draw = ImageDraw.Draw(mask)
	draw.rounded_rectangle(scaled_box((104, 88, 334, 421)),
		radius=24 * SS, fill=255)
	draw.rounded_rectangle(scaled_box((143, 128, 295, 235)),
		radius=12 * SS, fill=0)
	draw.rectangle(scaled_box((74, 401, 366, 443)), fill=255)
	line(draw, [(332, 143), (392, 162), (415, 217), (415, 355)], 30)
	draw.polygon([
		(367 * SS, 117 * SS), (435 * SS, 139 * SS),
		(451 * SS, 194 * SS), (410 * SS, 207 * SS),
		(390 * SS, 165 * SS),
	], fill=255)
	draw.ellipse(scaled_box((198, 275, 266, 357)), fill=0)
	draw.polygon([
		(232 * SS, 250 * SS), (191 * SS, 316 * SS),
		(273 * SS, 316 * SS),
	], fill=0)
	return mask


def storage_icon():
	mask = blank()
	draw = ImageDraw.Draw(mask)
	draw.rounded_rectangle(scaled_box((76, 206, 436, 424)),
		radius=28 * SS, fill=255)
	draw.polygon([
		(103 * SS, 102 * SS), (409 * SS, 102 * SS),
		(455 * SS, 225 * SS), (57 * SS, 225 * SS),
	], fill=255)
	line(draw, [(74, 234), (438, 234)], 20, 0)
	draw.rounded_rectangle(scaled_box((220, 214, 292, 290)),
		radius=10 * SS, fill=0)
	draw.rounded_rectangle(scaled_box((237, 229, 275, 271)),
		radius=5 * SS, fill=255)
	return mask


def restore_icon():
	mask = blank()
	draw = ImageDraw.Draw(mask)
	cx = cy = 246
	points = []
	for index in range(32):
		angle = -math.pi / 2 + index * math.pi / 16
		radius = 170 if index % 4 in (0, 1) else 137
		points.append((int((cx + math.cos(angle) * radius) * SS),
			int((cy + math.sin(angle) * radius) * SS)))
	draw.polygon(points, fill=255)
	draw.ellipse(scaled_box((155, 155, 337, 337)), fill=0)
	draw.ellipse(scaled_box((205, 205, 287, 287)), fill=255)
	draw.ellipse(scaled_box((220, 220, 272, 272)), fill=0)
	draw.ellipse(scaled_box((330, 320, 478, 468)), fill=255)
	draw.rectangle(scaled_box((386, 342, 422, 446)), fill=0)
	draw.rectangle(scaled_box((352, 376, 456, 412)), fill=0)
	return mask


def ramp_icon():
	mask = blank()
	draw = ImageDraw.Draw(mask)
	line(draw, [(108, 344), (108, 106), (318, 106), (318, 344)], 34)
	line(draw, [(108, 344), (318, 344), (430, 432), (220, 432), (108, 344)], 30)
	line(draw, [(150, 373), (354, 373)], 15)
	line(draw, [(187, 403), (392, 403)], 15)
	line(draw, [(213, 164), (213, 290)], 28)
	line(draw, [(169, 248), (213, 292), (257, 248)], 28)
	return mask


def menu_icon():
	mask = blank()
	draw = ImageDraw.Draw(mask)
	draw.rounded_rectangle(scaled_box((66, 80, 446, 432)),
		radius=30 * SS, fill=255)
	draw.rounded_rectangle(scaled_box((104, 118, 408, 394)),
		radius=12 * SS, fill=0)
	for y, knob in ((178, 190), (256, 326), (334, 236)):
		line(draw, [(138, y), (374, y)], 24)
		draw.ellipse(scaled_box((knob - 32, y - 32, knob + 32, y + 32)), fill=255)
		draw.ellipse(scaled_box((knob - 13, y - 13, knob + 13, y + 13)), fill=0)
	return mask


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
		"repair": repair_icon(),
		"refuel": refuel_icon(),
		"storage": storage_icon(),
		"drive": drive_icon(),
		"restore": restore_icon(),
		"ramp": ramp_icon(),
		"menu": menu_icon(),
	}
	OUTPUT.mkdir(parents=True, exist_ok=True)
	PREVIEW.mkdir(parents=True, exist_ok=True)
	preview = Image.new("RGBA", (SIZE * len(icons), SIZE), (34, 27, 17, 255))
	font = ImageFont.truetype(
		"/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 25)
	with tempfile.TemporaryDirectory() as directory:
		temp = Path(directory)
		for index, (name, mask) in enumerate(icons.items()):
			for selected in (False, True):
				suffix = "on" if selected else "off"
				image = state_image(mask, selected)
				png = temp / f"{name}_{suffix}.png"
				image.save(png)
				convert_dds(args.texconv, png, OUTPUT / f"{name}_{suffix}.dds")
			amber = Image.new("RGBA", (SIZE, SIZE), (255, 178, 48, 0))
			amber.putalpha(state_image(mask, False).getchannel("A"))
			preview.alpha_composite(amber, (index * SIZE, 0))
			ImageDraw.Draw(preview).text((index * SIZE + 16, 14), name.upper(),
				font=font, fill=(255, 178, 48, 255))
	preview.save(PREVIEW / "vehicle_command_icons.png")
	print(f"built {len(icons) * 2} vehicle command textures in {OUTPUT}")


if __name__ == "__main__":
	main()
