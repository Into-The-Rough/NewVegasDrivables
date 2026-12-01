"""Paint the crash damage out of the alien craft sheets and rebuild their lighting maps.

usage: python3 tools/make_alien_craft_textures.py [--out assets/work/alien_craft/bake]
then:  tools/compile_texture_manifest.sh assets/work/alien_craft/bake

the gash and the crumpled blotch on DLC05UFOcrashA get a membrane fill from their
border colour plus the grain of an intact panel. masks are in 2048 diffuse pixels.
the hull sheet keeps its 2048 texels with a local contrast lift, the 1024 detail sheet
(pod, cockpit, machinery) goes through Real-ESRGAN to 2048. both get normal maps at
their diffuse size: the vanilla 512 map carries the panel relief, the diffuse's own
grain and rivets add the fine relief, the specular alpha follows the metal's brightness.
"""
import argparse
import os
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets/work/alien_craft/source"
ESRGAN = Path(os.environ.get("REALESRGAN", "/mnt/d/plugins/_tools/realesrgan/realesrgan-ncnn-vulkan.exe"))
DETAIL_STRENGTH = 0.18
RELIEF_STRENGTH = 1.0
RELIEF_SMOOTH = 2.5
SPEC_FLOOR, SPEC_GAIN = 0.12, 0.75
ENV_GAIN = 1.4
SHARPEN = (2, 70)
HULL_SCALE = 2
GRAIN_GAIN = 1.1
MICRO_GRAIN = 0.035
GASH = ((495, 1450), (540, 1395), (600, 1345), (640, 1290), (650, 1230), (680, 1170),
	(730, 1120), (790, 1075), (850, 1040), (920, 1020), (975, 1015), (985, 1045),
	(960, 1100), (940, 1160), (930, 1220), (905, 1260), (845, 1290), (800, 1325),
	(770, 1370), (740, 1410), (690, 1445), (640, 1470), (570, 1490), (510, 1490))
BLOTCH = (978, 1102, 82, 86)
#featureless stretches of the same panel, x y size, the fill's grain is drawn from them
GRAIN_SOURCES = ((980, 1340, 120), (560, 920, 100), (1160, 1000, 100))
GRAIN_TILE = 32
FEATHER = 6


def mask(size, scale):
	image = Image.new("L", (size, size), 0)
	draw = ImageDraw.Draw(image)
	draw.polygon([(x * scale, y * scale) for x, y in GASH], fill=255)
	cx, cy, rx, ry = BLOTCH
	draw.ellipse([(cx - rx) * scale, (cy - ry) * scale, (cx + rx) * scale, (cy + ry) * scale], fill=255)
	return image


def membrane(pixels, hole, iterations):
	"""fill the hole by repeated neighbour averaging, the border stays fixed"""
	out = pixels.copy()
	out[hole] = pixels[~hole].mean(axis=0)
	for _ in range(iterations):
		avg = (np.roll(out, 1, 0) + np.roll(out, -1, 0) + np.roll(out, 1, 1) + np.roll(out, -1, 1)) / 4
		out[hole] = avg[hole]
	return out


def bounded(image, hole, pad):
	ys, xs = np.nonzero(hole)
	return (max(xs.min() - pad, 0), max(ys.min() - pad, 0),
		min(xs.max() + pad + 1, image.shape[1]), min(ys.max() + pad + 1, image.shape[0]))


def repair_diffuse(path):
	image = np.asarray(Image.open(path).convert("RGB")).astype(np.float32)
	hard = np.asarray(mask(image.shape[0], 1)) > 0
	x0, y0, x1, y1 = bounded(image, hard, 40)
	region = image[y0:y1, x0:x1]
	hole = hard[y0:y1, x0:x1]
	#coarse to fine keeps the membrane solve short on a 500 pixel hole
	small = Image.fromarray(region.astype(np.uint8)).resize(((x1 - x0) // 4, (y1 - y0) // 4), Image.BILINEAR)
	small_hole = np.asarray(Image.fromarray(hole.astype(np.uint8) * 255).resize(small.size, Image.NEAREST)) > 0
	coarse = membrane(np.asarray(small).astype(np.float32), small_hole, 600)
	base = np.asarray(Image.fromarray(np.clip(coarse, 0, 255).astype(np.uint8)).resize(
		(x1 - x0, y1 - y0), Image.BILINEAR)).astype(np.float32)
	base = membrane(np.where(hole[..., None], base, region), hole, 60)
	grain = []
	for gx, gy, size in GRAIN_SOURCES:
		patch = image[gy:gy + size, gx:gx + size]
		blur = np.asarray(Image.fromarray(patch.astype(np.uint8)).filter(ImageFilter.GaussianBlur(6))).astype(np.float32)
		grain.append(patch - blur)
	rng = np.random.default_rng(5)
	donor = np.zeros_like(region)
	for ty in range(0, y1 - y0, GRAIN_TILE):
		for tx in range(0, x1 - x0, GRAIN_TILE):
			src = grain[rng.integers(len(grain))]
			oy = rng.integers(src.shape[0] - GRAIN_TILE)
			ox = rng.integers(src.shape[1] - GRAIN_TILE)
			tile = np.rot90(src[oy:oy + GRAIN_TILE, ox:ox + GRAIN_TILE], rng.integers(4))
			h, w = min(GRAIN_TILE, y1 - y0 - ty), min(GRAIN_TILE, x1 - x0 - tx)
			donor[ty:ty + h, tx:tx + w] = tile[:h, :w]
	filled = base + donor
	soft = np.asarray(Image.fromarray(hole.astype(np.uint8) * 255).filter(
		ImageFilter.GaussianBlur(FEATHER))).astype(np.float32)[..., None] / 255.0
	soft = np.maximum(soft, hole[..., None].astype(np.float32))
	image[y0:y1, x0:x1] = region * (1 - soft) + filled * soft
	return Image.fromarray(np.clip(image, 0, 255).astype(np.uint8), "RGB")


def repair_normal(path):
	source = Image.open(path).convert("RGBA")
	pixels = np.asarray(source).astype(np.float32)
	scale = pixels.shape[0] / 2048.0
	hard = np.asarray(mask(pixels.shape[0], scale).filter(ImageFilter.MaxFilter(3))) > 0
	x0, y0, x1, y1 = bounded(pixels, hard, 12)
	region = pixels[y0:y1, x0:x1]
	hole = hard[y0:y1, x0:x1]
	filled = membrane(region, hole, 400)
	#renormalise the tangent-space vector, the specular alpha stays the membrane value
	n = filled[..., :3] / 127.5 - 1.0
	n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-6)
	filled[..., :3] = (n + 1.0) * 127.5
	pixels[y0:y1, x0:x1] = np.where(hole[..., None], filled, region)
	return Image.fromarray(np.clip(pixels, 0, 255).astype(np.uint8), "RGBA")


def wslpath(path):
	return subprocess.run(["wslpath", "-w", str(path)], capture_output=True, text=True, check=True).stdout.strip()


def esrgan(image, scale=2):
	"""Real-ESRGAN x4plus on the gpu through the ncnn vulkan build, then resampled down to the
	scale wanted: the tool's own -s 2 hands back a crop of the x4 result, not a resize"""
	with tempfile.TemporaryDirectory(dir=ROOT / "assets/work/alien_craft") as tmp:
		src, dst = Path(tmp) / "in.png", Path(tmp) / "out.png"
		image.convert("RGB").save(src)
		subprocess.run([str(ESRGAN), "-i", wslpath(src), "-o", wslpath(dst), "-n", "realesrgan-x4plus", "-s", "4"],
			check=True, capture_output=True)
		big = Image.open(dst).convert("RGB")
		return big.resize((image.width * scale, image.height * scale), Image.Resampling.LANCZOS)


def upscale_keep_grain(image, scale, seed):
	"""Real-ESRGAN for the edges and shapes, with the sheet's own fine grain laid back over it:
	the model smooths grime into blobs, so the high band of a plain resample is added back, plus
	a touch of per-texel micro grain so the new texels are not just interpolation"""
	big = esrgan(image, scale)
	plain = image.convert("RGB").resize(big.size, Image.Resampling.LANCZOS)
	grain = (np.asarray(plain, dtype=np.float32)
		- np.asarray(plain.filter(ImageFilter.GaussianBlur(1.6)), dtype=np.float32))
	rng = np.random.default_rng(seed)
	micro = rng.normal(0.0, 1.0, (big.height, big.width, 1)).astype(np.float32)
	out = np.asarray(big, dtype=np.float32) + GRAIN_GAIN * grain + MICRO_GRAIN * 255.0 * micro
	return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGB")


def lift_contrast(image):
	"""unsharp mask on the colour, grain and panel lines read again after the engine's filtering"""
	radius, percent = SHARPEN
	return image.filter(ImageFilter.UnsharpMask(radius=radius, percent=percent, threshold=2))


def normal_from(diffuse, vanilla_normal):
	"""tangent normal at the diffuse size: the vanilla relief resampled up, the diffuse's own
	luminance as fine height on top, specular alpha from the vanilla alpha and the metal brightness"""
	size = diffuse.size
	grey = diffuse.convert("L")
	lum = np.asarray(grey, dtype=np.float32) / 255.0
	#rivets and seams, not the grain: a band between a light and a wide blur
	fine = (np.asarray(grey.filter(ImageFilter.GaussianBlur(1.2)), dtype=np.float32)
		- np.asarray(grey.filter(ImageFilter.GaussianBlur(6)), dtype=np.float32)) / 255.0
	dx = np.roll(fine, -1, axis=1) - np.roll(fine, 1, axis=1)
	dy = np.roll(fine, -1, axis=0) - np.roll(fine, 1, axis=0)
	#the 512 map's pixel stairs would read as a grid once resampled, so it is softened at full size
	van = vanilla_normal.convert("RGBA").resize(size, Image.Resampling.BICUBIC).filter(ImageFilter.GaussianBlur(RELIEF_SMOOTH * size[0] / 2048.0))
	van = np.asarray(van, dtype=np.float32)
	n = van[..., :3] / 127.5 - 1.0
	n[..., 0] = n[..., 0] * RELIEF_STRENGTH - dx * DETAIL_STRENGTH * 8.0
	n[..., 1] = n[..., 1] * RELIEF_STRENGTH - dy * DETAIL_STRENGTH * 8.0
	n[..., 2] = np.maximum(n[..., 2], 0.2)
	n /= np.linalg.norm(n, axis=2, keepdims=True)
	spec = np.clip(SPEC_FLOOR + SPEC_GAIN * (0.5 * van[..., 3] / 255.0 + 0.5 * lum), 0, 1)
	out = np.concatenate([(n + 1.0) * 127.5, spec[..., None] * 255.0], axis=2)
	return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGBA")


def env_mask(vanilla_mask, size):
	m = np.asarray(vanilla_mask.convert("L").resize(size, Image.Resampling.BICUBIC), dtype=np.float32)
	return Image.fromarray(np.clip(m * ENV_GAIN, 0, 255).astype(np.uint8), "L").convert("RGB")


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--out", type=Path, default=ROOT / "assets/work/alien_craft/bake")
	parser.add_argument("--no-esrgan", action="store_true", help="bicubic for the detail sheet")
	args = parser.parse_args()
	args.out.mkdir(parents=True, exist_ok=True)
	hull = repair_diffuse(SOURCE / "DLC05UFOcrashA.dds")
	if HULL_SCALE > 1 and not args.no_esrgan and ESRGAN.exists():
		hull = upscale_keep_grain(hull, HULL_SCALE, 0x48554C4C)
	hull = lift_contrast(hull)
	hull.save(args.out / "alien_craft_a.png", optimize=True)
	normal_from(hull, repair_normal(SOURCE / "UFOcrashA_n.dds")).save(args.out / "alien_craft_a_n.png", optimize=True)
	env_mask(Image.open(SOURCE / "UFOcrashA_m.dds"), (hull.width // 2, hull.height // 2)).save(args.out / "alien_craft_a_m.png", optimize=True)
	detail = Image.open(SOURCE / "DLC05UFOcrashB.dds")
	if args.no_esrgan or not ESRGAN.exists():
		detail = detail.convert("RGB").resize((detail.width * 2, detail.height * 2), Image.Resampling.BICUBIC)
	else:
		detail = upscale_keep_grain(detail, 2, 0x44455441)
	detail = lift_contrast(detail)
	detail.save(args.out / "alien_craft_b.png", optimize=True)
	normal_from(detail, Image.open(SOURCE / "UFOcrashB_n.dds")).save(args.out / "alien_craft_b_n.png", optimize=True)
	(args.out / "manifest.txt").write_text(
		"alien_craft_a.png|BC1_UNORM|color\nalien_craft_a_n.png|BC3_UNORM|normal\nalien_craft_a_m.png|BC1_UNORM|color\n"
		"alien_craft_b.png|BC1_UNORM|color\nalien_craft_b_n.png|BC3_UNORM|normal\n")
	print("wrote", args.out, "detail", detail.size)


if __name__ == "__main__":
	main()
