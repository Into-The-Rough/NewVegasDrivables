"""Paint the retro-military hang glider's olive canvas sail, riveted steel, hardware, streamer and faction liveries.

usage: python3 tools/make_hang_glider_textures.py --output assets/work/hang_glider/textures_png
then:  bash tools/compile_texture_manifest.sh assets/work/hang_glider/textures_png

the sail sheet is a planar top-down map: u runs starboard (0) to port (1) across the 640-unit span,
v runs nose (0) to trailing tips (1). vanilla tarp creases and refugee-tent stains give the surplus
duck real weave and weathering; riveted steel and hardware sheets stay crisp with dedicated specular
masks in each normal map's alpha channel.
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

SEED = 4409
BSA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Textures.bsa")
TARP = "textures\\architecture\\wasteland\\ghtarp.dds"
STAINS = "textures\\architecture\\bittersprings\\nv_bs-refugee-tent02.dds"
REFERENCES = Path(__file__).resolve().parents[1] / "assets/source/parachute-liveries/references"

#rib u positions matching build_hang_glider.py (half-span 320, ribs at y = 0, +-54, +-114, +-178, +-246, +-316)
RIB_US = tuple(0.5 + y / 640.0 for y in (-316, -246, -178, -114, -54, 0, 54, 114, 178, 246, 316))

OLIVE_A = np.array([70, 74, 52], float)
OLIVE_B = np.array([80, 82, 58], float)
PATCH_KHAKI = np.array([108, 100, 74], float)
STRIPE_RUST = np.array([138, 66, 38], float)
STRIPE_CREAM = np.array([178, 168, 138], float)
THREAD = (126, 120, 96)

SURPLUS = dict(
	bolts=(OLIVE_A, OLIVE_B),
	replaced=PATCH_KHAKI,
	stripe=(STRIPE_RUST, STRIPE_CREAM),
	hem=np.array([48, 50, 38], float),
	thread=THREAD,
	stencil=True,
	insignia=None,
)

FACTIONS = {
	"ncr": dict(
		bolts=(np.array([128, 112, 82], float), np.array([114, 100, 74], float)),
		replaced=OLIVE_A,
		stripe=(np.array([118, 42, 30], float), np.array([172, 158, 124], float)),
		hem=np.array([68, 58, 42], float),
		thread=(148, 136, 104),
		stencil=False,
		insignia="ncr",
	),
	"legion": dict(
		bolts=(np.array([114, 30, 24], float), np.array([98, 26, 22], float)),
		replaced=np.array([82, 28, 24], float),
		stripe=(np.array([176, 128, 38], float), np.array([42, 20, 18], float)),
		hem=np.array([56, 20, 18], float),
		thread=(176, 144, 88),
		stencil=False,
		insignia="legion",
	),
	"brotherhood": dict(
		bolts=(np.array([58, 60, 62], float), np.array([49, 51, 54], float)),
		replaced=np.array([72, 74, 74], float),
		stripe=(np.array([116, 28, 22], float), np.array([164, 162, 154], float)),
		hem=np.array([34, 36, 38], float),
		thread=(118, 118, 116),
		stencil=False,
		insignia="brotherhood",
	),
}


def noise(shape, scale, rng):
	small = rng.random((max(2, shape[0] // scale), max(2, shape[1] // scale)))
	return np.asarray(Image.fromarray((small * 255).astype(np.uint8)).resize(shape[::-1], Image.BICUBIC), float) / 255


def blur(lum, radius):
	return np.asarray(Image.fromarray(np.clip(lum * 255, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(radius)), float) / 255


def relative(lum, fine, coarse):
	return blur(lum, fine) / np.maximum(blur(lum, coarse), 0.05)


def mirrored(index, size):
	index = index % (2 * size)
	return np.where(index < size, index, 2 * size - 1 - index)


def crop(src, h, w, rng, scale):
	sh, sw = max(2, int(h * scale[0])), max(2, int(w * scale[1]))
	ys = mirrored(int(rng.integers(0, max(1, src.shape[0] - sh + 1) if sh <= src.shape[0] else src.shape[0])) + np.arange(sh), src.shape[0])
	xs = mirrored(int(rng.integers(0, max(1, src.shape[1] - sw + 1) if sw <= src.shape[1] else src.shape[1])) + np.arange(sw), src.shape[1])
	part = src[np.ix_(ys, xs)]
	if rng.random() < 0.5: part = part[::-1]
	if rng.random() < 0.5: part = part[:, ::-1]
	return np.asarray(Image.fromarray((np.clip(part, 0, 4) * 60).astype(np.uint8)).resize((w, h), Image.BICUBIC), float) / 60


class Cloth:
	def __init__(self, rng):
		reader = BSAReader(str(BSA))
		self.tarp = np.clip(relative(self._vanilla(reader, TARP)[16:-16, 16:-16], 0.6, 18), 0.55, 1.5)
		self.stains = np.clip(relative(self._vanilla(reader, STAINS)[256:500], 5, 70), 0.6, 1.25)
		self.rng = rng

	@staticmethod
	def _vanilla(reader, path):
		return np.asarray(Image.open(io.BytesIO(reader.extract(path))).convert("L"), float) / 255

	def detail(self, h, w, scale=(0.6, 0.6), tarp=0.82, stains=0.35):
		d = 1 + (crop(self.tarp, h, w, self.rng, scale) - 1) * tarp
		return d * (1 + (crop(self.stains, h, w, self.rng, (scale[0] * 0.8, scale[1] * 0.8)) - 1) * stains)


def stitches(draw, a, b, gap=5, colour=THREAD):
	(x0, y0), (x1, y1) = a, b
	n = max(1, int(math.hypot(x1 - x0, y1 - y0) / gap))
	for i in range(0, n, 2):
		t0, t1 = i / n, min(1, (i + 1) / n)
		draw.line([(x0 + (x1 - x0) * t0, y0 + (y1 - y0) * t0), (x0 + (x1 - x0) * t1, y0 + (y1 - y0) * t1)], fill=colour, width=1)


def insignia(faction):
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


def load_font(size):
	for path in ("/mnt/c/Windows/Fonts/consolab.ttf", "/mnt/c/Windows/Fonts/arialbd.ttf"):
		if Path(path).exists():
			return ImageFont.truetype(path, size)
	return ImageFont.load_default()


def sail_normal_from(img, height_extra, strength=3.4):
	lum = np.asarray(img.convert("L").filter(ImageFilter.GaussianBlur(0.8)), float) / 255
	h = lum + height_extra
	gy, gx = np.gradient(h)
	n = np.dstack((-gx * strength, gy * strength, np.ones_like(h)))
	n /= np.linalg.norm(n, axis=2, keepdims=True)
	rgb = ((n * 0.5 + 0.5) * 255).astype(np.uint8)
	#heavy matte military duck, slight sheen only along worn seams
	alpha = np.clip(20 + height_extra * 30, 14, 42).astype(np.uint8)
	return Image.fromarray(np.dstack((rgb, alpha)), "RGBA")


def paint_sail(size, rng, cloth, scheme=SURPLUS):
	w, h = size
	bolt_a, bolt_b = scheme["bolts"]
	img = np.zeros((h, w, 3), float)
	height_extra = np.zeros((h, w), float)

	#panel-by-panel canvas between chordwise ribs so each bay has its own cloth grain and slight dye shift
	edges = [0] + [int(round(u * w)) for u in RIB_US] + [w]
	edges = sorted(set(edges))
	for i in range(len(edges) - 1):
		x0, x1 = edges[i], edges[i + 1]
		if x1 <= x0:
			continue
		bolt = bolt_a if i % 2 == 0 else bolt_b
		tone = bolt * (1 + rng.normal(0, 0.032))
		detail = cloth.detail(h, x1 - x0, scale=(0.45, 0.55), tarp=0.85, stains=0.38)
		img[:, x0:x1] = tone * detail[:, :, None]

	#subtle woven duck crosshatch and broad sun-fading/weathering
	yy, xx = np.mgrid[0:h, 0:w]
	weave = (np.sin(xx * math.pi / 1.5) * np.sin(yy * math.pi / 1.5)) * 0.035
	img *= (1.0 + weave)[:, :, None]
	broad = noise((h, w), 64, rng)
	img *= (0.90 + 0.16 * broad)[:, :, None]

	#subtle sun bleach toward the nose/crown and wind-streaked grime running aft along v
	vv = (yy + 0.5) / h
	lum = img @ np.array([0.299, 0.587, 0.114])
	bleach = np.clip((0.55 - vv) / 0.55, 0, 1)[:, :, None] * 0.16
	img = img * (1 - bleach) + (lum[:, :, None] * 1.10) * bleach

	streak = blur(noise((h, w), 3, rng), 1.0)
	streak = np.asarray(Image.fromarray((streak * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur((0.7, 45))), float) / 255
	img *= (1.0 - 0.14 * np.clip(streak - 0.48, 0, 1) * 2.0)[:, :, None]

	#weathered painted identification bands near the outer wing panels (symmetrical left/right)
	band_a, band_b = scheme["stripe"]
	chip_noise = blur(noise((h, w), 6, rng), 0.8)
	fine_chip = noise((h, w), 2, rng)
	paint_wear = np.clip((chip_noise * 0.65 + fine_chip * 0.35 - 0.22) / 0.30, 0, 1)
	for side in (-1, 1):
		for u_lo, u_hi, col in ((0.305, 0.342, band_a), (0.346, 0.358, band_b)):
			ua = 0.5 + side * u_lo
			ub = 0.5 + side * u_hi
			x0, x1 = int(round(min(ua, ub) * w)), int(round(max(ua, ub) * w))
			reg = img[:, x0:x1]
			rlum = (reg @ np.array([0.299, 0.587, 0.114])) / 85.0
			painted = col * np.clip(rlum, 0.65, 1.35)[:, :, None]
			mask = (0.76 * paint_wear[:, x0:x1])[:, :, None]
			img[:, x0:x1] = reg * (1 - mask) + painted * mask

	#horizontal spanwise felled seams (canvas panels sewn together in 3 chordwise tiers)
	for v_seam in (0.36, 0.66):
		ys = int(round(v_seam * h))
		img[ys - 5:ys + 5] *= 0.82
		img[ys + 5:ys + 10] *= 0.92
		height_extra[ys - 3:ys + 3] += 0.25

	#darkened chafing & oil shadows right under every bolted steel chordwise rib
	for u_rib in RIB_US:
		xr = int(round(u_rib * w))
		lo, hi = max(0, xr - 14), min(w, xr + 15)
		dist = np.abs(np.arange(lo, hi) - xr) / 14.0
		shade = 0.72 + 0.28 * np.clip(dist, 0, 1) ** 1.4
		img[:, lo:hi] *= shade[None, :, None]
		height_extra[:, max(0, xr - 5):min(w, xr + 6)] -= 0.18

	#reinforced dark trailing-edge hem tape along the lower v edge and leading edge strip
	hem_h = int(h * 0.05)
	img[-hem_h:] = img[-hem_h:] * 0.52 + scheme["hem"] * 0.48
	height_extra[-hem_h:] += 0.14

	out = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
	draw = ImageDraw.Draw(out)

	#hand-stitched canvas repair patches scattered across the wing bays
	for _ in range(9):
		bay = int(rng.integers(1, len(edges) - 2))
		bx0, bx1 = edges[bay], edges[bay + 1]
		if bx1 - bx0 < 70:
			continue
		pw = int(rng.uniform(0.24, 0.46) * (bx1 - bx0))
		ph = int(pw * rng.uniform(0.75, 1.25))
		cx = rng.uniform(bx0 + pw * 0.6, bx1 - pw * 0.6)
		cy = rng.uniform(h * 0.24, h * 0.78)
		tilt = rng.uniform(-0.07, 0.07)
		corners = []
		for dx, dy in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
			px, py = dx * pw * 0.5 * rng.uniform(0.92, 1.08), dy * ph * 0.5 * rng.uniform(0.92, 1.08)
			corners.append((cx + px * math.cos(tilt) - py * math.sin(tilt), cy + px * math.sin(tilt) + py * math.cos(tilt)))
		mask = Image.new("L", (w, h), 0)
		ImageDraw.Draw(mask).polygon(corners, fill=255)
		pcol = scheme["replaced"] if rng.random() < 0.65 else bolt_b
		patch = pcol * cloth.detail(h, w, (0.45, 0.55), tarp=0.75, stains=0.3)[:, :, None]
		out.paste(Image.fromarray(np.clip(patch, 0, 255).astype(np.uint8)), (0, 0), mask)
		hem = mask.filter(ImageFilter.MaxFilter(5))
		edge = Image.fromarray((np.asarray(hem, float) - np.asarray(mask, float)).clip(0, 255).astype(np.uint8))
		out.paste((36, 34, 26), (0, 0), edge.point(lambda a: int(a * 0.55)))
		height_extra += (np.asarray(mask, float) / 255.0) * 0.16
		for k in range(4):
			a, b = corners[k], corners[(k + 1) % 4]
			inset = [(p[0] + (cx - p[0]) * 0.1, p[1] + (cy - p[1]) * 0.1) for p in (a, b)]
			stitches(draw, inset[0], inset[1], 5, scheme["thread"])

	#double stitch rows along horizontal felled seams
	for v_seam in (0.36, 0.66):
		ys = int(round(v_seam * h))
		stitches(draw, (0, ys - 4), (w, ys - 4), 7, scheme["thread"])
		stitches(draw, (3, ys + 4), (w, ys + 4), 7, scheme["thread"])

	#subtle quartermaster stencil markings centered in the inner-mid bay (y=54..114 -> u_off=0.131)
	if scheme["stencil"]:
		font = load_font(h // 34)
		for side, code in ((-1, "USAF-HG 04"), (1, "NO STEP")):
			cx = int(round((0.5 + side * 0.131) * w))
			cy = int(round(0.46 * h))
			stamp = Image.new("L", (220, 64), 0)
			sd = ImageDraw.Draw(stamp)
			box = sd.textbbox((0, 0), code, font=font)
			sd.text(((stamp.width - (box[2] - box[0])) // 2, 14), code, fill=255, font=font)
			chip = (blur(rng.random((stamp.height, stamp.width)), 1.0) > 0.36).astype(float)
			mask = Image.fromarray((np.asarray(stamp) * chip * 0.52).astype(np.uint8))
			out.paste((196, 190, 160), (cx - stamp.width // 2, cy - stamp.height // 2), mask)

	#faction roundels / emblems centered cleanly inside the wide mid bay (y=114..178 -> u_off=0.228, v=0.56)
	if scheme["insignia"]:
		colour, alpha = insignia(scheme["insignia"])
		max_pw = int(w * 0.088)
		max_ph = int(h * 0.22)
		scale_f = min(max_pw / max(alpha.shape[1], 1), max_ph / max(alpha.shape[0], 1))
		pw = max(16, int(round(alpha.shape[1] * scale_f)))
		ph = max(16, int(round(alpha.shape[0] * scale_f)))
		scaled_alpha = np.asarray(Image.fromarray((alpha * 255).astype(np.uint8)).resize((pw, ph), Image.LANCZOS), float) / 255
		premult = Image.fromarray((colour * alpha[:, :, None] * 255).astype(np.uint8)).resize((pw, ph), Image.LANCZOS)
		scaled = np.asarray(premult, float) / 255 / np.maximum(scaled_alpha[:, :, None], 1e-3)
		arr = np.asarray(out, float)
		for side in (-1, 1):
			cx = int(round((0.5 + side * 0.228) * w))
			cy = int(round(0.56 * h))
			x0, y0 = cx - pw // 2, cy - ph // 2
			region = arr[y0:y0 + ph, x0:x0 + pw]
			rlum = region @ np.array([0.299, 0.587, 0.114])
			lo, hi = np.percentile(rlum, (2, 98))
			wear = 0.48 + 0.52 * np.clip((rlum - lo) / max(hi - lo, 1), 0, 1)
			paint = np.clip(scaled, 0, 1) * 255
			paint = paint * 0.84 + (paint @ np.array([0.299, 0.587, 0.114]))[:, :, None] * 0.16
			paint = paint * 0.90 + region * 0.10
			a = np.clip(scaled_alpha, 0, 1)[:, :, None]
			region[:] = region * (1 - a) + paint * wear[:, :, None] * a
		out = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8))

	return out, sail_normal_from(out, height_extra)


def paint_riveted_steel(size, rng):
	"""1024x1024 weathered riveted aircraft/industrial steel for leading edge, bolted ribs and A-frame."""
	w, h = size
	base = np.array([106, 108, 104], float)
	n_coarse = noise((h, w), 48, rng)
	n_mid = noise((h, w), 14, rng)
	n_fine = noise((h, w), 3, rng)
	#brushed longitudinal rolling streaks along u
	brush = np.asarray(Image.fromarray((noise((h, w), 2, rng) * 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur((22, 0.8))), float) / 255
	metal = base * (0.76 + 0.24 * n_coarse + 0.12 * (n_mid - 0.5) + 0.10 * (brush - 0.5))[:, :, None]

	#subtle oxidation / rust blooms and oil grime in recessed corners
	rust_mask = np.clip((noise((h, w), 28, rng) * 0.65 + n_mid * 0.35 - 0.56) / 0.26, 0, 1) ** 1.6
	rust_col = np.array([104, 60, 34], float)
	metal = metal * (1 - 0.65 * rust_mask[:, :, None]) + rust_col * (0.65 * rust_mask[:, :, None])

	#height field for panel seams, rivets, and scratches
	height = (n_mid - 0.5) * 0.12 + (brush - 0.5) * 0.08 + (n_fine - 0.5) * 0.06
	spec = np.full((h, w), 165.0, float) - rust_mask * 95.0

	#sheet-metal lap seams across v (every 256 px) and staggered vertical joins
	for y in range(0, h, 256):
		lo, hi = max(0, y - 3), min(h, y + 4)
		metal[lo:hi] *= 0.58
		height[lo:hi] -= 0.45
		spec[lo:hi] *= 0.45
		if y + 5 < h:
			metal[y + 4:y + 7] *= 1.12
			height[y + 4:y + 7] += 0.18

	for row in range(4):
		y0, y1 = row * 256, (row + 1) * 256
		x_join = (row * 384 + 192) % w
		metal[y0:y1, max(0, x_join - 2):min(w, x_join + 3)] *= 0.62
		height[y0:y1, max(0, x_join - 2):min(w, x_join + 3)] -= 0.38

	#crisp rows of raised steel dome rivets flanking every panel seam (visible on leading edge and ribs)
	yy, xx = np.mgrid[0:h, 0:w]
	rivet_r = 5.5
	for row_y in (18, 238, 274, 494, 530, 750, 786, 1006):
		for rx in range(16, w, 32):
			d2 = (xx - rx) ** 2 + (yy - row_y) ** 2
			inside = d2 <= rivet_r ** 2
			ring = (d2 > rivet_r ** 2) & (d2 <= (rivet_r + 2.4) ** 2)
			dome = np.sqrt(np.maximum(0.0, 1.0 - d2 / (rivet_r ** 2)))
			metal[ring] *= 0.66
			metal[inside] = metal[inside] * 0.45 + np.array([154, 156, 152]) * (0.45 + 0.20 * dome[inside])[:, None]
			height[inside] += dome[inside] * 0.95
			spec[inside] = np.clip(spec[inside] + 55.0 * dome[inside], 0, 235)

	#fine metallic scuffs and scratches
	scuff = Image.new("L", (w, h), 0)
	sd = ImageDraw.Draw(scuff)
	for _ in range(110):
		x0, y0 = rng.uniform(0, w), rng.uniform(0, h)
		ang = rng.uniform(-0.35, 0.35)
		ln = rng.uniform(18, 95)
		sd.line([(x0, y0), (x0 + math.cos(ang) * ln, y0 + math.sin(ang) * ln)], fill=int(rng.integers(90, 210)), width=1)
	scuff_arr = np.asarray(scuff, float) / 255.0
	metal = metal * (1 - 0.35 * scuff_arr[:, :, None]) + np.array([175, 178, 174]) * (0.35 * scuff_arr[:, :, None])
	height -= scuff_arr * 0.14
	spec = np.clip(spec + scuff_arr * 45.0, 40, 240)

	diff = Image.fromarray(np.clip(metal, 0, 255).astype(np.uint8))
	gy, gx = np.gradient(height)
	n = np.dstack((-gx * 4.5, gy * 4.5, np.ones_like(height)))
	n /= np.linalg.norm(n, axis=2, keepdims=True)
	rgb = ((n * 0.5 + 0.5) * 255).astype(np.uint8)
	norm = Image.fromarray(np.dstack((rgb, np.clip(spec, 30, 240).astype(np.uint8))), "RGBA")
	return diff, norm


def paint_hardware(size, rng):
	"""512x512 atlas: top-left grip tape, top-right braided steel cable, bottom-left rubber tire, bottom-right harness leather."""
	w, h = size
	hw, hh = w // 2, h // 2
	diff = np.zeros((h, w, 3), float)
	height = np.zeros((h, w), float)
	spec = np.full((h, w), 36.0, float)

	yy, xx = np.mgrid[0:hh, 0:hw]

	#quadrant 0 (u < 0.5, v < 0.5): wrapped diagonal dark canvas/rubber control-bar grip tape
	stripe = ((xx + yy * 2) % 24) / 24.0
	wrap_rib = np.sin(stripe * math.pi)
	grain = noise((hh, hw), 2, rng)
	diff[:hh, :hw] = np.array([34, 34, 32], float) * (0.78 + 0.30 * wrap_rib + 0.14 * (grain - 0.5))[:, :, None]
	height[:hh, :hw] = wrap_rib * 0.55 + grain * 0.15
	spec[:hh, :hw] = 28 + 14 * wrap_rib

	#quadrant 1 (u >= 0.5, v < 0.5): braided galvanized steel rigging cable
	strand = 0.5 + 0.5 * np.sin((xx * 0.45 + yy * 0.9) * math.pi / 4.0)
	diff[:hh, hw:] = np.array([124, 126, 124], float) * (0.72 + 0.42 * strand)[:, :, None]
	height[:hh, hw:] = strand * 0.65
	spec[:hh, hw:] = 140 + 70 * strand

	#quadrant 2 (u < 0.5, v >= 0.5): scuffed vulcanized rubber caster wheel tire with tread ribs
	tread = 0.5 + 0.5 * np.sin(yy * math.pi / 7.0) * np.cos(xx * math.pi / 11.0)
	dust = noise((hh, hw), 12, rng)
	diff[hh:, :hw] = np.array([38, 37, 35], float) * (0.75 + 0.25 * tread)[:, :, None] + np.array([46, 40, 30]) * (0.28 * dust[:, :, None])
	height[hh:, :hw] = tread * 0.5 + dust * 0.1
	spec[hh:, :hw] = 22 + 12 * (1 - dust)

	#quadrant 3 (u >= 0.5, v >= 0.5): worn surplus olive-brown leather/webbing harness sling
	twill = 0.88 + 0.12 * (((xx + yy) // 2) % 2)
	wear = noise((hh, hw), 16, rng)
	diff[hh:, hw:] = np.array([76, 62, 44], float) * twill[:, :, None] * (0.82 + 0.30 * wear)[:, :, None]
	height[hh:, hw:] = (twill - 0.88) * 2.0 + (wear - 0.5) * 0.2
	spec[hh:, hw:] = 42 + 24 * wear

	img = Image.fromarray(np.clip(diff, 0, 255).astype(np.uint8))
	gy, gx = np.gradient(height)
	n = np.dstack((-gx * 4.0, gy * 4.0, np.ones_like(height)))
	n /= np.linalg.norm(n, axis=2, keepdims=True)
	rgb = ((n * 0.5 + 0.5) * 255).astype(np.uint8)
	norm = Image.fromarray(np.dstack((rgb, np.clip(spec, 16, 225).astype(np.uint8))), "RGBA")
	return img, norm


def paint_streamer(size, rng, cloth):
	w, h = size
	col = np.array([196, 86, 36], float)
	img = np.ones((h, w, 3), float) * col
	img *= cloth.detail(h, w, (0.35, 0.35), tarp=0.55, stains=0.25)[:, :, None]
	#dark weathered tail tip
	fade = np.linspace(1.0, 0.72, h)[:, None, None]
	img *= fade
	diff = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
	lum = np.asarray(diff.convert("L").filter(ImageFilter.GaussianBlur(0.8)), float) / 255
	gy, gx = np.gradient(lum)
	n = np.dstack((-gx * 2.5, gy * 2.5, np.ones_like(lum)))
	n /= np.linalg.norm(n, axis=2, keepdims=True)
	rgb = ((n * 0.5 + 0.5) * 255).astype(np.uint8)
	norm = Image.fromarray(np.dstack((rgb, np.full((h, w), 22, np.uint8))), "RGBA")
	return diff, norm


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--output", type=Path, default=Path("assets/work/hang_glider/textures_png"))
	args = parser.parse_args()
	args.output.mkdir(parents=True, exist_ok=True)
	rng = np.random.default_rng(SEED)
	cloth = Cloth(rng)

	manifest = []

	def emit(name, diff, norm):
		diff.save(args.output / f"{name}.png")
		norm.save(args.output / f"{name}_n.png")
		manifest.append(f"{name}.png|DXT1|diffuse")
		manifest.append(f"{name}_n.png|DXT5|normal")

	sail_d, sail_n = paint_sail((2048, 1024), rng, cloth, SURPLUS)
	emit("hang_glider_sail", sail_d, sail_n)

	for faction, scheme in FACTIONS.items():
		frng = np.random.default_rng(SEED + sum(ord(c) for c in faction))
		fcloth = Cloth(frng)
		fd, fn = paint_sail((2048, 1024), frng, fcloth, scheme)
		emit(f"hang_glider_sail_{faction}", fd, fn)

	steel_d, steel_n = paint_riveted_steel((1024, 1024), rng)
	emit("hang_glider_steel", steel_d, steel_n)

	hw_d, hw_n = paint_hardware((512, 512), rng)
	emit("hang_glider_hardware", hw_d, hw_n)

	st_d, st_n = paint_streamer((64, 512), rng, cloth)
	emit("hang_glider_streamer", st_d, st_n)

	(args.output / "manifest.txt").write_text("\n".join(manifest) + "\n")
	print(f"wrote {len(manifest)} hang glider PNGs + manifest to {args.output}")


if __name__ == "__main__":
	main()
