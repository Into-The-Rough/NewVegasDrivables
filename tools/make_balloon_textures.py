"""Paint the balloon's plain surplus canvas livery and convert the basket's source sheets.

usage: python3 tools/make_balloon_textures.py --source assets/work/balloon/source --output assets/work/balloon/textures_png

the envelope sheet is laid out for the UVs build_balloon.py writes: u runs once round the
envelope starting on a gore seam (14 gores, so a seam every 1/14), v runs from the mouth
(0) to the crown (1). no insignia, just olive and khaki duck with repairs, soot and grime.
"""
import argparse
import io
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsa_archive import BSAReader

GORES = 14
SEED = 3117


def noise(shape, scale, rng):
	small = rng.random((max(2, shape[0] // scale), max(2, shape[1] // scale)))
	return np.asarray(Image.fromarray((small * 255).astype(np.uint8)).resize(shape[::-1], Image.BICUBIC), float) / 255


def weave(shape, rng):
	h, w = shape
	y, x = np.mgrid[0:h, 0:w]
	warp = 0.5 + 0.5 * np.sin(x * math.pi / 1.5)
	weft = 0.5 + 0.5 * np.sin(y * math.pi / 1.5)
	return (warp * weft - 0.25) * 0.08 + (rng.random(shape) - 0.5) * 0.06


#the vanilla tarp and refugee tent lend the canvas real creases and stains, the colour is ours
BSA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Textures.bsa")
TARP = "textures\\architecture\\wasteland\\ghtarp.dds"
STAINS = "textures\\architecture\\bittersprings\\nv_bs-refugee-tent02.dds"
#two surplus bolts of faded olive drab, a khaki for replaced panels, all kept off lime
OLIVE = np.array([84, 85, 63], float)
FADED = np.array([103, 99, 75], float)
KHAKI = np.array([124, 112, 86], float)
WEBBING = np.array([76, 73, 56], float)
THREAD = (128, 122, 96)
BANDS = 7
#build_report.json: crown_z - mouth_z, and the gore midline radius round the equator
ENVELOPE_HEIGHT = 1170.7
EQUATOR_RADIUS = 645.0
REFERENCES = Path(__file__).resolve().parents[1] / "assets/source/parachute-liveries/references"
SURPLUS = dict(bolts=(OLIVE, FADED), replaced=KHAKI, webbing=WEBBING, thread=THREAD, tape_thread=(96, 92, 70),
	band=None, stencil=True, insignia=None)
#faction bolts follow the faction parachutes, the insignia are the supplied references
FACTIONS = {
	"ncr": dict(bolts=(np.array([138, 122, 91], float), np.array([121, 107, 80], float)), replaced=OLIVE,
		webbing=np.array([72, 62, 46], float), thread=(150, 138, 104), tape_thread=(108, 98, 74),
		band=None, stencil=False, insignia=("ncr", 340.0)),
	"legion": dict(bolts=(np.array([120, 33, 27], float), np.array([104, 29, 24], float)), replaced=np.array([90, 33, 27], float),
		webbing=np.array([146, 106, 38], float), thread=(176, 146, 92), tape_thread=(170, 132, 66),
		band=None, stencil=False, insignia=("legion", 420.0)),
	"brotherhood": dict(bolts=(np.array([62, 62, 60], float), np.array([54, 55, 55], float)), replaced=np.array([76, 76, 72], float),
		webbing=np.array([38, 38, 38], float), thread=(120, 120, 116), tape_thread=(84, 84, 82),
		band=(1, np.array([112, 27, 22], float)), stencil=False, insignia=("brotherhood", 480.0)),
}


def vanilla(reader, path):
	return np.asarray(Image.open(io.BytesIO(reader.extract(path))).convert("L"), float) / 255


def blur(lum, radius):
	return np.asarray(Image.fromarray(np.clip(lum * 255, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(radius)), float) / 255


def relative(lum, fine, coarse):
	return blur(lum, fine) / np.maximum(blur(lum, coarse), 0.05)


def mirrored(index, size):
	index = index % (2 * size)
	return np.where(index < size, index, 2 * size - 1 - index)


def crop(src, h, w, rng, scale):
	"""a wrapped crop of src resampled to h x w, flipped at random so panels never repeat"""
	sh, sw = max(2, int(h * scale[0])), max(2, int(w * scale[1]))
	#a crop that fits stays inside the sheet, only a larger one mirrors
	ys = mirrored(int(rng.integers(0, max(1, src.shape[0] - sh + 1) if sh <= src.shape[0] else src.shape[0])) + np.arange(sh), src.shape[0])
	xs = mirrored(int(rng.integers(0, max(1, src.shape[1] - sw + 1) if sw <= src.shape[1] else src.shape[1])) + np.arange(sw), src.shape[1])
	part = src[np.ix_(ys, xs)]
	if rng.random() < 0.5: part = part[::-1]
	if rng.random() < 0.5: part = part[:, ::-1]
	return np.asarray(Image.fromarray((np.clip(part, 0, 4) * 60).astype(np.uint8)).resize((w, h), Image.BICUBIC), float) / 60


class Cloth:
	def __init__(self, rng):
		reader = BSAReader(str(BSA))
		#the tarp sheet is framed by its hem, the tent sheet folded across its middle
		self.tarp = np.clip(relative(vanilla(reader, TARP)[16:-16, 16:-16], 0.6, 18), 0.55, 1.5)
		self.stains = np.clip(relative(vanilla(reader, STAINS)[256:500], 5, 70), 0.6, 1.25)
		self.rng = rng

	def detail(self, h, w, scale=(0.6, 0.6), tarp=0.85, stains=0.35):
		d = 1 + (crop(self.tarp, h, w, self.rng, scale) - 1) * tarp
		return d * (1 + (crop(self.stains, h, w, self.rng, (scale[0] * 0.8, scale[1] * 0.8)) - 1) * stains)


def stitches(draw, a, b, gap=5, colour=THREAD):
	(x0, y0), (x1, y1) = a, b
	n = max(1, int(math.hypot(x1 - x0, y1 - y0) / gap))
	for i in range(0, n, 2):
		t0, t1 = i / n, min(1, (i + 1) / n)
		draw.line([(x0 + (x1 - x0) * t0, y0 + (y1 - y0) * t0), (x0 + (x1 - x0) * t1, y0 + (y1 - y0) * t1)], fill=colour, width=1)


def insignia(faction):
	"""the supplied insignia with its matte removed, the recovery compose_parachute_insignia.sh uses"""
	if faction == "ncr":
		rgb = np.asarray(Image.open(REFERENCES / "ncr.png").convert("RGB"), float)[:226, :580] / 255
		alpha = np.clip((1 - rgb.min(axis=2)) / 0.6, 0, 1)
		colour = np.where(alpha[:, :, None] > 0, (rgb - 1 + alpha[:, :, None]) / np.maximum(alpha[:, :, None], 1e-6), 0)
	elif faction == "legion":
		rgb = np.asarray(Image.open(REFERENCES / "legion.png").convert("RGB"), float) / 255
		alpha = np.clip((rgb[:, :, 1] * 255 - 9) / 153, 0, 1)
		colour = np.ones_like(rgb) * np.array([0xE3, 0xA2, 0x07]) / 255
	else:
		alpha = 1 - np.asarray(Image.open(REFERENCES / "brotherhood.jpg").convert("L"), float) / 255
		colour = np.ones(alpha.shape + (3,)) * np.array([0xD8, 0xD5, 0xC8]) / 255
	ys, xs = np.nonzero(alpha > 0.004)
	box = (slice(ys.min(), ys.max() + 1), slice(xs.min(), xs.max() + 1))
	return np.clip(colour[box], 0, 1), alpha[box]


def paint_insignia(out, faction, height, gores, centre=0.45):
	"""insignia painted over the gores at the envelope's own texel density, worn by the cloth under it"""
	w, h = out.size
	colour, alpha = insignia(faction)
	per_u, per_v = w / (2 * math.pi * EQUATOR_RADIUS), h / ENVELOPE_HEIGHT
	ph = int(round(height * per_v))
	pw = int(round(height * alpha.shape[1] / alpha.shape[0] * per_u))
	scaled_alpha = np.asarray(Image.fromarray((alpha * 255).astype(np.uint8)).resize((pw, ph), Image.LANCZOS), float) / 255
	premultiplied = Image.fromarray((colour * alpha[:, :, None] * 255).astype(np.uint8)).resize((pw, ph), Image.LANCZOS)
	scaled = np.asarray(premultiplied, float) / 255 / np.maximum(scaled_alpha[:, :, None], 1e-3)
	arr = np.asarray(out, float)
	for g in gores:
		x0 = int(round((g + 0.5) * w / GORES - pw / 2))
		y0 = int(round(centre * h - ph / 2))
		region = arr[y0:y0 + ph, x0:x0 + pw]
		lum = region @ np.array([0.299, 0.587, 0.114])
		lo, hi = np.percentile(lum, (2, 98))
		wear = 0.42 + 0.58 * np.clip((lum - lo) / max(hi - lo, 1), 0, 1)
		#sun and weather take the paint's colour, never its outline
		paint = np.clip(scaled, 0, 1) * 255
		paint = paint * 0.8 + (paint @ np.array([0.299, 0.587, 0.114]))[:, :, None] * 0.2
		paint = paint * 0.88 + region * 0.12
		a = np.clip(scaled_alpha, 0, 1)[:, :, None]
		region[:] = region * (1 - a) + paint * wear[:, :, None] * a
	return Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))


def envelope(size, rng, cloth, scheme=SURPLUS):
	w, h = size
	bolt_a, bolt_b = scheme["bolts"]
	gw, bh = w / GORES, h / BANDS
	#gores span about a texel per unit round the equator and 1.75 texels per unit up the envelope
	aspect = (0.45, 0.78)
	img = np.zeros((h, w, 3))
	replaced = {(int(rng.integers(0, GORES)), int(rng.integers(1, BANDS - 1))) for _ in range(5)}
	for g in range(GORES):
		for b in range(BANDS):
			x0, x1, y0, y1 = int(g * gw), int((g + 1) * gw), int(b * bh), int((b + 1) * bh)
			colour = scheme["replaced"] if (g, b) in replaced else (bolt_a if g % 2 == 0 else bolt_b)
			if scheme["band"] and b == scheme["band"][0]:
				colour = scheme["band"][1]
			colour = colour * (1 + rng.normal(0, 0.03))
			img[y0:y1, x0:x1] = colour * cloth.detail(y1 - y0, x1 - x0, aspect)[:, :, None]
	vv = 1 - (np.arange(h) + 0.5)[:, None] / h
	#the crown is bleached by sun, the mouth blackened by the burner
	lum = img @ np.array([0.299, 0.587, 0.114])
	bleach = np.clip((vv - 0.55) / 0.45, 0, 1)[:, :, None] * 0.35
	img = img * (1 - bleach) + (lum[:, :, None] * 1.12) * bleach
	img *= (0.93 + 0.12 * vv)[:, :, None]
	big = noise((h, w), 96, rng)
	img *= (0.92 + 0.1 * big)[:, :, None]
	soot = np.clip((0.15 - vv) / 0.15, 0, 1) ** 1.4 * (0.75 + 0.5 * noise((h, w), 24, rng))
	img = img * (1 - 0.7 * soot[:, :, None]) + np.array([28, 25, 21]) * 0.7 * soot[:, :, None]
	#rain and grime run down from every seam
	streak = blur(noise((h, w), 3, rng), 1)
	streak = np.asarray(Image.fromarray((streak * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur((0.6, 60))), float) / 255
	img *= (1 - 0.14 * np.clip(streak - 0.5, 0, 1) * 2)[:, :, None]
	out = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
	draw = ImageDraw.Draw(out)
	#repairs: slightly skewed patches of the other bolt, hand stitched with a grimy hem
	for _ in range(14):
		g = int(rng.integers(0, GORES))
		pw = int(rng.uniform(0.12, 0.32) * gw)
		ph = int(pw * rng.uniform(0.9, 1.6) * 1.7)
		cx = (g + rng.uniform(0.25, 0.75)) * gw
		cy = h * rng.uniform(0.18, 0.8)
		tilt = rng.uniform(-0.06, 0.06)
		corners = []
		for dx, dy in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
			px, py = dx * pw / 2 * rng.uniform(0.9, 1.1), dy * ph / 2 * rng.uniform(0.9, 1.1)
			corners.append((cx + px * math.cos(tilt) - py * math.sin(tilt), cy + px * math.sin(tilt) + py * math.cos(tilt)))
		mask = Image.new("L", (w, h), 0)
		ImageDraw.Draw(mask).polygon(corners, fill=255)
		bolt = bolt_b if g % 2 == 0 else bolt_a
		if rng.random() < 0.3: bolt = scheme["replaced"]
		patch = bolt * cloth.detail(h, w, aspect, tarp=0.7)[:, :, None] * (np.asarray(out, float).mean() / 95)
		out.paste(Image.fromarray(np.clip(patch, 0, 255).astype(np.uint8)), (0, 0), mask)
		hem = mask.filter(ImageFilter.MaxFilter(5))
		edge = Image.fromarray((np.asarray(hem, float) - np.asarray(mask, float)).clip(0, 255).astype(np.uint8))
		out.paste((54, 50, 38), (0, 0), edge.point(lambda a: a * 0.55))
		for i in range(4):
			a, b = corners[i], corners[(i + 1) % 4]
			inset = [(p[0] + (cx - p[0]) * 0.08, p[1] + (cy - p[1]) * 0.08) for p in (a, b)]
			stitches(draw, inset[0], inset[1], 4, scheme["thread"])
	#felled horizontal seams, two rows of stitching
	for k in range(1, BANDS):
		y = int(k * bh)
		seam = np.asarray(out, float)
		seam[y - 4:y + 4] *= 0.8
		seam[y + 4:y + 9] *= 0.92
		out = Image.fromarray(np.clip(seam, 0, 255).astype(np.uint8))
		draw = ImageDraw.Draw(out)
		stitches(draw, (0, y - 3), (w, y - 3), 6, scheme["thread"])
		stitches(draw, (3, y + 3), (w, y + 3), 6, scheme["thread"])
	#webbing load tapes over every gore seam, the weave shows as fine diagonals
	tape = max(6, int(w / 300))
	arr = np.asarray(out, float)
	yy, xx = np.mgrid[0:h, 0:2 * tape + 1]
	weave = 0.88 + 0.12 * (((xx + yy) // 2) % 2)
	for g in range(GORES + 1):
		x = int(g * gw)
		lo, hi = max(0, x - tape), min(w, x + tape + 1)
		web = scheme["webbing"] * cloth.detail(h, 2 * tape + 1, (0.3, 0.3), tarp=0.5, stains=0.4)[:, :, None] * weave[:, :, None]
		arr[:, lo:hi] = web[:, lo - (x - tape):hi - (x - tape)] * (np.asarray(out, float)[:, lo:hi].mean() / 90)
		if lo > 0: arr[:, lo - 1] *= 0.7
		if hi < w: arr[:, hi] *= 0.7
	out = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))
	draw = ImageDraw.Draw(out)
	for g in range(GORES + 1):
		x = int(g * gw)
		stitches(draw, (x - tape + 2, 0), (x - tape + 2, h), 7, scheme["tape_thread"])
		stitches(draw, (x + tape - 2, 3), (x + tape - 2, h), 7, scheme["tape_thread"])
	if not scheme["stencil"]:
		return out
	#a quartermaster's stencil on two opposite gores, faded and chipped
	try:
		font = ImageFont.truetype("/mnt/c/Windows/Fonts/consolab.ttf", h // 40)
	except OSError:
		font = ImageFont.load_default()
	for g in (3, 10):
		cx = int((g + 0.5) * gw)
		stamp = Image.new("L", (int(gw), h // 7), 0)
		sd = ImageDraw.Draw(stamp)
		for i, line in enumerate(("OBS-31", "LOT 0412")):
			box = sd.textbbox((0, 0), line, font=font)
			sd.text(((stamp.width - (box[2] - box[0])) // 2, i * (h // 34)), line, fill=255, font=font)
		chip = (blur(rng.random((stamp.height, stamp.width)), 1.2) > 0.42).astype(float)
		mask = Image.fromarray((np.asarray(stamp) * chip * 0.42).astype(np.uint8))
		out.paste((178, 172, 146), (cx - stamp.width // 2, int(h * 0.44)), mask)
	return out


def canvas(size, colour, rng, cloth, soot=0.0, scale=(0.6, 0.6)):
	w, h = size
	img = np.ones((h, w, 3)) * np.array(colour, float)
	img *= cloth.detail(h, w, scale)[:, :, None]
	img *= (0.94 + 0.08 * noise((h, w), 16, rng))[:, :, None]
	if soot:
		s = np.linspace(soot, 0, h)[:, None, None]
		img = img * (1 - s) + 26 * s
	return Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))


def plate(size, rng, cloth):
	img = canvas(size, (92, 94, 70), rng, cloth)
	draw = ImageDraw.Draw(img)
	w, h = size
	draw.rectangle([4, 4, w - 5, h - 5], outline=(48, 48, 36), width=3)
	for x, y in ((14, 14), (w - 15, 14), (14, h - 15), (w - 15, h - 15)):
		draw.ellipse([x - 4, y - 4, x + 4, y + 4], fill=(150, 146, 120))
	try:
		font = ImageFont.truetype("/mnt/c/Windows/Fonts/consolab.ttf", 22)
	except OSError:
		font = ImageFont.load_default()
	for i, line in enumerate(("OBSERVATION BALLOON", "TYPE 31  2 PERS", "MAX ENV TEMP 120C", "INSPECTED ____")):
		draw.text((24, 40 + i * 40), line, fill=(214, 208, 176), font=font)
	return img


def normal_from(img, strength):
	lum = np.asarray(img.convert("L").filter(ImageFilter.GaussianBlur(0.8)), float) / 255
	gy, gx = np.gradient(lum)
	n = np.dstack((-gx * strength, gy * strength, np.ones_like(lum)))
	n /= np.linalg.norm(n, axis=2, keepdims=True)
	rgb = ((n * 0.5 + 0.5) * 255).astype(np.uint8)
	#alpha is the specular mask, fabric and wicker stay matte
	alpha = np.full(lum.shape, 24, np.uint8)
	return Image.fromarray(np.dstack((rgb, alpha)), "RGBA")


def flame(size):
	w, h = size
	y, x = np.mgrid[0:h, 0:w]
	u = (x + 0.5) / w * 2 - 1
	t = 1 - (y + 0.5) / h
	#teardrop: widest a fifth of the way up, thin tongue at the top
	width = np.clip(1.0 * np.sin(np.clip(t, 0, 1) ** 0.45 * math.pi) * (1 - t) ** 0.25 + 0.08, 0.02, 1)
	edge = np.clip(1 - np.abs(u) / width, 0, 1)
	core = edge ** 1.6 * np.clip(1.1 - t * 1.3, 0, 1)
	body = edge ** 0.6 * np.clip(1.25 - t, 0, 1)
	blue = np.clip(1 - t / 0.1, 0, 1)
	r = np.clip(255 * (body * 1.15 + core * 0.4) * (1 - blue * 0.75), 0, 255)
	g = np.clip(255 * (body * 0.5 + core * 0.55) * (1 - blue * 0.45), 0, 255)
	b = np.clip(255 * (body * 0.08 + core * 0.3 + blue * edge * 0.9), 0, 255)
	a = np.clip(255 * body * (0.55 + 0.45 * edge) * 1.1, 0, 255)
	return Image.fromarray(np.dstack((r, g, b, a)).astype(np.uint8), "RGBA")


#source sheet -> (output name, size), the basket keeps its own wicker, timber and leather
SOURCE = {
	"Wicker_Mat4.jpg": ("balloon_wicker", (512, 512)),
	"Wood_Bottom_Mat3.jpg": ("balloon_floor", (512, 512)),
	"Railing_Leather_Mat_7.jpg": ("balloon_rail", (256, 256)),
	"light_brown_leatherMat13.jpg": ("balloon_leather", (256, 256)),
	"inst_wood_Mat9.jpg": ("balloon_panel", (256, 256)),
	"AltimeterMaterial10.jpg": ("balloon_altimeter", (256, 256)),
	"Rate_Of_ClimbMat_11.jpg": ("balloon_variometer", (256, 256)),
	"Heat_Gauge_Mat12.jpg": ("balloon_heatgauge", (512, 256)),
	"Burner_Reflect_Mat1.jpg": ("balloon_burner", (256, 256)),
	"SteelCables36_40_41_42.jpg": ("balloon_cable", (256, 256)),
}


#sun-bleached and grimy: desaturation, then a tint and gain
GRADE = {
	"balloon_wicker": (0.55, (0.86, 0.74, 0.56), 0.78),
	"balloon_floor": (0.5, (0.8, 0.7, 0.55), 0.72),
	"balloon_rail": (0.4, (0.85, 0.78, 0.66), 0.8),
	"balloon_leather": (0.4, (0.8, 0.68, 0.52), 0.75),
	"balloon_panel": (0.45, (0.82, 0.72, 0.58), 0.8),
}


def streamer(size, rng, cloth):
	"""a strip torn from an orange signal panel, sun-faded, hemmed dark along both edges"""
	w, h = size
	img = np.asarray(canvas(size, (178, 92, 44), rng, cloth), float)
	vv = (np.arange(h) + 0.5)[:, None] / h
	#the free end has flogged in the wind the longest
	fade = 0.82 + 0.18 * (1 - vv)
	lum = img @ np.array([0.299, 0.587, 0.114])
	img = img * fade[:, :, None] + lum[:, :, None] * (1 - fade[:, :, None]) * 1.05
	hem = max(2, w // 12)
	img[:, :hem] *= 0.62
	img[:, -hem:] *= 0.62
	return Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))


def weathered(img, grey, tint, gain):
	rgb = np.asarray(img, float)
	lum = rgb @ np.array([0.299, 0.587, 0.114])
	rgb = rgb * (1 - grey) + lum[:, :, None] * grey
	rgb = rgb * np.array(tint) * gain
	return Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8))


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--source", type=Path, required=True)
	parser.add_argument("--output", type=Path, required=True)
	args = parser.parse_args()
	rng = np.random.default_rng(SEED)
	out = args.output
	out.mkdir(parents=True, exist_ok=True)
	manifest = []

	def save(img, name, fmt="DXT1", usage="diffuse", relief=None, normal_size=None, relief_from=None):
		img.save(out / f"{name}.png")
		manifest.append(f"{name}.png|{fmt}|{usage}")
		if relief is not None:
			source = relief_from or img
			normal_from(source.resize(normal_size, Image.LANCZOS) if normal_size else source, relief).save(out / f"{name}_n.png")
			manifest.append(f"{name}_n.png|DXT5|normal")

	cloth = Cloth(rng)
	save(envelope((4096, 2048), rng, cloth), "balloon_envelope", relief=3.0, normal_size=(2048, 1024))
	save(canvas((512, 512), (90, 90, 66), rng, cloth), "balloon_vent", relief=3.0)
	save(canvas((512, 512), (46, 43, 36), rng, cloth, soot=0.45), "balloon_mouth", relief=3.0)
	save(canvas((512, 512), (88, 88, 64), rng, cloth), "balloon_tankcover", relief=3.0)
	save(canvas((128, 128), (74, 78, 56), rng, cloth), "balloon_tank", relief=1.5)
	save(canvas((128, 128), (40, 38, 34), rng, cloth), "balloon_rope", relief=1.5)
	save(canvas((64, 64), (156, 126, 66), rng, cloth), "balloon_brass", relief=0.5)
	save(canvas((64, 64), (150, 150, 144), rng, cloth), "balloon_steel", relief=0.5)
	save(plate((512, 256), rng, cloth), "balloon_plate", relief=1.5)
	for src, (name, size) in SOURCE.items():
		img = Image.open(args.source / src).convert("RGB").resize(size, Image.LANCZOS)
		if name in GRADE:
			img = weathered(img, *GRADE[name])
		save(img, name, relief=4.0 if name in ("balloon_wicker", "balloon_floor") else 1.5)
	save(flame((128, 512)), "balloon_flame", fmt="DXT5")
	#each faction draws from its own seed, so the surplus sheets above never change
	for index, (faction, scheme) in enumerate(FACTIONS.items()):
		faction_rng = np.random.default_rng(SEED + 101 * (index + 1))
		fabric = envelope((4096, 2048), faction_rng, Cloth(faction_rng), scheme)
		name, height = scheme["insignia"]
		painted = paint_insignia(fabric, name, height, (3, 10))
		save(painted, f"balloon_envelope_{faction}", relief=3.0, normal_size=(2048, 1024), relief_from=fabric)
		save(canvas((512, 512), scheme["bolts"][0], faction_rng, Cloth(faction_rng)), f"balloon_vent_{faction}", relief=3.0)
	streamer_rng = np.random.default_rng(SEED + 977)
	save(streamer((64, 512), streamer_rng, Cloth(streamer_rng)), "balloon_streamer", relief=1.0)
	(out / "manifest.txt").write_text("\n".join(manifest) + "\n")
	print(f"{len(manifest)} textures -> {out}")


if __name__ == "__main__":
	main()
