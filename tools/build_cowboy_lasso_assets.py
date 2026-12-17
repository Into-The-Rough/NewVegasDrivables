#!/usr/bin/env python3
"""Generate Cowboy Lasso textures, Pip-Boy icon, standalone NIF meshes, and foley WAVs."""
import math
import os
import sys
import wave
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
	os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from PIL import Image
from pyffi.formats.nif import NifFormat as N

TOOLS = Path(__file__).resolve().parent
ROOT = TOOLS.parent
sys.path.insert(0, str(TOOLS))

from bake_ghoul_sprites import check_dds, write_dds
from build_alien_craft import Mesh, clone_block, load, make_shape, set_rows

MOD = ROOT / 'mod'
TEX_DIR = MOD / 'textures/drivables/clutter'
ICON_DIR = MOD / 'textures/drivables/interface/icons'
MESH_DIR = MOD / 'meshes/drivables/clutter'
SOUND_DIR = MOD / 'sound/fx/drivables/actions'

DIFFUSE_REL = 'textures\\drivables\\clutter\\cowboy_lasso_d.dds'
NORMAL_REL = 'textures\\drivables\\clutter\\cowboy_lasso_n.dds'


def mip_chain(rgba):
	levels = [rgba]
	img = Image.fromarray(rgba, mode='RGBA')
	w, h = img.size
	while w > 1 or h > 1:
		w, h = max(1, w // 2), max(1, h // 2)
		img = img.resize((w, h), Image.Resampling.BOX)
		levels.append(np.array(img, dtype=np.uint8))
	return levels


def build_rope_textures():
	"""256x256 tileable braided 3-strand hemp rope diffuse + tangent normal map."""
	size = 256
	rng = np.random.default_rng(0x51A550)
	y, x = np.mgrid[0:size, 0:size].astype(np.float32)
	u = x / size
	v = y / size

	#3-strand diagonal twist wrapping cleanly across [0, 1)
	twist = 2.0 * math.pi * (3.0 * u + 6.0 * v)
	strand = 0.5 + 0.5 * np.sin(twist)
	ridge = np.power(np.clip(strand, 0.0, 1.0), 0.65)
	#fine parallel hemp fibers aligned along each strand
	fiber_phase = 2.0 * math.pi * (24.0 * u - 12.0 * v)
	fiber = 0.5 + 0.5 * np.sin(fiber_phase + 0.35 * np.sin(2.0 * math.pi * 4.0 * v))
	grain = rng.normal(0.0, 1.0, (size, size)).astype(np.float32)
	#box-blur grain lightly so it tiles cleanly
	grain = (grain + np.roll(grain, 1, 0) + np.roll(grain, -1, 0)
		+ np.roll(grain, 1, 1) + np.roll(grain, -1, 1)) * 0.2

	height = np.clip(0.68 * ridge + 0.20 * fiber + 0.07 * grain + 0.08, 0.0, 1.0)

	#weathered dusty Mojave hemp/sisal palette (warm readable hemp, matte low-specular)
	r = np.clip(68.0 + 78.0 * height + 7.0 * grain, 0, 255)
	g = np.clip(54.0 + 64.0 * height + 6.0 * grain, 0, 255)
	b = np.clip(36.0 + 42.0 * height + 4.0 * grain, 0, 255)
	a = np.full((size, size), 255.0, dtype=np.float32)
	diffuse = np.stack([r, g, b, a], axis=-1).astype(np.uint8)

	#central-difference tangent normal map (FNV uses standard +X right, +Y down/up ok for symmetric braid)
	strength = 3.2
	dhdx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5 * strength
	dhdy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5 * strength
	nx = -dhdx
	ny = -dhdy
	nz = np.ones_like(height)
	inv = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz)
	nr = np.clip((nx * inv * 0.5 + 0.5) * 255.0, 0, 255)
	ng = np.clip((ny * inv * 0.5 + 0.5) * 255.0, 0, 255)
	nb = np.clip((nz * inv * 0.5 + 0.5) * 255.0, 0, 255)
	normal = np.stack([nr, ng, nb, a], axis=-1).astype(np.uint8)

	d_path = TEX_DIR / 'cowboy_lasso_d.dds'
	n_path = TEX_DIR / 'cowboy_lasso_n.dds'
	write_dds(d_path, mip_chain(diffuse), fourcc=b'DXT1')
	write_dds(n_path, mip_chain(normal), fourcc=b'DXT1')
	return check_dds(d_path, size, want=b'DXT1'), check_dds(n_path, size, want=b'DXT1')


def build_pipboy_icon():
	with Image.open(ROOT / 'assets/source/pipboy-icons/cowboy_lasso.png') as mask:
		if mask.mode != 'L' or mask.size != (256, 256):
			raise ValueError('expected a 256x256 lasso alpha mask')
		rgba = np.full((256, 256, 4), 255, dtype=np.uint8)
		rgba[:, :, 3] = np.asarray(mask)
	levels = mip_chain(rgba)
	for level in levels:
		level[:, :, :3] = 255
	path = ICON_DIR / 'cowboy_lasso.dds'
	write_dds(path, levels, fourcc=b'DXT5')
	return check_dds(path, 256, want=b'DXT5')


def sweep_tube(centres, radius, sides=8, closed=False, uv_v_scale=0.14):
	"""Build a smooth cylindrical rope tube along a 3D polyline."""
	pts = [np.array(p, dtype=np.float64) for p in centres]
	n = len(pts)
	assert n >= 2
	tangents = []
	for i in range(n):
		if closed:
			t = pts[(i + 1) % n] - pts[(i - 1) % n]
		elif i == 0:
			t = pts[1] - pts[0]
		elif i == n - 1:
			t = pts[-1] - pts[-2]
		else:
			t = pts[i + 1] - pts[i - 1]
		ln = np.linalg.norm(t)
		tangents.append(t / ln if ln > 1e-8 else np.array([0.0, 1.0, 0.0]))

	#parallel-transport frame to avoid twist kinks
	ref = np.array([0.0, 0.0, 1.0]) if abs(tangents[0][2]) < 0.9 else np.array([1.0, 0.0, 0.0])
	nrm0 = np.cross(tangents[0], ref)
	nrm0 /= np.linalg.norm(nrm0)
	bin0 = np.cross(tangents[0], nrm0)
	frames = [(nrm0, bin0)]
	for i in range(1, n):
		prev_n, _ = frames[-1]
		t = tangents[i]
		nn = prev_n - np.dot(prev_n, t) * t
		ln = np.linalg.norm(nn)
		if ln < 1e-6:
			ref = np.array([0.0, 0.0, 1.0]) if abs(t[2]) < 0.9 else np.array([1.0, 0.0, 0.0])
			nn = np.cross(t, ref)
			ln = np.linalg.norm(nn)
		nn /= ln
		bb = np.cross(t, nn)
		frames.append((nn, bb))

	ring_count = n + (1 if closed else 0)
	positions, normals, uvs, tris = [], [], [], []
	arc = 0.0
	for k in range(ring_count):
		i = k % n
		if k > 0:
			arc += float(np.linalg.norm(pts[i] - pts[(k - 1) % n]))
		fn, fb = frames[i]
		v_coord = arc * uv_v_scale
		for s in range(sides + 1):
			ang = 2.0 * math.pi * s / sides
			ca, sa = math.cos(ang), math.sin(ang)
			out = ca * fn + sa * fb
			positions.append(pts[i] + out * radius)
			normals.append(out)
			uvs.append((s / sides, v_coord))

	stride = sides + 1
	for k in range(ring_count - 1):
		r0 = k * stride
		r1 = (k + 1) * stride
		for s in range(sides):
			a, b = r0 + s, r0 + s + 1
			c, d = r1 + s, r1 + s + 1
			tris.append((a, b, d))
			tris.append((a, d, c))

	return np.array(positions), np.array(normals), np.array(uvs), np.array(tris)


def make_matte_rope_material(prop):
	"""Set matte low-specular weathered hemp properties so rope never glows in sun."""
	prop.ambient_color.r = 0.48
	prop.ambient_color.g = 0.45
	prop.ambient_color.b = 0.40
	prop.diffuse_color.r = 0.76
	prop.diffuse_color.g = 0.72
	prop.diffuse_color.b = 0.66
	prop.specular_color.r = 0.08
	prop.specular_color.g = 0.07
	prop.specular_color.b = 0.06
	prop.emissive_color.r = 0.0
	prop.emissive_color.g = 0.0
	prop.emissive_color.b = 0.0
	prop.glossiness = 6.0


def clone_static_props(template_shape):
	props = []
	for src in template_shape.properties:
		p = clone_block(src)
		if isinstance(p, N.NiMaterialProperty):
			make_matte_rope_material(p)
		if isinstance(p, N.BSShaderPPLightingProperty):
			ts = clone_block(p.texture_set)
			ts.textures[0] = DIFFUSE_REL.encode('ascii')
			ts.textures[1] = NORMAL_REL.encode('ascii')
			p.texture_set = ts
		props.append(p)
	return props


def build_coiled_lasso_nif(static_template_path):
	"""Coiled cowboy lasso prop & equippable 1H weapon mesh."""
	tpl = load(static_template_path)
	tpl_root = tpl.roots[0]
	tpl_shape = next(b for b in tpl_root.tree() if isinstance(b, N.NiTriShape))

	#compact realistic 4-turn handheld coil centered so grip sits naturally in palm
	coil_pts = []
	turns = 4.0
	samples = 144
	for i in range(samples):
		t = i / (samples - 1)
		ang = 2.0 * math.pi * turns * t
		rad = 6.6 + 0.65 * math.sin(2.0 * math.pi * t)
		x = rad * math.cos(ang) - 6.0
		y = rad * math.sin(ang)
		z = (t - 0.5) * 4.4 + 0.25 * math.sin(ang)
		coil_pts.append((x, y, z))
	p1, n1, u1, t1 = sweep_tube(coil_pts, radius=0.62, sides=8, closed=False)

	#binding wrap around palm grip side of coil
	wrap_pts = []
	for i in range(36):
		ang = 2.0 * math.pi * 2.0 * i / 35.0
		x = 0.6 + 1.55 * math.cos(ang)
		y = -1.2 + 2.4 * (i / 35.0)
		z = 2.8 * math.sin(ang)
		wrap_pts.append((x, y, z))
	p2, n2, u2, t2 = sweep_tube(wrap_pts, radius=0.46, sides=6, closed=False)

	positions = np.vstack([p1, p2])
	normals = np.vstack([n1, n2])
	uvs = np.vstack([u1, u2])
	tris = np.vstack([t1, t2 + len(p1)])

	#reuse template header, BSXFlags, and collision object for safe world drops
	data = load(static_template_path)
	root = data.roots[0]
	root.name = b'DrvCowboyLasso'
	for child in list(root.children):
		if isinstance(child, N.NiTriShape):
			root.remove_child(child)
	props = clone_static_props(tpl_shape)
	mesh = Mesh('CowboyLassoCoil', positions, normals, None, uvs, tris, props)
	shape = make_shape('CowboyLassoCoil', mesh)
	root.add_child(shape)

	out_path = MESH_DIR / 'cowboy_lasso.nif'
	out_path.parent.mkdir(parents=True, exist_ok=True)
	with out_path.open('wb') as f:
		data.write(f)
	return out_path, len(positions), len(tris)


def build_loop_nif(static_template_path):
	"""Standalone scalable torus loop + honda knot for twirling, flying, cinching, and hogtying."""
	tpl = load(static_template_path)
	tpl_shape = next(b for b in tpl.roots[0].tree() if isinstance(b, N.NiTriShape))

	segs = 32
	ring_pts = [(16.0 * math.cos(2.0 * math.pi * i / segs),
		16.0 * math.sin(2.0 * math.pi * i / segs), 0.0) for i in range(segs)]
	p1, n1, u1, t1 = sweep_tube(ring_pts, radius=0.88, sides=8, closed=True)

	#honda knot collar at (0, -16, 0) where the main rope feeds into the loop
	knot_pts = [
		(0.0, -17.6, 0.0),
		(0.0, -16.2, 0.0),
		(0.0, -14.8, 0.0),
	]
	p2, n2, u2, t2 = sweep_tube(knot_pts, radius=1.25, sides=8, closed=False)

	positions = np.vstack([p1, p2])
	normals = np.vstack([n1, n2])
	uvs = np.vstack([u1, u2])
	tris = np.vstack([t1, t2 + len(p1)])

	data = load(static_template_path)
	root = N.NiNode()
	root.name = b'LassoLoopRoot'
	root.flags = 14
	root.scale = 1.0
	set_rows(root, np.eye(3))
	props = clone_static_props(tpl_shape)
	mesh = Mesh('LassoLoopShape', positions, normals, None, uvs, tris, props)
	shape = make_shape('LassoLoopShape', mesh)
	shape.data.radius = 200.0
	root.add_child(shape)
	data.roots = [root]

	out_path = MESH_DIR / 'cowboy_lasso_loop.nif'
	with out_path.open('wb') as f:
		data.write(f)
	return out_path, len(positions), len(tris)


def build_rope_segment_nif(static_template_path):
	"""Standalone static non-skinned 15u braided rope tile along +Z for gapless tiled polyline rendering."""
	tpl = load(static_template_path)
	tpl_shape = next(b for b in tpl.roots[0].tree() if isinstance(b, N.NiTriShape))

	#15u length along local +Z (-7.5..+7.5), radius 0.95 with slightly tapered ends for seamless overlap
	z_samples = [-7.5, -6.2, -2.5, 2.5, 6.2, 7.5]
	r_samples = [0.76, 0.95, 0.95, 0.95, 0.95, 0.76]
	sides = 8
	positions, normals, uvs, tris = [], [], [], []
	for ring_i, (z, rad) in enumerate(zip(z_samples, r_samples)):
		v_coord = (z + 7.5) * 0.14
		for s in range(sides + 1):
			ang = 2.0 * math.pi * s / sides
			ca, sa = math.cos(ang), math.sin(ang)
			positions.append((ca * rad, sa * rad, z))
			normals.append((ca, sa, 0.0))
			uvs.append((s / sides, v_coord))

	stride = sides + 1
	for k in range(len(z_samples) - 1):
		r0 = k * stride
		r1 = (k + 1) * stride
		for s in range(sides):
			a, b = r0 + s, r0 + s + 1
			c, d = r1 + s, r1 + s + 1
			tris.append((a, b, d))
			tris.append((a, d, c))

	data = load(static_template_path)
	root = N.NiNode()
	root.name = b'LassoRopeSegRoot'
	root.flags = 14
	root.scale = 1.0
	set_rows(root, np.eye(3))
	props = clone_static_props(tpl_shape)
	mesh = Mesh('LassoRopeSegShape', np.array(positions), np.array(normals), None,
		np.array(uvs), np.array(tris), props)
	shape = make_shape('LassoRopeSegShape', mesh)
	shape.data.radius = 200.0
	root.add_child(shape)
	data.roots = [root]

	out_path = MESH_DIR / 'cowboy_lasso_rope.nif'
	with out_path.open('wb') as f:
		data.write(f)
	return out_path, len(positions), len(tris)


def build_cuff_nif(static_template_path):
	"""Tight 3-turn oval rope wrap + tucked knot for hogtie chest, wrist, and ankle bindings."""
	tpl = load(static_template_path)
	tpl_shape = next(b for b in tpl.roots[0].tree() if isinstance(b, N.NiTriShape))

	#3 snug helical turns: wider along local X (bodyRight) than Y (bodyBack) so wraps hug torsos, wrists, and ankles
	turns = 3.0
	samples = 96
	rx, ry = 10.0, 6.8
	wrap_pts = []
	for i in range(samples):
		t = i / (samples - 1)
		ang = 2.0 * math.pi * turns * t
		rad_mod = 1.0 + 0.04 * math.sin(2.0 * math.pi * t)
		x = rx * rad_mod * math.cos(ang)
		y = ry * rad_mod * math.sin(ang)
		z = (t - 0.5) * 4.2
		wrap_pts.append((x, y, z))
	p1, n1, u1, t1 = sweep_tube(wrap_pts, radius=0.86, sides=8, closed=False, uv_v_scale=0.16)

	#compact cross-cinch knot tucked cleanly against the back (+Y) of the wrap
	knot_pts = []
	for i in range(28):
		t = i / 27.0
		ang = 2.0 * math.pi * 1.5 * t
		x = (t - 0.5) * 2.6 + 0.65 * math.cos(ang)
		y = ry + 0.55 + 0.85 * math.sin(ang)
		z = 2.35 * math.cos(ang)
		knot_pts.append((x, y, z))
	p2, n2, u2, t2 = sweep_tube(knot_pts, radius=0.68, sides=6, closed=False, uv_v_scale=0.18)

	positions = np.vstack([p1, p2])
	normals = np.vstack([n1, n2])
	uvs = np.vstack([u1, u2])
	tris = np.vstack([t1, t2 + len(p1)])

	data = load(static_template_path)
	root = N.NiNode()
	root.name = b'LassoCuffRoot'
	root.flags = 14
	root.scale = 1.0
	set_rows(root, np.eye(3))
	props = clone_static_props(tpl_shape)
	mesh = Mesh('LassoCuffShape', positions, normals, None, uvs, tris, props)
	shape = make_shape('LassoCuffShape', mesh)
	shape.data.radius = 200.0
	root.add_child(shape)
	data.roots = [root]

	out_path = MESH_DIR / 'cowboy_lasso_cuff.nif'
	with out_path.open('wb') as f:
		data.write(f)
	return out_path, len(positions), len(tris)


def biquad_bandpass(sig, sr, fc, q):
	"""Simple vectorized-friendly FFT bandpass for clean foley shaping."""
	n = len(sig)
	freqs = np.fft.rfftfreq(n, 1.0 / sr)
	spec = np.fft.rfft(sig)
	bw = max(fc / max(q, 0.2), 40.0)
	resp = np.exp(-0.5 * ((freqs - fc) / bw) ** 2)
	return np.fft.irfft(spec * resp, n=n)


def write_wav_mono(path, samples, sr=44100):
	path.parent.mkdir(parents=True, exist_ok=True)
	peak = float(np.max(np.abs(samples)))
	if peak > 1e-6:
		samples = samples * (0.86 / peak)
	pcm = np.clip(samples * 32767.0, -32768, 32767).astype('<i2')
	with wave.open(str(path), 'wb') as w:
		w.setnchannels(1)
		w.setsampwidth(2)
		w.setframerate(sr)
		w.writeframes(pcm.tobytes())
	return path, len(pcm)


def build_foley_audio():
	"""Synthesize crisp 16-bit mono 44.1kHz cowboy rope foley cues."""
	sr = 44100
	rng = np.random.default_rng(0x7A550)
	out = {}

	#1. lasso_whirl.wav: rhythmic overhead spinning rope air whoosh (0.48s)
	t = np.arange(int(sr * 0.48)) / sr
	noise = rng.normal(0.0, 1.0, len(t))
	low = biquad_bandpass(noise, sr, 420.0, 1.4)
	mid = biquad_bandpass(noise, sr, 1050.0, 1.8)
	env = np.sin(math.pi * t / t[-1]) ** 1.35
	doppler = 0.55 + 0.45 * np.sin(2.0 * math.pi * 2.1 * t - 0.6)
	whirl = (low * 0.65 + mid * 0.45 * doppler) * env
	out['lasso_whirl.wav'] = write_wav_mono(SOUND_DIR / 'lasso_whirl.wav', whirl, sr)

	#2. lasso_throw.wav: sharp wrist whip + fast rope uncoil whoosh (0.52s)
	t = np.arange(int(sr * 0.52)) / sr
	noise = rng.normal(0.0, 1.0, len(t))
	whoosh = biquad_bandpass(noise, sr, 780.0, 1.1) * np.exp(-5.5 * np.abs(t - 0.14))
	crack = biquad_bandpass(noise, sr, 2400.0, 1.6) * np.exp(-38.0 * np.maximum(t - 0.09, 0.0)) * (t >= 0.09)
	tail = biquad_bandpass(noise, sr, 1450.0, 2.2) * np.exp(-6.0 * t) * 0.35
	throw = (whoosh * 1.1 + crack * 0.9 + tail) * np.minimum(t / 0.015, 1.0)
	out['lasso_throw.wav'] = write_wav_mono(SOUND_DIR / 'lasso_throw.wav', throw, sr)

	#3. lasso_catch.wav: taut hemp cinch + leather/cloth grab (0.42s)
	t = np.arange(int(sr * 0.42)) / sr
	noise = rng.normal(0.0, 1.0, len(t))
	thump = np.sin(2.0 * math.pi * (145.0 * np.exp(-9.0 * t) + 55.0) * t) * np.exp(-16.0 * t)
	cinch = biquad_bandpass(noise, sr, 1250.0, 1.9) * np.exp(-10.0 * np.maximum(t - 0.04, 0.0)) * (t >= 0.03)
	creak = biquad_bandpass(noise, sr, 520.0, 3.0) * (0.5 + 0.5 * np.sin(2.0 * math.pi * 24.0 * t)) * np.exp(-8.5 * t)
	catch = thump * 0.85 + cinch * 0.95 + creak * 0.55
	out['lasso_catch.wav'] = write_wav_mono(SOUND_DIR / 'lasso_catch.wav', catch, sr)

	#4. lasso_snap.wav: strained rope groan + sharp pop snap (0.46s)
	t = np.arange(int(sr * 0.46)) / sr
	noise = rng.normal(0.0, 1.0, len(t))
	strain = biquad_bandpass(noise, sr, 680.0, 3.5) * np.clip(t / 0.14, 0.0, 1.0) * (t < 0.16)
	pop = (biquad_bandpass(noise, sr, 1900.0, 0.9) * 1.4
		+ np.sin(2.0 * math.pi * 320.0 * t) * 0.7) * np.exp(-42.0 * np.maximum(t - 0.15, 0.0)) * (t >= 0.15)
	whip_tail = biquad_bandpass(noise, sr, 950.0, 1.5) * np.exp(-11.0 * np.maximum(t - 0.17, 0.0)) * (t >= 0.17) * 0.5
	snap = strain * 0.55 + pop + whip_tail
	out['lasso_snap.wav'] = write_wav_mono(SOUND_DIR / 'lasso_snap.wav', snap, sr)

	#5. lasso_hogtie.wav: double hemp wrap & tight cinch pull (0.68s)
	t = np.arange(int(sr * 0.68)) / sr
	noise = rng.normal(0.0, 1.0, len(t))
	w1 = np.exp(-14.0 * np.abs(t - 0.12))
	w2 = np.exp(-14.0 * np.abs(t - 0.36))
	w3 = np.exp(-18.0 * np.abs(t - 0.54))
	rub = biquad_bandpass(noise, sr, 1100.0, 1.8) * (w1 * 0.8 + w2 * 0.95 + w3 * 0.7)
	tight = biquad_bandpass(noise, sr, 480.0, 2.8) * (w1 * 0.5 + w2 * 0.7 + w3 * 0.9)
	hogtie = rub + tight * 0.8
	out['lasso_hogtie.wav'] = write_wav_mono(SOUND_DIR / 'lasso_hogtie.wav', hogtie, sr)

	return out


def main():
	meshes_only = '--meshes-only' in sys.argv
	static_tpl = MESH_DIR / 'car_repair_tools.nif'
	if meshes_only:
		cuff = build_cuff_nif(static_tpl)
		print('cuff mesh:', cuff[0].name, cuff[1:])
		return
	d_info, n_info = build_rope_textures()
	i_info = build_pipboy_icon()
	coil = build_coiled_lasso_nif(static_tpl)
	loop = build_loop_nif(static_tpl)
	rope = build_rope_segment_nif(static_tpl)
	cuff = build_cuff_nif(static_tpl)
	audio = build_foley_audio()
	print('textures:', d_info, n_info)
	print('icon:', i_info)
	print('meshes:', coil[1:], loop[1:], rope[1:], cuff[1:])
	print('audio:', {k: v[1] for k, v in audio.items()})


if __name__ == '__main__':
	main()
