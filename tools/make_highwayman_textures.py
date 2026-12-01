import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageEnhance, ImageOps

from highwayman_data import (
	ATLAS_LAYOUTS,
	ATLAS_PADDING,
	ATLAS_SIZE,
	GLASS_MATERIAL,
	atlas_box,
	material_class,
)


"""Highwayman atlases from the Collada source's PBR sets.

The source sheets go in as painted, bullet holes included, with the roughness
inverted into the normal alpha as gloss. The chrome sets are the exception: the
source leaves them flat white, so they become a dark reflective grey lit by the
environment map. Every atlas also carries a mask sheet standing in for the source
metalness: the reflection lands where the source says a surface is metal and
smooth, chrome strongest, the body moderately, seats and tyres not at all."""


CHROME_BASE = 0.1
GLASS_MASK = 0.7


def environment_mask(roughness, metallic):
	#the cube map term for a surface the source calls this metallic and this rough
	return np.clip(0.9 * (1.0 - roughness) * (0.6 + 0.4 * metallic) * (0.2 + 0.8 * metallic), 0.0, 1.0)


def srgb_to_linear(value):
	return np.where(value <= 0.04045, value / 12.92, ((value + 0.055) / 1.055) ** 2.4)


def linear_to_srgb(value):
	value = np.clip(value, 0.0, 1.0)
	return np.where(value <= 0.0031308, value * 12.92, 1.055 * value ** (1 / 2.4) - 0.055)


def to_image(array, mode="RGB"):
	return Image.fromarray((np.clip(array, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8), mode)


def chrome(albedo, roughness, metallic):
	#a dark grey keeping the source shading as relief, the mask puts the reflection where
	#the source is smooth metal
	luminance = albedo.mean(axis=2)
	relief = np.clip(luminance / max(luminance[luminance > 0.03].mean(), 0.05), 0.85, 1.1)
	colour = np.full_like(albedo, CHROME_BASE) * relief[..., None]
	gloss = np.clip((1.0 - roughness) * 0.95, 0.3, 1.0)
	return to_image(linear_to_srgb(colour)), to_image(gloss, "L"), to_image(environment_mask(roughness, metallic), "L")


def padded_tile(image, size):
	width, height = size
	inner = image.resize((width - ATLAS_PADDING * 2, height - ATLAS_PADDING * 2), Image.Resampling.LANCZOS)
	tile = Image.new(image.mode, size)
	tile.paste(inner, (ATLAS_PADDING, ATLAS_PADDING))
	tile.paste(inner.crop((0, 0, 1, inner.height)).resize((ATLAS_PADDING, inner.height)), (0, ATLAS_PADDING))
	tile.paste(inner.crop((inner.width - 1, 0, inner.width, inner.height)).resize((ATLAS_PADDING, inner.height)),
		(width - ATLAS_PADDING, ATLAS_PADDING))
	tile.paste(inner.crop((0, 0, inner.width, 1)).resize((inner.width, ATLAS_PADDING)), (ATLAS_PADDING, 0))
	tile.paste(inner.crop((0, inner.height - 1, inner.width, inner.height)).resize((inner.width, ATLAS_PADDING)),
		(ATLAS_PADDING, height - ATLAS_PADDING))
	for destination, source in (
		((0, 0), (0, 0, 1, 1)),
		((width - ATLAS_PADDING, 0), (inner.width - 1, 0, inner.width, 1)),
		((0, height - ATLAS_PADDING), (0, inner.height - 1, 1, inner.height)),
		((width - ATLAS_PADDING, height - ATLAS_PADDING),
			(inner.width - 1, inner.height - 1, inner.width, inner.height)),
	):
		tile.paste(inner.crop(source).resize((ATLAS_PADDING, ATLAS_PADDING)), destination)
	return tile


def hulk_image(image):
	rgb = image.convert("RGB")
	grey = ImageOps.grayscale(rgb).convert("RGB")
	grey = ImageEnhance.Brightness(grey).enhance(0.48)
	rust = Image.new("RGB", grey.size, (65, 41, 28))
	result = Image.blend(grey, rust, 0.20)
	result.putalpha(image.getchannel("A"))
	return result


def bake_material(source, material):
	albedo = Image.open(source / f"{material}_albedo.jpeg").convert("RGB")
	roughness = Image.open(source / f"{material}_roughness.jpeg").convert("L").resize(albedo.size)
	metallic_path = source / f"{material}_metallic.jpeg"
	metallic = (Image.open(metallic_path).convert("L").resize(albedo.size) if metallic_path.is_file()
		else Image.new("L", albedo.size, 0))
	kind = material_class(material)
	if kind == "chrome":
		diffuse, gloss, mask = chrome(*(np.asarray(sheet).astype(np.float32) / 255.0 for sheet in (albedo, roughness, metallic)))
	elif kind == "glass":
		diffuse = albedo.copy()
		gloss = ImageChops.invert(roughness)
		mask = Image.new("L", albedo.size, round(GLASS_MASK * 255))
	else:
		diffuse = albedo.copy()
		gloss = ImageChops.invert(roughness)
		mask = to_image(environment_mask(*(np.asarray(sheet).astype(np.float32) / 255.0 for sheet in (roughness, metallic))), "L")
	alpha = (Image.open(source / f"{material}_opacity.jpeg").convert("L").resize(albedo.size)
		if material == GLASS_MATERIAL else Image.new("L", albedo.size, 255))
	diffuse.putalpha(alpha)
	normal = Image.open(source / f"{material}_normal.jpeg").convert("RGB").resize(albedo.size)
	r, g, b = normal.split()
	normal = Image.merge("RGB", (r, ImageOps.invert(g), b))
	normal.putalpha(gloss)
	return diffuse, normal, mask


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--output", required=True)
	args = parser.parse_args()
	source = Path(args.source)
	output = Path(args.output)
	output.mkdir(parents=True, exist_ok=True)
	for atlas, materials in enumerate(ATLAS_LAYOUTS):
		diffuse_atlas = Image.new("RGBA", (ATLAS_SIZE, ATLAS_SIZE), (0, 0, 0, 255))
		normal_atlas = Image.new("RGBA", (ATLAS_SIZE, ATLAS_SIZE), (128, 128, 255, 0))
		mask_atlas = Image.new("L", (ATLAS_SIZE, ATLAS_SIZE), 0)
		for material in materials:
			diffuse, normal, mask = bake_material(source, material)
			material_atlas, left, top, width, height = atlas_box(material)
			if material_atlas != atlas:
				raise RuntimeError(f"{material} atlas mismatch")
			diffuse_atlas.paste(padded_tile(diffuse, (width, height)), (left, top))
			normal_atlas.paste(padded_tile(normal, (width, height)), (left, top))
			mask_atlas.paste(padded_tile(mask, (width, height)), (left, top))
			print(f"atlas {atlas}: {material} as {material_class(material)}")
		suffix = "" if atlas == 0 else f"_{atlas}"
		diffuse_atlas.save(output / f"highwayman{suffix}_d.png", optimize=True)
		normal_atlas.save(output / f"highwayman{suffix}_n.png", optimize=True)
		mask_atlas.save(output / f"highwayman{suffix}_m.png", optimize=True)
		hulk_image(diffuse_atlas).save(output / f"highwayman{suffix}_hulk_d.png", optimize=True)


if __name__ == "__main__":
	main()
