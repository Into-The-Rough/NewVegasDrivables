#!/usr/bin/env python3
"""Burnt diffuse variants for the motor chariot wreck.

Every diffuse the chariot renders gets a charred copy: darkened, mostly
desaturated, with soot creeping up from the lower half of the texture. Normal
maps are shared with the live vehicle. The vanilla motorcycle, skull, brahmin,
railing and rope textures are read from the game archives, the donor wheel
texture is reduced to 1024 so the wreck does not ship another 22 MB sheet."""

import argparse
import os
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageEnhance

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsa_archive import BSAReader


ROOT = Path(__file__).resolve().parents[1]
TEXCONV = Path(os.environ.get("TEXCONV", "/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe"))
SOURCES = {
	#output stem: (source, archive)
	"motor_chariot_cart_hulk_d": (ROOT / "mod/textures/drivables/motor_chariot_cart_d.dds", None),
	"motor_chariot_tyres_hulk_d": (ROOT / "mod/textures/drivables/motor_chariot_tyres_d.dds", None),
	"motor_chariot_moto_hulk_d": (ROOT / "mod/textures/drivables/motorcycle/fallout_moto_d.dds", None),
	"motor_chariot_bike_hulk_d": ("textures/vehicles/motorcycle01.dds", "textures"),
	"motor_chariot_skull_hulk_d": ("textures/clutter/skeleton/brahminskeleton.dds", "textures"),
	"motor_chariot_brahmin_hulk_d": ("textures/creatures/brahmin/brahmin.dds", "textures"),
	"motor_chariot_rail_hulk_d": ("textures/dungeons/utility/utilitywalkways01.dds", "textures"),
	"motor_chariot_wood_hulk_d": ("textures/architecture/wasteland/nvjacobstownwall.dds", "textures"),
}
MAX_SIZE = 1024


def read_source(source, archive, bsa_dir, scratch):
	if archive is None:
		return Image.open(source)
	for name in ("Fallout - Textures.bsa", "Fallout - Textures2.bsa"):
		reader = BSAReader(str(Path(bsa_dir) / name))
		if reader.has_file(source):
			path = scratch / os.path.basename(source)
			path.write_bytes(reader.extract(source))
			return Image.open(path)
	raise SystemExit(f"{source} is not in the texture archives")


def char(image):
	image = image.convert("RGBA")
	if max(image.size) > MAX_SIZE:
		scale = MAX_SIZE / max(image.size)
		image = image.resize((max(1, round(image.width * scale)), max(1, round(image.height * scale))),
			Image.LANCZOS)
	alpha = image.getchannel("A")
	rgb = image.convert("RGB")
	rgb = ImageEnhance.Color(rgb).enhance(0.35)
	rgb = ImageEnhance.Brightness(rgb).enhance(0.38)
	#soot band, heavier toward the bottom of the sheet
	soot = Image.linear_gradient("L").resize(rgb.size).point(lambda v: int(min(255, 90 + v * 0.45)))
	black = Image.new("RGB", rgb.size, (18, 14, 12))
	rgb = Image.composite(black, rgb, soot.point(lambda v: int(v * 0.55)))
	result = rgb.convert("RGBA")
	result.putalpha(alpha)
	return result


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--bsa-dir", default="/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data")
	parser.add_argument("--png-dir", default=str(ROOT / "assets/work/motor_chariot/hulk_png"))
	parser.add_argument("--output", default=str(ROOT / "mod/textures/drivables"))
	args = parser.parse_args()
	png_dir = Path(args.png_dir)
	png_dir.mkdir(parents=True, exist_ok=True)
	for stem, (source, archive) in SOURCES.items():
		image = read_source(source, archive, args.bsa_dir, png_dir)
		burnt = char(image)
		png = png_dir / f"{stem}.png"
		burnt.save(png)
		alpha = archive is not None and stem.endswith("brahmin_hulk_d")
		fmt = "BC3_UNORM" if alpha else "BC1_UNORM"
		subprocess.run([str(TEXCONV), "-nologo", "-y", "-dx9", "-m", "0", "-f", fmt, "-o",
			subprocess.run(["wslpath", "-w", args.output], capture_output=True, text=True, check=True).stdout.strip(),
			subprocess.run(["wslpath", "-w", str(png)], capture_output=True, text=True, check=True).stdout.strip()],
			check=True, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
		print(f"{stem}.dds <- {source} {burnt.size[0]}x{burnt.size[1]} {fmt}")


if __name__ == "__main__":
	main()
