#!/usr/bin/env python3
"""FNV texture sheets for the Rusty Biplane.

the per-part PBR bakes are packed into one 2048 atlas, each part cropped to the uv rectangle it uses
and sized by its surface area over its uv fill, the OpenGL normals turn DirectX with gloss from
roughness and metalness in the alpha.
writes <plane>_d.png, <plane>_n.png, <plane>_atlas.json and manifest.txt into --output.
"""
import argparse
import json
from pathlib import Path

import numpy as np
from PIL import Image

SIZE = 2048
#inner padding of each atlas cell, edge pixels repeat into it so mips do not bleed neighbours
PAD = 8
#formula convention: gloss = (1 - roughness)(0.55 + 0.45 metal) x 0.85
GLOSS_SCALE = 0.85
#the windscreen has no bake, a pale tinted glass cell
GLASS = "Material.002"
GLASS_COLOUR = (196, 204, 210)
GLASS_GLOSS = 200
GLASS_CELL = 64


def sheet(textures, part, kind):
	stem = part.replace("_Baked", "")
	found = sorted(textures.glob(f"{stem}_Bake1_PBR_{kind}*.png"))
	if not found:
		raise FileNotFoundError(f"{stem} {kind}")
	return Image.open(found[0])


def pack(sizes):
	#shelf packing tallest first, returns top-left corners or None when it overflows
	order = sorted(sizes, key=lambda k: (-sizes[k][1], -sizes[k][0], k))
	x = y = shelf = 0
	spots = {}
	for key in order:
		w, h = sizes[key]
		if x + w > SIZE:
			x, y, shelf = 0, y + shelf, 0
		if w > SIZE or y + h > SIZE:
			return None
		spots[key] = (x, y)
		x += w
		shelf = max(shelf, h)
	return spots


def layout(parts):
	#cell area follows surface area over uv fill, aspect follows the cropped source rectangle
	weights = {}
	for name, part in parts.items():
		if name == GLASS:
			continue
		u0, v0, u1, v1 = part["rect"]
		weights[name] = (part["area"] / max(part["fill"], 0.05), max(u1 - u0, 1e-3) / max(v1 - v0, 1e-3))

	def sizes_at(k):
		out = {GLASS: (GLASS_CELL, GLASS_CELL)}
		for name, (weight, aspect) in weights.items():
			area = k * weight ** 0.85
			w = max(32, int(round((area * aspect) ** 0.5 / 4)) * 4)
			h = max(32, int(round((area / aspect) ** 0.5 / 4)) * 4)
			out[name] = (min(w, SIZE), min(h, SIZE))
		return out

	lo, hi = 1.0, 1e9
	for _ in range(60):
		mid = (lo * hi) ** 0.5
		if pack(sizes_at(mid)):
			lo = mid
		else:
			hi = mid
	sizes = sizes_at(lo)
	return sizes, pack(sizes)


def padded(image, w, h, mode):
	inner = image.convert(mode).resize((w - 2 * PAD, h - 2 * PAD), Image.Resampling.LANCZOS)
	array = np.asarray(inner)
	pad = ((PAD, PAD), (PAD, PAD)) + (((0, 0),) if array.ndim == 3 else ())
	return Image.fromarray(np.pad(array, pad, mode="edge"), mode)


def crop(image, rect):
	u0, v0, u1, v1 = rect
	w, h = image.size
	box = (int(u0 * w), int((1 - v1) * h), max(int(u0 * w) + 1, int(np.ceil(u1 * w))), max(int((1 - v1) * h) + 1, int(np.ceil((1 - v0) * h))))
	return image.crop(box), box


def rusty(source, output, parts_path):
	parts = json.loads(parts_path.read_text(encoding="utf-8"))
	textures = source / "textures"
	sizes, spots = layout(parts)
	diffuse = Image.new("RGB", (SIZE, SIZE), (0, 0, 0))
	normal = Image.new("RGBA", (SIZE, SIZE), (128, 128, 255, 0))
	atlas = {}
	for name, (x, y) in spots.items():
		w, h = sizes[name]
		if name == GLASS:
			rect = [0.0, 0.0, 1.0, 1.0]
			diffuse.paste(Image.new("RGB", (w, h), GLASS_COLOUR), (x, y))
			normal.paste(Image.new("RGBA", (w, h), (128, 128, 255, GLASS_GLOSS)), (x, y))
		else:
			rect = parts[name]["rect"]
			base, box = crop(sheet(textures, name, "Diffuse"), rect)
			#the uv rectangle snaps out to whole source texels
			sw, sh = sheet(textures, name, "Diffuse").size
			rect = [box[0] / sw, 1 - box[3] / sh, box[2] / sw, 1 - box[1] / sh]
			diffuse.paste(padded(base, w, h, "RGB"), (x, y))
			n = sheet(textures, name, "Normal").convert("RGB")
			n = n.resize((sw, sh), Image.Resampling.LANCZOS) if n.size != (sw, sh) else n
			n = np.asarray(n.crop(box)).astype(np.float32)
			n[..., 1] = 255 - n[..., 1]
			rough = sheet(textures, name, "Roughness").convert("L").resize((sw, sh), Image.Resampling.LANCZOS).crop(box)
			metal = sheet(textures, name, "Metalness").convert("L").resize((sw, sh), Image.Resampling.LANCZOS).crop(box)
			gloss = (1 - np.asarray(rough) / 255.0) * (0.55 + 0.45 * np.asarray(metal) / 255.0) * GLOSS_SCALE
			rgba = np.dstack((n, gloss * 255.0))
			normal.paste(padded(Image.fromarray(np.uint8(np.clip(rgba + 0.5, 0, 255)), "RGBA"), w, h, "RGBA"), (x, y))
		#inner rectangle in blender uv space, v up from the bottom of the sheet
		cell = [(x + PAD) / SIZE, 1 - (y + h - PAD) / SIZE, (x + w - PAD) / SIZE, 1 - (y + PAD) / SIZE]
		atlas[name] = {"rect": rect, "cell": cell, "pixels": [x, y, w, h]}
	diffuse.save(output / "rusty_biplane_d.png", optimize=True)
	normal.save(output / "rusty_biplane_n.png", optimize=True)
	(output / "rusty_biplane_atlas.json").write_text(json.dumps(atlas, indent=1) + "\n", encoding="utf-8")
	used = sum(w * h for w, h in sizes.values()) / SIZE ** 2
	print(f"rusty atlas: {len(atlas)} cells, {used:.0%} of the sheet")
	return ["rusty_biplane_d.png|DXT1|diffuse", "rusty_biplane_n.png|DXT5|normal"]


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--plane", required=True, choices=("rusty_biplane",))
	parser.add_argument("--source", required=True, type=Path, help="the extracted Sketchfab archive")
	parser.add_argument("--parts", type=Path, help="uv_parts.json from the blender uv stage")
	parser.add_argument("--output", required=True, type=Path)
	args = parser.parse_args()
	args.output.mkdir(parents=True, exist_ok=True)
	manifest = rusty(args.source, args.output, args.parts)
	(args.output / "manifest.txt").write_text("\n".join(manifest) + "\n", encoding="utf-8")


if __name__ == "__main__":
	main()
