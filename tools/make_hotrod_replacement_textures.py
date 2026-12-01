import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageEnhance, ImageOps
from scipy.ndimage import distance_transform_edt


MATERIALS = ("primary", "secondary", "wheels")
#the "Vintage" plate on the left flank maps to this secondary rectangle, it takes the
#bodywork the plate sits on, a primary patch from under it (x0, y0, x1, y1 at 1024)
BADGE = (879, 619, 904, 709)
UNDER = (401, 437)


def wreck_diffuse(image):
	grey = ImageOps.grayscale(image)
	grey = ImageEnhance.Contrast(grey).enhance(1.12)
	soot = ImageOps.colorize(grey, black=(10, 8, 7), white=(94, 72, 51))
	return Image.blend(image, soot, 0.72)


def extend_islands(sheets, coverage):
	#the source leaves the space between uv islands black, which the mip chain blends
	#into the island edges: normals tilt sideways and the roughness there reads as full
	#gloss, so every unused texel takes its nearest island pixel instead
	indices = distance_transform_edt(~coverage, return_distances=False, return_indices=True)
	return [sheet[indices[0], indices[1]] for sheet in sheets]


def load_extended(source, name, size):
	sheets = {kind: np.asarray(Image.open(source / f"hotrod_{name}_{kind}.png").convert("RGB" if kind in ("diffuse", "normal") else "L"))
		for kind in ("diffuse", "normal", "roughness", "metallic")}
	coverage = sheets["normal"][..., 2] > 25
	if not coverage.all():
		filled = extend_islands(list(sheets.values()), coverage)
		sheets = dict(zip(sheets, filled))
	return {kind: Image.fromarray(sheet).resize(size, Image.Resampling.LANCZOS) for kind, sheet in sheets.items()}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--output", required=True)
	args = parser.parse_args()
	source = Path(args.source)
	output = Path(args.output)
	output.mkdir(parents=True, exist_ok=True)
	size = (1024, 1024)
	manifest = []
	diffuse_images = {}
	materials = {name: load_extended(source, name, size) for name in MATERIALS}
	x0, y0, x1, y1 = BADGE
	for kind, sheet in materials["secondary"].items():
		patch = materials["primary"][kind].crop((UNDER[0], UNDER[1], UNDER[0] + x1 - x0, UNDER[1] + y1 - y0))
		sheet.paste(patch, (x0, y0))
	for name in MATERIALS:
		sheets = materials[name]
		diffuse = sheets["diffuse"]
		diffuse_images[name] = diffuse
		normal = sheets["normal"]
		roughness = sheets["roughness"]
		metallic = sheets["metallic"]
		#the game has one tight specular exponent per material, so a pbr roughness has to
		#fall off steeply into the specular mask or the tyre rubber carries a sheen the
		#sun turns tan, and a dielectric reflects far less than a metal at the same roughness
		smooth = 1.0 - np.asarray(roughness).astype(np.float32) / 255.0
		metal = np.asarray(metallic).astype(np.float32) / 255.0
		gloss = Image.fromarray((smooth * smooth * (0.55 + 0.45 * metal) * 255.0 + 0.5).astype(np.uint8))

		diffuse_name = f"hotrod_{name}_d.png"
		normal_name = f"hotrod_{name}_n.png"
		hulk_name = f"hotrod_{name}_hulk_d.png"
		diffuse.save(output / diffuse_name, optimize=True)
		normal.putalpha(gloss)
		normal.save(output / normal_name, optimize=True)
		wreck_diffuse(diffuse).save(output / hulk_name, optimize=True)
		manifest.extend((
			f"{diffuse_name}|DXT1|diffuse",
			f"{normal_name}|DXT5|normal",
			f"{hulk_name}|DXT1|diffuse",
		))
	glass = diffuse_images["secondary"].convert("RGBA")
	glass.putalpha(Image.new("L", size, 96))
	glass.save(output / "hotrod_glass_d.png", optimize=True)
	manifest.append("hotrod_glass_d.png|DXT5|diffuse")
	(output / "manifest.txt").write_text("\n".join(manifest) + "\n", encoding="utf-8")


if __name__ == "__main__":
	main()
