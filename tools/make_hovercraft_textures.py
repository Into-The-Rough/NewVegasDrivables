"""Scavenged wasteland finish for the hovercraft, painted from the high-to-low bakes.

reads assets/work/hovercraft/bake/<sheet>_<pass>.png from extract_hovercraft.py and writes the FNV diffuse,
DirectX normal with specular alpha and charred wreck sheets plus manifest.txt to textures_png. Every mask
is placed in world space through the baked position pass, so panels, rust and patches run across uv seams.
"""
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "assets/work/hovercraft"
BAKE = WORK / "bake"
OUT = WORK / "textures_png"
SHEETS = ("body", "turbine", "skirt", "panel", "engine", "parts")
#extract_hovercraft.py position encoding
POS_SCALE = 512.0
SEED = 0x48C7

RUST = np.array(((0.20, 0.10, 0.05), (0.38, 0.19, 0.08), (0.55, 0.30, 0.12)))
DUST = np.array((0.60, 0.54, 0.43))
PRIMER = np.array((0.44, 0.23, 0.16))
BARE = np.array((0.42, 0.41, 0.39))
#faded, mismatched hull panels: scrapped from different machines
PAINT = {
	"olive": (0.31, 0.33, 0.22), "primer": (0.45, 0.22, 0.15), "bluegrey": (0.34, 0.42, 0.46),
	"cream": (0.66, 0.61, 0.49), "mustard": (0.60, 0.46, 0.20), "sand": (0.60, 0.51, 0.36),
}
#hand-placed panel cells on the hull, nearest seed wins
HULL_PANELS = (
	((178, 0, 140), "primer"), ((120, 55, 140), "olive"), ((120, -55, 140), "olive"),
	((40, 72, 132), "bluegrey"), ((40, -72, 132), "olive"), ((-40, 72, 132), "olive"),
	((-40, -72, 132), "sand"), ((-110, 72, 132), "olive"), ((-110, -72, 132), "primer"),
	((-160, 0, 132), "olive"), ((30, 0, 112), "olive"), ((-75, 84, 142), "cream"), ((90, -84, 142), "bluegrey"),
)
#skirt patches: (degrees round the hull from the bow, port positive), z centre, width in degrees, height, colour
SKIRT_PATCHES = (
	(28, 84, 16, 22, (0.30, 0.31, 0.22)), (-58, 90, 22, 18, (0.47, 0.41, 0.30)),
	(96, 78, 12, 26, (0.26, 0.26, 0.25)), (-120, 86, 18, 20, (0.34, 0.17, 0.13)),
	(150, 92, 14, 14, (0.30, 0.31, 0.22)), (-168, 80, 20, 24, (0.47, 0.41, 0.30)),
	(70, 96, 9, 10, (0.34, 0.17, 0.13)),
)


def read(sheet, kind, mode="RGB"):
	return np.asarray(Image.open(BAKE / f"{sheet}_{kind}.png").convert(mode), dtype=np.float32) / 255


def smooth(a, b, x):
	t = np.clip((x - a) / (b - a), 0, 1)
	return t * t * (3 - 2 * t)


def hash3(ix, iy, iz, seed):
	h = (ix.astype(np.int64) * 73856093) ^ (iy.astype(np.int64) * 19349663) ^ (iz.astype(np.int64) * 83492791) ^ seed
	h = (h ^ (h >> 13)) * 1274126177
	return ((h ^ (h >> 16)) & 0xFFFF).astype(np.float32) / 65535


def noise3(p, scale, seed):
	q = p / np.asarray(scale, dtype=np.float32)
	i = np.floor(q)
	f = q - i
	f = f * f * (3 - 2 * f)
	i = i.astype(np.int64)
	out = 0
	for dx in (0, 1):
		for dy in (0, 1):
			for dz in (0, 1):
				w = (f[..., 0] if dx else 1 - f[..., 0]) * (f[..., 1] if dy else 1 - f[..., 1]) * (f[..., 2] if dz else 1 - f[..., 2])
				out = out + w * hash3(i[..., 0] + dx, i[..., 1] + dy, i[..., 2] + dz, seed)
	return out


def fbm(p, scale, seed, octaves=4):
	total, weight, amp = 0, 0, 1.0
	for o in range(octaves):
		total = total + amp * noise3(p, np.asarray(scale, dtype=np.float32) / (2 ** o), seed + o * 101)
		weight += amp
		amp *= 0.5
	return total / weight


def grain(shape, size, seed):
	rng = np.random.default_rng(seed)
	small = rng.random((max(2, shape[0] // size), max(2, shape[1] // size))).astype(np.float32)
	return np.asarray(Image.fromarray(small).resize(shape[::-1], Image.BICUBIC), dtype=np.float32)


def mix(a, b, t):
	t = np.asarray(t, dtype=np.float32)[..., None] if np.ndim(t) == 2 else t
	return a * (1 - t) + np.asarray(b, dtype=np.float32) * t


def luminance(c):
	return c @ np.array((0.299, 0.587, 0.114), dtype=np.float32)


def high_pass(x, sigma):
	return x - ndimage.gaussian_filter(x, sigma)


class Sheet:
	def __init__(self, name):
		self.name = name
		raw = np.asarray(Image.open(BAKE / f"{name}_pos.png").convert("RGB"), dtype=np.float32)
		self.valid = raw.sum(2) > 0
		pos = (raw / 255 - 0.5) * POS_SCALE
		#8-bit position steps 2 units, a masked blur keeps islands apart
		weight = ndimage.gaussian_filter(self.valid.astype(np.float32), 2)
		self.pos = np.stack([ndimage.gaussian_filter(pos[..., i] * self.valid, 2) for i in range(3)], -1) / np.maximum(weight, 1e-3)[..., None]
		self.base = read(name, "base")
		self.metal = read(name, "metal", "L")
		self.rough = read(name, "rough", "L")
		self.ao = read(name, "ao", "L")
		curv = read(name, "curv", "L")
		lo, mid, hi = np.percentile(curv[self.valid], (2, 50, 98))
		self.edge = smooth(0, 1, (curv - mid) / max(hi - mid, 1e-3))
		self.cavity = smooth(0, 1, (mid - curv) / max(mid - lo, 1e-3))
		self.normal = read(name, "normal") * 2 - 1
		self.height = np.zeros(self.valid.shape, np.float32)
		self.spec = np.zeros(self.valid.shape, np.float32)
		self.colour = self.base.copy()
		self.size = self.valid.shape[0]

	def noise(self, scale, seed, octaves=4):
		return fbm(self.pos, scale, SEED + seed, octaves)

	def weather(self, rust_amount, paint=None, dust_amount=0.3, seed=0):
		"""rust from edges and patches, chipped paint, dust in cavities, grime from the ao pass"""
		n_big = self.noise(38, seed + 1)
		n_mid = self.noise(9, seed + 2)
		fine = grain(self.valid.shape, 3, SEED + seed)
		edge = self.edge * (0.55 + 0.9 * n_mid)
		rust = np.clip(smooth(0.35, 0.8, edge) + smooth(0.74, 0.82, n_big * 0.8 + n_mid * 0.35), 0, 1) * rust_amount
		#streaks run down from the rusty bands
		streak = smooth(0.58, 0.8, self.noise((3, 3, 45), seed + 3, 3)) * smooth(0.4, 0.65, n_big)
		rust = np.clip(rust + streak * 0.55 * rust_amount, 0, 1)
		tone = self.noise(4, seed + 4, 3)
		rust_colour = mix(mix(RUST[0], RUST[1], smooth(0.25, 0.6, tone)), RUST[2], smooth(0.6, 0.9, tone))
		if paint is not None:
			chip = smooth(0.3, 0.45, edge * 0.8 + fine * 0.3) * (1 - rust)
			self.colour = mix(self.colour, mix(PRIMER, BARE, smooth(0.4, 0.7, n_mid)), chip * 0.8 * paint)
			self.height -= chip * paint * 0.6
		self.colour = mix(self.colour, rust_colour, rust * (0.75 + 0.25 * fine))
		self.height += rust * (self.noise(1.5, seed + 5, 2) - 0.5) * 1.4
		dust = np.clip(self.cavity * 0.7 + smooth(0.5, 0.8, self.noise(25, seed + 6)) * 0.5, 0, 1) * dust_amount
		self.colour = mix(self.colour, DUST, dust)
		self.colour *= (0.55 + 0.45 * self.ao)[..., None]
		self.spec *= (1 - 0.85 * rust) * (1 - 0.6 * dust)
		return rust

	def paint(self, colour, mask, seed, fade=0.18):
		"""flat faded enamel over the masked texels, keeping the source roughness and ao as wear detail"""
		wear = np.clip(0.5 + high_pass(self.rough, 3) * 2.2, 0, 1)
		fade = fade + fade * 1.8 * self.noise(30, seed, 3)
		tone = mix(np.asarray(colour, np.float32), (0.70, 0.66, 0.57), fade)
		tone *= (0.82 + 0.3 * wear + 0.08 * (grain(self.valid.shape, 2, seed) - 0.5))[..., None]
		self.colour = mix(self.colour, tone, mask)
		self.spec = self.spec * (1 - mask) + mask * (0.22 + 0.1 * (1 - wear))

	def touch_ups(self, colour, mask, seed):
		"""brushed patches of fresher paint over old rust spots"""
		blob = smooth(0.7, 0.74, self.noise(22, seed, 3) + 0.08 * (self.noise((2, 2, 9), seed + 1, 2) - 0.5)) * mask
		self.colour = mix(self.colour, np.asarray(colour, np.float32) * 0.92, blob)
		self.height += blob * 0.4
		return blob

	def source_spec(self):
		self.spec = np.clip(0.12 + 0.55 * (1 - self.rough) ** 1.5 + 0.2 * self.metal, 0, 1)

	def save(self):
		valid = self.valid[..., None]
		colour = np.clip(self.colour, 0, 1)
		#bake margins keep their dilated texels, anything else takes the nearest island for clean mips
		index = ndimage.distance_transform_edt(~self.valid, return_distances=False, return_indices=True)
		colour = np.where(valid, colour, colour[index[0], index[1]])
		gy, gx = np.gradient(ndimage.gaussian_filter(self.height, 0.7))
		n = self.normal + np.stack((-gx, -gy, np.zeros_like(gx)), -1) * 1.6
		n /= np.linalg.norm(n, axis=-1, keepdims=True)
		spec = np.clip(self.spec, 0.02, 1)
		normal = np.concatenate(((n * 0.5 + 0.5), spec[..., None]), -1)
		OUT.mkdir(parents=True, exist_ok=True)
		stem = "hovercraft_" + self.name
		Image.fromarray((colour * 255 + 0.5).astype(np.uint8)).save(OUT / (stem + "_d.png"))
		Image.fromarray((normal * 255 + 0.5).astype(np.uint8), "RGBA").save(OUT / (stem + "_n.png"))
		grey = colour.mean(-1, keepdims=True)
		charred = np.clip(colour * 0.14 + grey * 0.1 + RUST[0] * 0.08 * self.noise(14, 91)[..., None], 0, 1)
		Image.fromarray((charred * 255 + 0.5).astype(np.uint8)).save(OUT / (stem + "_wreck_d.png"))
		return [stem + "_d.png|BC1_UNORM|diffuse", stem + "_n.png|BC3_UNORM|normal", stem + "_wreck_d.png|BC1_UNORM|diffuse"]


def uv_mask(size, parts, select=None):
	"""texels covered by the chosen faces of geometry.json parts, grown into the bake margin"""
	from PIL import ImageDraw
	image = Image.new("L", (size, size), 0)
	draw = ImageDraw.Draw(image)
	for part in parts:
		uvs = np.array(part["uvs"]) * size
		tris = np.array(part["triangles"])
		keep = select(part) if select else np.ones(len(tris), bool)
		for tri in tris[keep]:
			draw.polygon([tuple(uvs[i]) for i in tri], fill=255)
	return ndimage.binary_dilation(np.asarray(image) > 0, iterations=3).astype(np.float32)


def duct_faces(part):
	v = np.array(part["vertices"])
	t = np.array(part["triangles"])
	p = v[t]
	normal = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
	area = np.linalg.norm(normal, axis=1) / 2
	normal /= np.maximum(2 * area, 1e-9)[:, None]
	centre = p.mean(1)
	radial = np.stack([np.zeros(len(centre)), centre[:, 1], centre[:, 2] - FAN_Z], 1)
	radius = np.linalg.norm(radial, axis=1)
	radial /= np.maximum(radius, 1e-9)[:, None]
	#the housing's inner and outer skins share uv space, both are broad faces square to the fan axis
	return (np.abs((normal * radial).sum(1)) > 0.85) & (radius > 37) & (radius < 56) & (area > 3) \
		& (centre[:, 0] > -171) & (centre[:, 0] < -100)


def hull_cells(pos, seeds):
	best = np.full(pos.shape[:2], np.inf, np.float32)
	second = best.copy()
	cell = np.zeros(pos.shape[:2], np.int32)
	for i, (centre, _) in enumerate(seeds):
		d = np.linalg.norm(pos - np.asarray(centre, np.float32), axis=-1)
		closer = d < best
		second = np.where(closer, best, np.minimum(second, d))
		cell = np.where(closer, i, cell)
		best = np.where(closer, d, best)
	return cell, second - best


def body():
	s = Sheet("body")
	s.source_spec()
	paint = smooth(0.45, 0.2, s.metal) * s.valid
	#cells wander a little so panel joints are not ruler straight
	jitter = np.stack([s.noise(20, 40 + i, 2) - 0.5 for i in range(3)], -1) * 10
	cell, gap = hull_cells(s.pos + jitter, HULL_PANELS)
	colour = np.zeros_like(s.colour)
	for i, (_, name) in enumerate(HULL_PANELS):
		colour[cell == i] = PAINT[name]
	#painting the whole cell colour at once keeps every panel one flat, faded enamel
	wear = np.clip(0.5 + high_pass(s.rough, 3) * 2.2, 0, 1)
	fade = 0.08 + 0.24 * s.noise(30, 7, 3)
	tone = mix(colour, (0.70, 0.66, 0.57), fade) * (0.82 + 0.3 * wear)[..., None]
	s.colour = mix(s.colour * 0.85, tone, paint)
	s.spec = s.spec * (1 - paint) + paint * (0.22 + 0.1 * (1 - wear))
	seam = smooth(1.6, 0.4, gap) * paint
	s.colour = mix(s.colour, s.colour * 0.45, seam * 0.8)
	s.height -= seam * 1.2
	#rivets either side of the joints
	rivet = smooth(0.82, 0.9, s.noise(1.1, 12, 1)) * smooth(3.2, 2.0, gap) * smooth(1.0, 1.8, gap) * paint
	s.height += rivet * 1.5
	s.colour = mix(s.colour, s.colour * 0.7, rivet * 0.5)
	rust = s.weather(0.9, paint=paint, dust_amount=0.32, seed=10)
	s.touch_ups(PAINT["olive"], paint * smooth(0.3, 0.6, rust + s.noise(16, 13)), 14)
	#waterline: algae and dried scum along the hull foot above the skirt
	foot = smooth(124, 112, s.pos[..., 2]) * s.valid
	s.colour = mix(s.colour, (0.22, 0.21, 0.14), foot * 0.45 * (0.6 + 0.4 * s.noise(6, 15)))
	return s.save()


def turbine():
	s = Sheet("turbine")
	s.source_spec()
	p = s.pos
	radius = np.hypot(p[..., 1], p[..., 2] - FAN_Z)
	#a salvaged industrial fan housing in faded safety yellow
	duct = uv_mask(s.size, [GEOMETRY["turbine"]], duct_faces) * s.valid
	#the shell's ao looks into the duct and catches the blades
	s.ao = np.where(duct > 0.5, np.maximum(s.ao, 0.8), s.ao)
	s.paint(PAINT["mustard"], duct, 21, fade=0.12)
	#the source's green trim band is brushed over in cream by hand
	band = smooth(44.6, 45.0, radius) * smooth(46.4, 46.0, radius) * smooth(-162, -160, p[..., 0]) * smooth(-153, -155, p[..., 0]) * s.valid
	brush = smooth(0.2, 0.45, s.noise((1.0, 5, 5), 23, 2) + 0.4 * band)
	s.colour = mix(s.colour, np.asarray(PAINT["cream"], np.float32) * (0.85 + 0.25 * s.noise(3, 22, 2))[..., None], band * brush)
	s.spec = s.spec * (1 - band) + band * 0.2
	s.height += band * brush * 0.3
	vane = uv_mask(s.size, [GEOMETRY["rudder"]])
	#the rudders are cut from old plywood boards
	grain_wood = s.noise((1.4, 1.4, 40), 24, 3)
	wood = mix(np.array((0.42, 0.33, 0.22)), (0.30, 0.23, 0.15), smooth(0.4, 0.7, grain_wood))
	s.colour = mix(s.colour, wood * (0.75 + 0.25 * s.noise(8, 25, 2))[..., None], vane)
	s.spec = s.spec * (1 - vane) + vane * 0.08
	s.height += vane * (grain_wood - 0.5) * 1.2
	s.weather(1.0, paint=duct, dust_amount=0.28, seed=30)
	return s.save()


def skirt():
	s = Sheet("skirt")
	p = s.pos
	#rubberised canvas, sun-faded on top, scummed at the waterline
	top = smooth(80, 106, p[..., 2])
	rubber = mix(np.array((0.12, 0.12, 0.11)), (0.25, 0.24, 0.21), top * (0.6 + 0.4 * s.noise(18, 31)))
	#source luminance carries the hull number, the wrinkles come from the baked normal instead
	detail = np.clip(1 + high_pass(s.normal[..., 0] + s.normal[..., 1], 5) * 0.9, 0.8, 1.2)
	s.colour = rubber * (detail * (0.9 + 0.2 * grain(s.valid.shape, 2, 32)))[..., None]
	s.spec = 0.12 + 0.08 * top
	angle = np.degrees(np.arctan2(p[..., 1] / 98, (p[..., 0] - 10) / 190))
	for i, (centre, z, width, height, colour) in enumerate(SKIRT_PATCHES):
		da = (angle - centre + 180) % 360 - 180
		#patch edge in units round the skirt
		du = np.abs(da) / 360 * 1700
		half_u = width / 360 * 1700 / 2
		inside = np.maximum(du - half_u, np.abs(p[..., 2] - z) - height / 2)
		rough_edge = inside + 1.2 * (s.noise(2.5, 40 + i, 2) - 0.5)
		patch = smooth(0.6, -0.6, rough_edge) * s.valid
		border = smooth(1.6, 0.2, np.abs(rough_edge + 1.0)) * patch
		stitch = border * smooth(0.55, 0.8, 0.5 + 0.5 * np.sin((du + p[..., 2]) * 2.2))
		shade = np.asarray(colour, np.float32) * (0.8 + 0.4 * s.noise(5, 50 + i, 3))[..., None]
		s.colour = mix(s.colour, shade, patch)
		s.colour = mix(s.colour, s.colour * 0.35, border * 0.7 + stitch * 0.3)
		s.height += patch * 0.8 + stitch * 0.9
		s.spec = s.spec * (1 - patch) + patch * 0.1
	water = smooth(74, 62, p[..., 2])
	scum = smooth(80, 70, p[..., 2]) * (1 - water)
	s.colour = mix(s.colour, (0.17, 0.18, 0.12), water * 0.7)
	s.colour = mix(s.colour, (0.42, 0.38, 0.30), scum * 0.45 * s.noise((6, 6, 3), 33, 3))
	s.colour = mix(s.colour, DUST, s.cavity * 0.35 + 0.12 * top)
	s.colour *= (0.6 + 0.4 * s.ao)[..., None]
	s.spec *= 1 - water * 0.3
	return s.save()


def panel():
	s = Sheet("panel")
	s.source_spec()
	hsv = np.asarray(Image.fromarray((np.clip(s.base, 0, 1) * 255).astype(np.uint8)).convert("HSV"), np.float32) / 255
	#the source name plate is the sheet's only saturated green
	label = ndimage.binary_dilation((hsv[..., 0] > 0.2) & (hsv[..., 0] < 0.45) & (hsv[..., 1] > 0.35) & (hsv[..., 2] > 0.25), iterations=6)
	s.colour = mix(s.colour, luminance(s.base)[..., None] * 0.55 + 0.04, label.astype(np.float32))
	#the bar pad is the dark island at the sheet top, its pale lettering fills from the surrounding pad
	pad = np.zeros(s.valid.shape, bool)
	pad[s.size * 6 // 100 : s.size * 12 // 100, s.size * 24 // 100 : s.size * 37 // 100] = True
	lum = luminance(s.base)
	letters = ndimage.binary_dilation(pad & (lum > ndimage.median_filter(lum, 41) + 0.12), iterations=2)
	keep = (pad & ~letters).astype(np.float32)
	blend = np.clip(ndimage.gaussian_filter(letters.astype(np.float32), 1.5) * 1.6, 0, 1)
	weight = np.maximum(ndimage.gaussian_filter(keep, 6), 1e-4)
	fill = np.stack([ndimage.gaussian_filter(s.colour[..., i] * keep, 6) for i in range(3)], -1) / weight[..., None]
	s.colour = mix(s.colour, fill, blend)
	flat = np.stack([ndimage.gaussian_filter(s.normal[..., i] * keep, 6) for i in range(3)], -1) / weight[..., None]
	s.normal = mix(s.normal, flat, blend)
	leather = ((hsv[..., 0] < 0.11) & (hsv[..., 1] > 0.35) & (s.pos[..., 2] > 115) & (s.pos[..., 0] < 60)).astype(np.float32)
	leather = ndimage.gaussian_filter(leather, 1.5)
	#fine crazing in texture space, the saddle is one unbroken island
	craze = np.abs(grain(leather.shape, 6, 61) - 0.5) + 0.5 * np.abs(grain(leather.shape, 3, 64) - 0.5)
	crack = smooth(0.035, 0.012, craze) * leather * smooth(0.45, 0.7, s.noise(6, 61, 2))
	cracked = mix(s.base * np.array((1.0, 0.86, 0.8)) * 0.8 + 0.05, (0.55, 0.48, 0.40), crack)
	s.colour = mix(s.colour, cracked, leather)
	s.height -= crack * 0.8
	#grey gaffer tape across the split saddle
	p = s.pos
	tape = sum(smooth(2.4, 1.8, np.abs(p[..., 0] - x - 0.25 * p[..., 1]) + 0.4 * (s.noise(1.5, 62 + i, 2) - 0.5)) for i, x in enumerate((-16, -9)))
	tape = np.clip(tape * leather * smooth(10, 8, np.abs(p[..., 1])) * smooth(125, 129, p[..., 2]), 0, 1)
	s.colour = mix(s.colour, (0.27, 0.27, 0.26) * (0.8 + 0.3 * s.noise(3, 63, 2))[..., None], tape * 0.9)
	s.height += tape * 0.7
	s.spec = s.spec * (1 - leather) + leather * (0.18 + 0.2 * tape)
	s.colour = mix(s.colour, luminance(s.colour)[..., None], 0.15 * (1 - leather))
	kept = s.colour.copy()
	s.weather(0.6, dust_amount=0.25, seed=60)
	#leather does not rust, it only takes the dust and grime
	s.colour = mix(s.colour, mix(kept, DUST, s.cavity * 0.25) * (0.6 + 0.4 * s.ao)[..., None], leather)
	return s.save()


def machinery(name, seed):
	s = Sheet(name)
	s.source_spec()
	hsv = np.asarray(Image.fromarray((np.clip(s.base, 0, 1) * 255).astype(np.uint8)).convert("HSV"), np.float32) / 255
	#number plates lose their lettering under a faded, flaking repaint
	plate = ndimage.binary_closing((hsv[..., 0] > 0.08) & (hsv[..., 0] < 0.18) & (hsv[..., 1] > 0.5) & (hsv[..., 2] > 0.5), iterations=8)
	plate = ndimage.binary_dilation(plate, iterations=3).astype(np.float32)
	s.paint((0.50, 0.44, 0.27), plate, seed + 1)
	s.colour = mix(s.colour, luminance(s.colour)[..., None], 0.2 * (1 - plate))
	s.weather(0.7, paint=plate, dust_amount=0.3, seed=seed)
	return s.save()


def main():
	global FAN_Z, GEOMETRY
	import json
	FAN_Z = json.loads((WORK / "extract_report.json").read_text())["fan_centre"][2]
	GEOMETRY = {part["name"]: part for part in json.loads((WORK / "geometry.json").read_text())}
	manifest = []
	manifest += body()
	manifest += turbine()
	manifest += skirt()
	manifest += panel()
	manifest += machinery("engine", 70)
	manifest += machinery("parts", 80)
	(OUT / "manifest.txt").write_text("\n".join(manifest) + "\n")
	print("wrote", len(manifest), "textures")


if __name__ == "__main__":
	main()
