#!/usr/bin/env python3
"""FNV textures for the 1950s Formula car from its Unreal export.

The Unreal material builds the paint at runtime: the base colour sheet holds a
neutral grey under the paint masks and the material instance supplies the two
paint colours, occlusion darkening and worn metal edges. This bakes that into
one diffuse per material, packs a gloss term from roughness and metallic into
the normal map alpha, chars a wreck diffuse and synthesises a tinted windscreen.

The store liveries are the same material with other parameters: the paint tints
give the red and green cars, and Rust Amount and Dirt Amount raised over the
rust mask, the tiling rust sheets and the dirt masks give the derelict one."""

import argparse
import json
import math
from pathlib import Path

import numpy as np
from PIL import Image

from make_hotrod_replacement_textures import wreck_diffuse


MATERIALS = {
	#material: (source stem, output size, paint masks)
	"body": ("T_ClassicCar_F1_Body", 2048, True),
	"interior": ("T_ClassicCar_F1_Interior", 1024, False),
	"wheels": ("T_ClassicCar_F1_Wheels", 1024, False),
}
GLASS_SIZE = 256
GLOSS_SCALE = 0.85
#livery: material parameter overrides on top of the exported instance, linear colours
LIVERIES = {
	"": {},
	"red": {"vectors": {"CarPaint01": (0.62, 0.035, 0.02), "CarPaint02": (0.85, 0.82, 0.76)}},
	"green": {"vectors": {"CarPaint01": (0.02, 0.16, 0.07), "CarPaint02": (0.85, 0.82, 0.76)}},
	"rust": {
		"vectors": {"CarPaint01": (0.09, 0.22, 0.36), "CarPaint02": (0.42, 0.40, 0.36)},
		"scalars": {"Rust Amount": 0.42, "Dirt Amount": 0.6, "AO Dirt Amount": 0.8},
		"materials": {"interior": {"scalars": {"Rust Amount": 0.22, "Dirt Amount": 0.6}},
			"wheels": {"scalars": {"Rust Amount": 0.55, "Dirt Amount": 0.7}}},
	},
}
RUST_MASK = {"body": ("T_ClassicCar_F1_Body_MetalEdges_Rust", 1), "interior": ("T_ClassicCar_F1_Interior_Dirt_Rust", 1),
	"wheels": ("T_ClassicCar_F1_Wheels_Dirt_Rust", 1)}
DIRT_MASK = {"body": ("T_ClassicCar_F1_Body_Paint_Dirt", 2), "interior": ("T_ClassicCar_F1_Interior_Dirt_Rust", 0),
	"wheels": ("T_ClassicCar_F1_Wheels_Dirt_Rust", 0)}


def srgb_to_linear(value):
	return np.where(value <= 0.04045, value / 12.92, ((value + 0.055) / 1.055) ** 2.4)


def linear_to_srgb(value):
	value = np.clip(value, 0.0, 1.0)
	return np.where(value <= 0.0031308, value * 12.92, 1.055 * value ** (1 / 2.4) - 0.055)


def load(source, stem, size):
	image = Image.open(source / f"{stem}.tga").convert("RGB")
	image = image.resize((size, size), Image.Resampling.LANCZOS)
	return np.asarray(image).astype(np.float32) / 255.0


def save(array, path):
	Image.fromarray((np.clip(array, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)).save(path, optimize=True)


def tile(source, stem, size, tiling):
	#a tiling sheet repeated across the uv square, sampled at the bake resolution
	side = max(64, int(round(size / tiling)))
	sheet = load(source, stem, side)
	reps = int(math.ceil(size / side)) + 1
	return np.tile(sheet, (reps, reps, 1))[:size, :size]


def merge(instance, livery, material):
	merged = {"scalars": dict(instance["scalars"]), "vectors": dict(instance["vectors"])}
	for layer in (livery, livery.get("materials", {}).get(material, {})):
		merged["scalars"].update(layer.get("scalars", {}))
		merged["vectors"].update(layer.get("vectors", {}))
	return merged


def coverage(mask, amount, contrast):
	#the mask is a rust or dirt likelihood, the amount moves the threshold down it
	if amount <= 0:
		return np.zeros_like(mask)
	threshold = 1.0 - amount
	width = 0.5 / max(contrast, 0.5)
	return np.clip((mask - threshold + width) / (2.0 * width), 0.0, 1.0)


def weather(source, material, size, colour, normal, gloss, params):
	scalars, vectors = params["scalars"], params["vectors"]
	rust_amount = scalars.get("Rust Amount", 0.0)
	dirt_amount = scalars.get("Dirt Amount", 0.0)
	if dirt_amount > 0:
		sheet, channel = DIRT_MASK[material]
		mask = load(source, sheet, size)[..., channel:channel + 1]
		grunge = tile(source, "T_K14304-21", size, scalars.get("Dirt Tiling", 6.0))[..., 0:1]
		dirt = coverage(mask * (0.6 + 0.4 * grunge), dirt_amount, scalars.get("Dirt Contrast", 1.0))
		dirt_colour = np.array(vectors["Dirt Col01"][:3]) * grunge + np.array(vectors["Dirt Col02"][:3]) * (1.0 - grunge)
		colour = colour * (1.0 - dirt) + dirt_colour * dirt
		gloss = gloss * (1.0 - 0.7 * dirt[..., 0])
	if rust_amount > 0:
		sheet, channel = RUST_MASK[material]
		mask = load(source, sheet, size)[..., channel:channel + 1]
		tiling = scalars.get("Rust Tiling", 5.0)
		rust = coverage(mask, rust_amount, scalars.get("Rust Contrast", 3.0))
		rust_base = srgb_to_linear(tile(source, "T_Tilable_Rust_BaseCol", size, tiling))
		rust_weight = tile(source, "T_Tilable_Rust_Masks", size, tiling)[..., 1:2]
		secondary = np.array(vectors["Rust Secondary Colour"][:3])
		rust_colour = rust_base * (1.0 - rust_weight) + rust_base * (secondary / secondary.max()) * 1.5 * rust_weight
		colour = colour * (1.0 - rust) + rust_colour * rust
		rust_normal = tile(source, "T_Tilable_Rust_Norm", size, tiling)
		strength = min(scalars.get("Rust Normal Strength", 3.0), 3.0) / 3.0
		normal = normal + (rust_normal - 0.5) * rust * strength
		normal[..., 2:3] = np.maximum(normal[..., 2:3], 0.2)
		gloss = gloss * (1.0 - 0.9 * rust[..., 0])
	return colour, normal, gloss


def bake(source, stem, size, paint, instance, material, livery):
	instance = merge(instance, livery, material)
	base = srgb_to_linear(load(source, f"{stem}_BaseCol", size))
	arm = load(source, f"{stem}_ARM", size)
	occlusion, roughness, metallic = arm[..., 0:1], arm[..., 1:2], arm[..., 2:3]
	colour = base
	if paint:
		masks = load(source, f"{stem}_Paint_Dirt", size)
		edges = load(source, f"{stem}_MetalEdges_Rust", size)[..., 0:1]
		vectors = instance["vectors"]
		scalars = instance["scalars"]
		for channel, name in ((0, "CarPaint01"), (1, "CarPaint02")):
			tint = np.array(vectors[name][:3], dtype=np.float32)
			mask = masks[..., channel:channel + 1]
			colour = colour * (1.0 - mask) + base * tint * mask
		edge_colour = np.array(vectors["Metal Edges Colour"][:3], dtype=np.float32)
		edge_mask = np.clip(edges * scalars["Metal Edges Amount"] * 0.1, 0.0, 1.0)
		colour = colour * (1.0 - edge_mask) + edge_colour * edge_mask
	occlusion_amount = instance["scalars"].get("AO Dirt Amount", 0.5)
	colour = colour * (1.0 - occlusion_amount + occlusion_amount * occlusion)
	normal = load(source, f"{stem}_Norm", size)
	gloss = np.clip((1.0 - roughness) * (0.55 + 0.45 * metallic) * GLOSS_SCALE, 0.0, 1.0)[..., 0]
	colour, normal, gloss = weather(source, material, size, colour, normal, gloss, instance)
	return linear_to_srgb(colour), np.clip(normal, 0.0, 1.0), np.clip(gloss, 0.0, 1.0)


def glass(source, instance):
	dirt = load(source, "T_ClassicCar_F1_Glass_DirtMask_Grey", GLASS_SIZE)[..., 0]
	tint = linear_to_srgb(np.array(instance["vectors"]["Glass Tint"][:3], dtype=np.float32))
	opacity = instance["scalars"]["Glass Opacity"]
	colour = np.empty((GLASS_SIZE, GLASS_SIZE, 4), dtype=np.float32)
	colour[..., :3] = tint * 0.6 + 0.25
	colour[..., 3] = opacity + (1.0 - opacity) * 0.5 * dirt
	return colour


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--output", required=True)
	args = parser.parse_args()
	source = Path(args.source)
	output = Path(args.output)
	output.mkdir(parents=True, exist_ok=True)
	instances = {name: json.loads((source / f"MI_ClassicCar_FormulaOne01_{name}.json").read_text(encoding="utf-8"))
		for name in ("Body", "Interior", "Wheels", "Glass")}
	manifest = []
	for livery, overrides in LIVERIES.items():
		prefix = f"formula_{livery}_" if livery else "formula_"
		weathered = bool(overrides.get("scalars")) or bool(overrides.get("materials"))
		for name, (stem, size, paint) in MATERIALS.items():
			touched = livery == "" or weathered or paint
			if not touched:
				continue
			diffuse, normal, gloss = bake(source, stem, size, paint, instances[name.capitalize()], name, overrides)
			diffuse_name = f"{prefix}{name}_d.png"
			normal_name = f"{prefix}{name}_n.png"
			save(diffuse, output / diffuse_name)
			manifest.append(f"{diffuse_name}|DXT1|diffuse")
			#a clean recolour keeps the base normal and gloss, weathering changes both
			if livery == "" or weathered:
				normal_image = Image.fromarray((normal * 255.0 + 0.5).astype(np.uint8))
				normal_image.putalpha(Image.fromarray((gloss * 255.0 + 0.5).astype(np.uint8)))
				normal_image.save(output / normal_name, optimize=True)
				manifest.append(f"{normal_name}|DXT5|normal")
			if livery == "":
				hulk_name = f"formula_{name}_hulk_d.png"
				wreck_diffuse(Image.open(output / diffuse_name).convert("RGB")).save(output / hulk_name, optimize=True)
				manifest.append(f"{hulk_name}|DXT1|diffuse")
			print(f"{livery or 'blue'} {name}: {size}x{size} from {stem}")
	save(glass(source, instances["Glass"]), output / "formula_glass_d.png")
	manifest.append("formula_glass_d.png|DXT5|diffuse")
	(output / "manifest.txt").write_text("\n".join(manifest) + "\n", encoding="utf-8")


if __name__ == "__main__":
	main()
