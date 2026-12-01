import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageEnhance, ImageFilter, ImageOps


BASE_SIZE = 1024
RED_BOXES = (
	(228, 146, 285, 184),
	(382, 343, 438, 371),
	(190, 437, 278, 474),
	(325, 438, 458, 478),
	(475, 518, 570, 602),
	(105, 685, 245, 775),
	(105, 820, 245, 930),
	(630, 740, 695, 810),
	(715, 342, 775, 430),
	(938, 835, 1012, 947),
)
OTHER_BOXES = (
	((770, 378, 842, 410), "dark"),
	((760, 482, 855, 535), "tan"),
	((718, 616, 770, 672), "grey"),
)
ROUGHNESS_BOXES = (
	(270, 337, 458, 377),
	(748, 372, 867, 412),
	(710, 398, 765, 488),
)


def selector(name, pixels):
	r, g, b = pixels[..., 0], pixels[..., 1], pixels[..., 2]
	if name == "red":
		return (r > 55) & (r > g * 1.24) & (r > b * 1.14)
	if name == "dark":
		return pixels.mean(axis=2) < 82
	if name == "tan":
		return (r > 55) & (r > g * 0.88) & (g > b * 1.02) & (r < 205)
	if name == "grey":
		return (pixels.max(axis=2) - pixels.min(axis=2) < 90) \
			& (pixels.mean(axis=2) > 30) & (pixels.mean(axis=2) < 205)
	if name == "normal":
		return (b > 120) & (abs(r - 128) < 95) & (abs(g - 128) < 95)
	return np.ones(pixels.shape[:2], dtype=bool)


def scaled_box(box, width, height):
	return tuple(int(round(value * (width if index % 2 == 0 else height) / BASE_SIZE))
		for index, value in enumerate(box))


def plane_fill(output, original, box, kind, rng, margin=22, feather=3):
	height, width = original.shape[:2]
	x0, y0, x1, y1 = scaled_box(box, width, height)
	margin = max(2, int(round(margin * width / BASE_SIZE)))
	feather = max(1, int(round(feather * width / BASE_SIZE)))
	sx0, sy0 = max(0, x0 - margin), max(0, y0 - margin)
	sx1, sy1 = min(width, x1 + margin), min(height, y1 + margin)
	ring = original[sy0:sy1, sx0:sx1]
	yy, xx = np.mgrid[sy0:sy1, sx0:sx1]
	keep = selector(kind, ring)
	keep &= ~((xx >= x0) & (xx < x1) & (yy >= y0) & (yy < y1))
	if np.count_nonzero(keep) < 48:
		raise RuntimeError(f"not enough {kind} donor pixels around {box}")
	matrix = np.column_stack((np.ones(np.count_nonzero(keep)),
		xx[keep] - x0, yy[keep] - y0))
	values = ring[keep]
	coefficients = np.linalg.lstsq(matrix, values, rcond=None)[0]
	target_y, target_x = np.mgrid[y0:y1, x0:x1]
	target = np.column_stack((np.ones(target_x.size),
		(target_x - x0).ravel(), (target_y - y0).ravel()))
	patch = (target @ coefficients).reshape((y1 - y0, x1 - x0, 3))
	residual = values - matrix @ coefficients
	sigma = np.minimum(residual.std(axis=0), np.array((7.0, 7.0, 7.0)))
	patch += rng.normal(0, sigma, patch.shape)
	mask = Image.new("L", (x1 - x0, y1 - y0), 0)
	ImageDraw.Draw(mask).rectangle((feather, feather,
		mask.width - feather - 1, mask.height - feather - 1), fill=255)
	mask = np.asarray(mask.filter(ImageFilter.GaussianBlur(feather)), dtype=np.float32)[..., None] / 255
	output[y0:y1, x0:x1] = output[y0:y1, x0:x1] * (1 - mask) \
		+ np.clip(patch, 0, 255) * mask
	return x0, y0, x1, y1


def clean_map(image, boxes, default_kind, seed):
	original = np.asarray(image.convert("RGB"), dtype=np.float32)
	output = original.copy()
	mask = Image.new("L", image.size, 0)
	rng = np.random.default_rng(seed)
	for entry in boxes:
		box, kind = entry if isinstance(entry[0], tuple) else (entry, default_kind)
		actual = plane_fill(output, original, box, kind, rng)
		ImageDraw.Draw(mask).rectangle(actual, fill=255)
	return Image.fromarray(np.uint8(np.clip(output, 0, 255))), mask


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--output", required=True)
	parser.add_argument("--grubby-reference")
	args = parser.parse_args()
	source = Path(args.source)
	output = Path(args.output)
	output.mkdir(parents=True, exist_ok=True)
	albedo = Image.open(source / "HovMat_albedo.jpeg").convert("RGB")
	if albedo.size != (4096, 4096):
		raise RuntimeError(f"albedo is {albedo.size}, expected 4096x4096")
	cleaned, branding_mask = clean_map(albedo,
		tuple((box, "red") for box in RED_BOXES) + OTHER_BOXES, "red", 0x484F5642)
	normal_source = Image.open(source / "HovMat_normal.png").convert("RGB")
	normal_clean, _ = clean_map(normal_source,
		tuple((box, "normal") for box in RED_BOXES)
		+ tuple((box, "normal") for box, _ in OTHER_BOXES), "normal", 0x4E4F524D)
	rough_source = Image.open(source / "HovMat_roughness.jpeg").convert("RGB")
	rough_clean, _ = clean_map(rough_source,
		tuple((box, "all") for box in RED_BOXES)
		+ tuple((box, "all") for box, _ in OTHER_BOXES)
		+ tuple((box, "all") for box in ROUGHNESS_BOXES), "all", 0x524F5547)
	ao = Image.open(source / "HovMat_AO.jpeg").convert("L")
	emissive = Image.open(source / "HovMat_emissive.jpeg").convert("RGB")
	size = (2048, 2048)
	cleaned = cleaned.resize(size, Image.Resampling.LANCZOS)
	ao = ao.resize(size, Image.Resampling.LANCZOS)
	shaded = ImageChops.multiply(cleaned, Image.merge("RGB", (ao, ao, ao)))
	diffuse = Image.blend(cleaned, shaded, 0.28)
	emissive = emissive.resize(size, Image.Resampling.LANCZOS)
	diffuse = ImageChops.screen(diffuse,
		ImageEnhance.Brightness(emissive).enhance(0.32))
	if args.grubby_reference:
		grubby = Image.open(args.grubby_reference).convert("RGB")
		if grubby.width != grubby.height or grubby.width < 1024:
			raise RuntimeError(f"grubby reference is {grubby.size}, expected a square atlas")
		diffuse = grubby.resize(size, Image.Resampling.LANCZOS)
	normal_clean = normal_clean.resize(size, Image.Resampling.LANCZOS)
	r, g, b = normal_clean.split()
	normal = Image.merge("RGB", (r, ImageOps.invert(g), b))
	roughness = rough_clean.convert("L").resize(size, Image.Resampling.LANCZOS)
	gloss = ImageEnhance.Contrast(ImageOps.invert(roughness)).enhance(0.90)
	normal.putalpha(gloss)
	diffuse.save(output / "hoverbike_d.png", optimize=True)
	normal.save(output / "hoverbike_n.png", optimize=True)
	branding_mask.resize(size, Image.Resampling.NEAREST).save(
		output / "hoverbike_branding_mask.png", optimize=True)


if __name__ == "__main__":
	main()
