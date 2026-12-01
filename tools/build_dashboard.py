"""Builds the vehicle instrument cluster textures from one geometry spec.

Everything is in HUD tile units. The cluster texture is authored 1:1 so the baked
numerals stay in proportion with the game's bitmap fonts. Needles and lamp lenses are
authored at 2x and drawn at half size because rotation resamples them anyway.

	python3 tools/build_dashboard.py
"""

import math
import os
import sys

from PIL import Image, ImageDraw, ImageFont

SS = 4
SPRITE_SS = 1  # image tiles map texels 1:1 into the quad, width/height do not rescale
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEX = os.path.join(ROOT, "mod", "textures", "drivables", "interface", "dashboard")
PREVIEW = os.path.join(ROOT, "assets", "work", "dashboard", "cluster_preview.png")

FONT_BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"

W, H = 300, 178

# a 240 degree sweep keeps the endpoints clear of the readout window
SPEEDO = dict(cx=212, cy=89, r_out=86, r_bez=78, r_face=66,
	d0=240, d1=480,
	tick_r=60, tick_maj=8, tick_min=4.5,
	num_r=44, num_px=13.5,
	rpm_max=8000, rpm_tick_r=77, rpm_band=6.5,
	hub_r=8,
	gear=dict(cx=212, cy=66, w=22, h=24),
	speed=dict(cx=212, cy=130, w=46, h=26),
	legend_y=149)

SPEED_FACES = {
	"mph": dict(maximum=80, tick_step=5, label_step=10, legend="MPH", spacing=2.6),
	"kmh": dict(maximum=130, tick_step=10, label_step=20, legend="KM/H", spacing=1.7),
}

COMBO = dict(cx=52, cy=58, r_out=50, r_bez=45, r_face=45,
	arc_r=34, letter_r=39, letter_px=10, hub_r=7,
	banks=[dict(key="fuel", d0=225, d1=315, lo="E", hi="F"),
	       dict(key="cond", d0=135, d1=45, lo="D", hi="H")])

LAMPS = dict(box=(2, 116, 102, 172), r=13, y=144, xs=[20, 52, 84], name_px=6.8,
	slots=[dict(key="fuel", name="FUEL", lit=(240, 168, 40)),
	       dict(key="eng", name="ENG", lit=(216, 64, 42)),
	       dict(key="boost", name="BOOST", lit=(111, 184, 114))])
BOOST_SPENT = (200, 62, 40)
MSL_READY = (111, 184, 114)

# readout glyphs, sized against the dial numerals rather than against a font slot
GLYPH = dict(cell=(13, 20), cap_px=15.0,
	speed_dx=[-13, 0, 13],
	lit=(240, 186, 96),
	names=list("0123456789") + ["R", "N"] + [("dash", "-"), ("blank", "")])

# Styles vary finish only. Geometry is shared because one prefab XML serves every vehicle,
# so tile positions and sizes can never differ between them.
STYLES = {
	"bakelite": dict(
		BEZ_A=(168, 116, 70), BEZ_B=(32, 19, 11), BEZ_C=(150, 101, 60),
		FACE_A=(211, 186, 125), FACE_B=(156, 128, 70),
		INK=(47, 35, 23), INK_DIM=(109, 90, 52),
		NEEDLE=(125, 32, 21), HUB=(74, 58, 34), BAND=(140, 42, 23),
		CHAN=(138, 108, 60), CHAN_INK=(46, 36, 21), LENS_OFF=(38, 28, 16),
		HI_RING=(196, 150, 104), DK_RING=(26, 15, 8),
		FACE_EDGE=(92, 70, 38), WINDOW=(16, 11, 6), HOUSING=(58, 42, 24)),
	"chrome": dict(
		BEZ_A=(238, 236, 230), BEZ_B=(104, 106, 110), BEZ_C=(202, 204, 207),
		FACE_A=(234, 227, 209), FACE_B=(193, 183, 157),
		INK=(34, 30, 26), INK_DIM=(112, 106, 94),
		NEEDLE=(163, 39, 29), HUB=(78, 76, 72), BAND=(163, 39, 29),
		CHAN=(178, 176, 170), CHAN_INK=(52, 50, 46), LENS_OFF=(46, 44, 40),
		HI_RING=(252, 252, 248), DK_RING=(58, 56, 52),
		FACE_EDGE=(122, 116, 102), WINDOW=(18, 17, 15), HOUSING=(98, 96, 90)),
	"utility": dict(
		BEZ_A=(152, 152, 148), BEZ_B=(42, 42, 40), BEZ_C=(126, 126, 122),
		FACE_A=(38, 39, 41), FACE_B=(16, 17, 19),
		INK=(224, 218, 204), INK_DIM=(128, 124, 114),
		NEEDLE=(224, 122, 38), HUB=(62, 62, 58), BAND=(198, 57, 42),
		CHAN=(38, 39, 41), CHAN_INK=(178, 172, 158), LENS_OFF=(28, 28, 26),
		HI_RING=(198, 198, 194), DK_RING=(20, 20, 18),
		FACE_EDGE=(74, 74, 72), WINDOW=(11, 11, 12), HOUSING=(56, 56, 53)),
}
DEFAULT_STYLE = "bakelite"
STYLED = ("cluster", "needle_speed", "pointer_rpm", "needle_fuel", "needle_cond")


def apply_style(name):
	globals().update(STYLES[name])


apply_style(DEFAULT_STYLE)


def lighten(c, t):
	return tuple(int(v + (255 - v) * t) for v in c[:3])


def font(px):
	return ImageFont.truetype(FONT_BOLD, max(1, int(round(px * SS))))


def pol(cx, cy, r, deg):
	"""deg measured clockwise from twelve o'clock, matching the tile rotation convention."""
	a = math.radians(deg - 90)
	return cx + r * math.cos(a), cy + r * math.sin(a)


def canvas(w, h):
	return Image.new("RGBA", (int(w * SS), int(h * SS)), (0, 0, 0, 0))


def S(v):
	return v * SS


def ellipse(d, cx, cy, r, **kw):
	d.ellipse([S(cx - r), S(cy - r), S(cx + r), S(cy + r)], **kw)


def ring(d, cx, cy, r, colour, width):
	d.ellipse([S(cx - r), S(cy - r), S(cx + r), S(cy + r)], outline=colour, width=max(1, int(S(width))))


def text(d, x, y, s, px, colour, anchor="mm", spacing=0.0):
	f = font(px)
	if spacing <= 0:
		d.text((S(x), S(y)), s, font=f, fill=colour, anchor=anchor)
		return
	gap = S(spacing)
	widths = [d.textlength(c, font=f) for c in s]
	total = sum(widths) + gap * (len(s) - 1)
	cx = S(x) - total / 2.0
	for c, cw in zip(s, widths):
		d.text((cx, S(y)), c, font=f, fill=colour, anchor="l" + anchor[1])
		cx += cw + gap


def grad_disc(r, inner, outer, cx_frac=0.42, cy_frac=0.34):
	"""Radial face gradient, lit slightly off centre so it reads as domed glass."""
	n = int(S(r * 2))
	img = Image.new("RGB", (n, n))
	px = img.load()
	ox, oy = n * cx_frac, n * cy_frac
	far = max(math.hypot(ox, oy), math.hypot(n - ox, oy), math.hypot(ox, n - oy), math.hypot(n - ox, n - oy))
	for y in range(n):
		for x in range(n):
			t = min(1.0, math.hypot(x - ox, y - oy) / far)
			t = t * t * (3 - 2 * t)
			px[x, y] = tuple(int(inner[i] + (outer[i] - inner[i]) * t) for i in range(3))
	return img


def grad_lin(n, a, b, c):
	"""Bakelite ring: light shoulder, dark belly, light again at the far edge."""
	img = Image.new("RGB", (n, n))
	px = img.load()
	for y in range(n):
		for x in range(n):
			t = (x * 0.35 + y) / (n * 1.35)
			if t < 0.42:
				u = t / 0.42
				col = tuple(int(a[i] + (b[i] - a[i]) * u) for i in range(3))
			elif t < 0.72:
				u = (t - 0.42) / 0.30
				col = tuple(int(b[i] + (c[i] - b[i]) * u) for i in range(3))
			else:
				u = (t - 0.72) / 0.28
				col = tuple(int(c[i] + (b[i] - c[i]) * u) for i in range(3))
			px[x, y] = col
	return img


def disc_mask(r):
	n = int(S(r * 2))
	m = Image.new("L", (n, n), 0)
	ImageDraw.Draw(m).ellipse([0, 0, n - 1, n - 1], fill=255)
	return m


def bezel(base, cx, cy, r_out, r_bez):
	n = int(S(r_out * 2))
	base.paste(grad_lin(n, BEZ_A, BEZ_B, BEZ_C), (int(S(cx - r_out)), int(S(cy - r_out))), disc_mask(r_out))
	d = ImageDraw.Draw(base)
	ring(d, cx, cy, r_out - 0.7, HI_RING, 1.4)
	ring(d, cx, cy, r_bez + 1.4, DK_RING, 2.8)


def face(base, cx, cy, r):
	n = int(S(r * 2))
	base.paste(grad_disc(r, FACE_A, FACE_B), (int(S(cx - r)), int(S(cy - r))), disc_mask(r))
	ring(ImageDraw.Draw(base), cx, cy, r - 0.7, FACE_EDGE, 1.4)


def line_at(d, cx, cy, deg, r0, r1, colour, width):
	x0, y0 = pol(cx, cy, r0, deg)
	x1, y1 = pol(cx, cy, r1, deg)
	d.line([S(x0), S(y0), S(x1), S(y1)], fill=colour, width=max(1, int(S(width))))


def arc_band(d, cx, cy, r, d0, d1, colour, width):
	box = [S(cx - r), S(cy - r), S(cx + r), S(cy + r)]
	d.arc(box, d0 - 90, d1 - 90, fill=colour, width=max(1, int(S(width))))


def draw_speedo(base, speed_face):
	s = SPEEDO
	cx, cy = s["cx"], s["cy"]
	bezel(base, cx, cy, s["r_out"], s["r_bez"])
	d = ImageDraw.Draw(base)
	# recessed rev channel between the bezel and the face
	ellipse(d, cx, cy, s["r_bez"], fill=CHAN)
	ring(d, cx, cy, s["r_bez"] - 0.7, DK_RING, 1.4)
	band0 = s["d0"] + (s["rpm_band"] / 8.0) * (s["d1"] - s["d0"])
	arc_band(d, cx, cy, (s["r_bez"] + s["r_face"]) / 2.0, band0, s["d1"], BAND, s["r_bez"] - s["r_face"] - 2)
	for i in range(9):
		a = s["d0"] + (i / 8.0) * (s["d1"] - s["d0"])
		ln = 5.0 if i % 2 == 0 else 3.0
		line_at(d, cx, cy, a, s["rpm_tick_r"], s["rpm_tick_r"] - ln, CHAN_INK, 1.7 if i % 2 == 0 else 1.0)
	face(base, cx, cy, s["r_face"])
	d = ImageDraw.Draw(base)
	v = 0
	while v <= speed_face["maximum"]:
		a = s["d0"] + (v / float(speed_face["maximum"])) * (s["d1"] - s["d0"])
		maj = v % speed_face["label_step"] == 0 or v == speed_face["maximum"]
		line_at(d, cx, cy, a, s["tick_r"], s["tick_r"] - (s["tick_maj"] if maj else s["tick_min"]),
			INK if maj else INK_DIM, 2.4 if maj else 1.3)
		if v % speed_face["label_step"] == 0:
			nx, ny = pol(cx, cy, s["num_r"], a)
			text(d, nx, ny, str(v), s["num_px"], INK)
		v += speed_face["tick_step"]
	text(d, cx, s["legend_y"], speed_face["legend"], 7.4, INK,
		spacing=speed_face["spacing"])
	for w in (s["gear"], s["speed"]):
		d.rounded_rectangle([S(w["cx"] - w["w"] / 2.0), S(w["cy"] - w["h"] / 2.0),
			S(w["cx"] + w["w"] / 2.0), S(w["cy"] + w["h"] / 2.0)],
			radius=S(2), fill=WINDOW, outline=DK_RING, width=max(1, int(S(1))))
	ellipse(d, cx, cy, s["hub_r"], fill=HUB, outline=DK_RING, width=max(1, int(S(1.2))))
	ellipse(d, cx, cy, 3.2, fill=NEEDLE)


def draw_combo(base, fuel=True):
	c = COMBO
	cx, cy = c["cx"], c["cy"]
	bezel(base, cx, cy, c["r_out"], c["r_bez"])
	face(base, cx, cy, c["r_face"])
	d = ImageDraw.Draw(base)
	for b in c["banks"]:
		if b["key"] == "fuel" and not fuel: continue
		lo, hi = sorted((b["d0"], b["d1"]))
		arc_band(d, cx, cy, c["arc_r"], lo, hi, INK_DIM, 2.2)
		step = 22 if b["d1"] > b["d0"] else -22
		rz = sorted((b["d0"], b["d0"] + step))
		arc_band(d, cx, cy, c["arc_r"], rz[0], rz[1], BAND, 4.4)
		for i in range(5):
			a = b["d0"] + (i / 4.0) * (b["d1"] - b["d0"])
			maj = i % 2 == 0
			line_at(d, cx, cy, a, c["arc_r"], c["arc_r"] - (9 if maj else 5), INK if maj else INK_DIM, 2.6 if maj else 1.5)
		for ch, a in ((b["lo"], b["d0"]), (b["hi"], b["d1"])):
			lx, ly = pol(cx, cy, c["letter_r"], a)
			text(d, lx, ly, ch, c["letter_px"], INK)
	ellipse(d, cx, cy, c["hub_r"], fill=HUB, outline=DK_RING, width=max(1, int(S(1.2))))
	ellipse(d, cx, cy, 2.8, fill=NEEDLE)


def draw_lamps(base, fuel=True):
	L = LAMPS
	x0, y0, x1, y1 = L["box"]
	d = ImageDraw.Draw(base)
	n = int(S(max(x1 - x0, y1 - y0)))
	patch = grad_lin(n, BEZ_A, BEZ_B, BEZ_C).crop((0, 0, int(S(x1 - x0)), int(S(y1 - y0))))
	m = Image.new("L", patch.size, 0)
	ImageDraw.Draw(m).rounded_rectangle([0, 0, patch.size[0] - 1, patch.size[1] - 1], radius=S(4), fill=255)
	base.paste(patch, (int(S(x0)), int(S(y0))), m)
	d = ImageDraw.Draw(base)
	d.rounded_rectangle([S(x0 + 3), S(y0 + 3), S(x1 - 3), S(y1 - 3)], radius=S(3),
		fill=HOUSING, outline=DK_RING, width=max(1, int(S(1))))
	for slot, lx in zip(L["slots"], L["xs"]):
		if slot["key"] == "fuel" and not fuel: continue
		ellipse(d, lx, L["y"], L["r"] + 1.4, fill=DK_RING)
		ellipse(d, lx, L["y"], L["r"], fill=LENS_OFF)
		ring(d, lx, L["y"], L["r"] - 0.7, DK_RING, 1.4)
		text(d, lx, L["y"], slot["name"], L["name_px"], (146, 120, 76), spacing=0.2)


def taper(d, w, h, tip, tail, half_base, half_tip, colour):
	"""Needle body: pivot at y=tip, tapering blade above it and a short counterweight below."""
	d.polygon([(S(w / 2.0 - half_base), S(tip)), (S(w / 2.0 - half_tip), S(0)),
		(S(w / 2.0 + half_tip), S(0)), (S(w / 2.0 + half_base), S(tip))], fill=colour)
	d.polygon([(S(w / 2.0 - half_base), S(tip)), (S(w / 2.0), S(tip + tail)),
		(S(w / 2.0 + half_base), S(tip))], fill=colour)


def build_needle(length, tail, w, half_base, half_tip):
	h = length + tail
	img = canvas(w, h)
	taper(ImageDraw.Draw(img), w, h, length, tail, half_base, half_tip, NEEDLE)
	return img, w, h, length


def build_pointer(r_out, r_in, w):
	"""Rev pointer rides the channel, so its pivot is the dial centre and most of the sprite is empty."""
	img = canvas(w, r_out)
	d = ImageDraw.Draw(img)
	d.polygon([(S(w / 2.0 - w / 2.4), S(0)), (S(w / 2.0 + w / 2.4), S(0)), (S(w / 2.0), S(r_out - r_in))], fill=BAND)
	d.polygon([(S(w / 2.0 - w / 2.4), S(0)), (S(w / 2.0 + w / 2.4), S(0)), (S(w / 2.0), S((r_out - r_in) * 0.45))],
		fill=lighten(BAND, 0.2))
	return img, w, r_out, r_out


def build_lens(r, colour, name):
	n = r * 2
	img = canvas(n, n)
	d = ImageDraw.Draw(img)
	ellipse(d, r, r, r, fill=colour)
	ellipse(d, r, r * 0.62, r * 0.46, fill=lighten(colour, 0.34))
	ring(d, r, r, r - 0.7, DK_RING, 1.4)
	text(d, r, r, name, LAMPS["name_px"], (28, 20, 10), spacing=0.2)
	return img, n, n


def build_glyph(ch, cell):
	w, h = cell
	img = canvas(w, h)
	if ch:
		d = ImageDraw.Draw(img)
		fnt = font(GLYPH["cap_px"])
		# anchor "ms" puts the baseline on y, so cap sits centred in the cell
		d.text((S(w / 2.0), S(h / 2.0 + GLYPH["cap_px"] * 0.5)), ch, font=fnt,
			fill=GLYPH["lit"], anchor="ms")
	return img, w, h


def grain(img, amount=10):
	import random
	random.seed(19)
	img = img.copy()
	px = img.load()
	w, h = img.size
	for y in range(0, h, 2):
		for x in range(0, w, 2):
			r, g, b, a = px[x, y]
			if a == 0:
				continue
			n = random.randint(-amount, amount)
			px[x, y] = (max(0, min(255, r + n)), max(0, min(255, g + n)), max(0, min(255, b + n)), a)
	return img


def down(img, w, h):
	"""Premultiplied resample, otherwise transparent pixels bleed colour into the antialiased rim."""
	import numpy as np
	src = np.asarray(img).astype(np.float32)
	a = src[..., 3:4] / 255.0
	pm = Image.fromarray(np.clip(src[..., :3] * a, 0, 255).astype(np.uint8), "RGB")
	pm = pm.resize((int(w), int(h)), Image.LANCZOS)
	al = Image.fromarray(src[..., 3].astype(np.uint8), "L").resize((int(w), int(h)), Image.LANCZOS)
	out = np.asarray(pm).astype(np.float32)
	oa = np.asarray(al).astype(np.float32)[..., None] / 255.0
	rgb = np.where(oa > 0.004, out / np.maximum(oa, 1e-6), 0.0)
	res = np.dstack([np.clip(rgb, 0, 255), np.asarray(al).astype(np.float32)[..., None]])
	return Image.fromarray(res.astype(np.uint8), "RGBA")


def save(img, name):
	path = os.path.join(TEX, name)
	img.save(path)
	return path


def build_style(style):
	"""Emits the finish-dependent assets. Lamps and glyphs are semantic, not stylistic, so they
	stay shared across every style."""
	apply_style(style)
	s, c = SPEEDO, COMBO
	def cluster_face(speed_face, fuel=True):
		base = canvas(W, H)
		draw_speedo(base, speed_face)
		draw_combo(base, fuel)
		draw_lamps(base, fuel)
		return grain(down(base, W, H))

	cluster = cluster_face(SPEED_FACES["mph"])
	save(cluster, "cluster_%s.dds" % style)
	save(cluster_face(SPEED_FACES["kmh"]), "cluster_%s_kmh.dds" % style)
	save(cluster_face(SPEED_FACES["mph"], False), "cluster_%s_nofuel.dds" % style)
	save(cluster_face(SPEED_FACES["kmh"], False), "cluster_%s_nofuel_kmh.dds" % style)

	out = {}
	img, w, h, piv = build_needle(s["tick_r"], 12, 8, 2.8, 0.9)
	save(down(img, w * SPRITE_SS, h * SPRITE_SS), "needle_speed_%s.dds" % style)
	out["speed"] = (w, h, piv)

	img, w, h, piv = build_pointer(s["r_bez"] - 1, s["r_face"] + 1, 12)
	save(down(img, w * SPRITE_SS, h * SPRITE_SS), "pointer_rpm_%s.dds" % style)
	out["rpm"] = (w, h, piv)

	img, w, h, piv = build_needle(c["arc_r"] - 1, 6, 5, 2.0, 0.8)
	save(down(img, w * SPRITE_SS, h * SPRITE_SS), "needle_fuel_%s.dds" % style)
	out["fuel"] = (w, h, piv)
	save(down(img, w * SPRITE_SS, h * SPRITE_SS), "needle_cond_%s.dds" % style)
	out["cond"] = (w, h, piv)
	return out, cluster


def build_boat_style(style):
	apply_style(style)
	for fuel in (True, False):
		base = canvas(104, H)
		draw_combo(base, fuel)
		draw_lamps(base, fuel)
		img = grain(down(base, 104, H))
		save(img, "cluster_%s%s_boat.dds" % (style, "" if fuel else "_nofuel"))


#the turret rose, a top-down hull the turret pointer turns over, authored at 4x like the lenses
ROSE = dict(hull_w=36, hull_h=60, turret=28, hull=(96, 102, 70), track=(40, 38, 34), rim=(176, 184, 140),
	barrel=(214, 220, 190))


def build_rose_hull():
	w, h = ROSE["hull_w"], ROSE["hull_h"]
	img = canvas(w, h)
	d = ImageDraw.Draw(img)
	track_w = w * 0.22
	for x0 in (0.0, w - track_w):
		d.rounded_rectangle([S(x0), S(1), S(x0 + track_w), S(h - 1)], radius=S(2.5), fill=ROSE["track"] + (255,))
	d.rounded_rectangle([S(track_w * 0.8), S(3), S(w - track_w * 0.8), S(h - 3)], radius=S(4), fill=ROSE["hull"] + (255,))
	d.polygon([(S(track_w * 0.8), S(9)), (S(w / 2), S(2)), (S(w - track_w * 0.8), S(9))], fill=ROSE["hull"] + (255,))
	return img, w, h


def build_rose_turret():
	t = ROSE["turret"]
	img = canvas(t, t)
	d = ImageDraw.Draw(img)
	c = t / 2
	r = t * 0.3
	d.rectangle([S(c - 1.4), S(0.5), S(c + 1.4), S(c)], fill=ROSE["barrel"] + (255,))
	ellipse(d, c, c, r, fill=ROSE["hull"] + (255,))
	ring(d, c, c, r, ROSE["rim"] + (255,), 1.2)
	ellipse(d, c, c, r * 0.3, fill=ROSE["rim"] + (255,))
	return img, t, t


def build_textures():
	os.makedirs(TEX, exist_ok=True)
	for builder, name in ((build_rose_hull, "rose_hull.dds"), (build_rose_turret, "rose_turret.dds")):
		img, w, h = builder()
		save(down(img, w * SPRITE_SS, h * SPRITE_SS), name)
	out, preview = None, None
	for style in STYLES:
		geom, cluster = build_style(style)
		build_boat_style(style)
		if style == DEFAULT_STYLE:
			out, preview = geom, cluster
		if out is None:
			out = geom
	apply_style(DEFAULT_STYLE)
	L = LAMPS
	lens = L["r"] * 2
	for slot in L["slots"]:
		img, w, h = build_lens(L["r"], slot["lit"], slot["name"])
		save(down(img, w * SPRITE_SS, h * SPRITE_SS), "lamp_%s.dds" % slot["key"])
	img, w, h = build_lens(L["r"], BOOST_SPENT, "BOOST")
	save(down(img, w * SPRITE_SS, h * SPRITE_SS), "lamp_boost_spent.dds")
	#the turret pane's missile lens, lit when a salvo is ready and spent while it cools
	img, w, h = build_lens(L["r"], MSL_READY, "MSL")
	save(down(img, w * SPRITE_SS, h * SPRITE_SS), "lamp_msl.dds")
	img, w, h = build_lens(L["r"], BOOST_SPENT, "MSL")
	save(down(img, w * SPRITE_SS, h * SPRITE_SS), "lamp_msl_spent.dds")
	out["lens"] = (lens, lens)

	for entry in GLYPH["names"]:
		key, ch = entry if isinstance(entry, tuple) else (entry, entry)
		img, w, h = build_glyph(ch, GLYPH["cell"])
		save(down(img, w * SPRITE_SS, h * SPRITE_SS), "glyph_%s.dds" % key)

	prev = Image.new("RGB", (W, H), (34, 28, 20))
	prev.paste(preview, (0, 0), preview)
	os.makedirs(os.path.dirname(PREVIEW), exist_ok=True)
	prev.resize((W * 3, H * 3), Image.NEAREST).save(PREVIEW)
	return out


def main():
	if not os.path.exists(FONT_BOLD):
		sys.exit("missing font: " + FONT_BOLD)
	build_textures()
	print("cluster %dx%d -> %s" % (W, H, TEX))
	print("preview -> %s" % PREVIEW)


if __name__ == "__main__":
	main()
