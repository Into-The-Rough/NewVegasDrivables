"""Build the retro-military riveted-steel & olive-canvas hang glider NIFs, faction liveries, wreck and folded carry mesh.

usage: python3 tools/build_hang_glider.py [--export-render assets/work/hang_glider/render_geometry.json]
needs: tools/make_hang_glider_textures.py and tools/compile_texture_manifest.sh assets/work/hang_glider/textures_png

facing +x forward, +y port/left, +z up; 1 m = 70 units; ground at z = 0 under the twin A-frame caster wheels
and rear keel skid. rigs into hoverbike_onebody.nif (BSFadeNode > Bip01 > Base > RotControl > Body).
"""
import argparse
import hashlib
import io
import json
import math
import time
from pathlib import Path

if not hasattr(time, "clock"):
	time.clock = time.perf_counter

import numpy as np
from PIL import Image, ImageDraw
from pyffi.formats.nif import NifFormat as N
from scipy.spatial import ConvexHull

from build_vertibird_onebody import load, find, make_node
from build_phys_proxy import convex_shape, set_mass_properties

ROOT = Path(__file__).resolve().parents[1]
RIG = ROOT / "mod/meshes/drivables/hoverbike/hoverbike_onebody.nif"
CLUTTER_DONOR = ROOT / "mod/meshes/drivables/clutter/car_repair_tools.nif"
OUT = ROOT / "mod/meshes/drivables/hang_glider"
CLUTTER_OUT = ROOT / "mod/meshes/drivables/clutter/hang_glider.nif"
ICON_PNG = ROOT / "assets/work/hang_glider/hang_glider_icon.png"

KHK = 7.0
MASS = 42.0
HALF_SPAN = 320.0
TEX = "textures\\drivables\\"
LIVERIES = ("ncr", "legion", "brotherhood")

#rib stations on each half-wing matching make_hang_glider_textures.py RIB_US
RIB_HALF_YS = (0.0, 54.0, 114.0, 178.0, 246.0, 316.0)

#streamer ribbon hanging off kingpost apex
STREAMER_SEGMENTS = 6
STREAMER_LENGTH = 10.5
STREAMER_WIDTH = (4.2, 1.4)

#hardware atlas quadrants (u0, v0, u1, v1) matching make_hang_glider_textures.py
UV_GRIP = (0.03, 0.03, 0.47, 0.47)
UV_CABLE = (0.53, 0.03, 0.97, 0.47)
UV_TIRE = (0.03, 0.53, 0.47, 0.97)
UV_HARNESS = (0.53, 0.53, 0.97, 0.97)


def bay_phase(abs_y):
	"""Return u_bay in [0, 1] between the enclosing chordwise ribs."""
	for a, b in zip(RIB_HALF_YS[:-1], RIB_HALF_YS[1:]):
		if abs_y <= b + 1e-6:
			return float(np.clip((abs_y - a) / max(b - a, 1e-6), 0.0, 1.0))
	return 0.0


def wing_le(y):
	t = min(abs(y) / HALF_SPAN, 1.0)
	x = 148.0 - 196.0 * t
	z = 116.0 - 10.0 * (t ** 1.25)
	return np.array([x, float(y), z], float)


def wing_te(y, include_scallop=True):
	ay = abs(y)
	t = min(ay / HALF_SPAN, 1.0)
	#root trailing edge at -74, sweeping to -118 at wingtips
	x = -74.0 - 44.0 * (t ** 1.08)
	if include_scallop and ay < RIB_HALF_YS[-1]:
		u_bay = bay_phase(ay)
		x += 10.5 * math.sin(math.pi * u_bay) * (1.0 - 0.30 * t)
	#mild washout twist: root trailing edge sits lower than tip trailing edge
	z = 101.0 + 3.0 * (t ** 1.1)
	return np.array([x, float(y), z], float)


def wing_point(y, s, include_billow=True):
	"""Point on the cambered Rogallo delta sail at span y and chord fraction s in [0, 1]."""
	p0 = wing_le(y)
	p1 = wing_te(y, include_scallop=True)
	p = p0 * (1.0 - s) + p1 * s
	t = min(abs(y) / HALF_SPAN, 1.0)
	#airfoil camber peaks near 32% chord and tapers gently toward wingtips
	camber = 15.5 * (1.0 - 0.52 * t) * math.sin(math.pi * (s ** 0.72))
	billow = 0.0
	if include_billow and abs(y) < RIB_HALF_YS[-1]:
		u_bay = bay_phase(abs(y))
		billow = 2.6 * math.sin(math.pi * u_bay) * math.sin(math.pi * s)
	p[2] += camber + billow
	return p


def sail_uv(p):
	#u=0 port (+Y) to u=1 starboard (-Y), v=0 nose (+X) to v=1 tail (-X) so top-down text reads left-to-right
	u = 0.5 - p[1] / (2.0 * HALF_SPAN)
	v = (152.0 - p[0]) / 276.0
	return (float(np.clip(u, 0.005, 0.995)), float(np.clip(v, 0.005, 0.995)))


class MeshBuilder:
	def __init__(self):
		self.verts = []
		self.norms = []
		self.uvs = []
		self.tris = []

	def add(self, verts, norms, uvs, tris):
		base = len(self.verts)
		self.verts.extend(verts)
		self.norms.extend(norms)
		self.uvs.extend(uvs)
		self.tris.extend((base + a, base + b, base + c) for a, b, c in tris)

	def add_quad(self, p0, p1, p2, p3, uv_rect=(0, 0, 1, 1)):
		p0, p1, p2, p3 = (np.asarray(p, float) for p in (p0, p1, p2, p3))
		n = np.cross(p1 - p0, p2 - p0)
		ln = np.linalg.norm(n)
		n = n / ln if ln > 1e-8 else np.array([0.0, 0.0, 1.0])
		u0, v0, u1, v1 = uv_rect
		self.add([p0, p1, p2, p3], [n] * 4, [(u0, v0), (u1, v0), (u1, v1), (u0, v1)], [(0, 1, 2), (0, 2, 3)])

	def add_box(self, p0, p1, width, height, up_hint=(0, 0, 1), uv_rect=(0, 0, 1, 1)):
		p0, p1 = np.asarray(p0, float), np.asarray(p1, float)
		axis = p1 - p0
		length = np.linalg.norm(axis)
		if length < 1e-6:
			return
		fwd = axis / length
		up = np.asarray(up_hint, float)
		if abs(np.dot(fwd, up)) > 0.95:
			up = np.array([1.0, 0.0, 0.0])
		side = np.cross(up, fwd)
		side /= np.linalg.norm(side)
		up = np.cross(fwd, side)
		hw, hh = width * 0.5, height * 0.5
		c0 = [p0 - side * hw - up * hh, p0 + side * hw - up * hh, p0 + side * hw + up * hh, p0 - side * hw + up * hh]
		c1 = [p1 - side * hw - up * hh, p1 + side * hw - up * hh, p1 + side * hw + up * hh, p1 - side * hw + up * hh]
		#4 sides + 2 caps (outward CCW winding)
		self.add_quad(c0[0], c0[1], c1[1], c1[0], uv_rect)
		self.add_quad(c0[1], c0[2], c1[2], c1[1], uv_rect)
		self.add_quad(c0[2], c0[3], c1[3], c1[2], uv_rect)
		self.add_quad(c0[3], c0[0], c1[0], c1[3], uv_rect)
		self.add_quad(c0[3], c0[2], c0[1], c0[0], uv_rect)
		self.add_quad(c1[0], c1[1], c1[2], c1[3], uv_rect)

	def add_tube(self, p0, p1, r0, r1=None, sides=10, cap=True, uv_rect=(0, 0, 1, 1), v_repeat=1.0):
		if r1 is None:
			r1 = r0
		p0, p1 = np.asarray(p0, float), np.asarray(p1, float)
		axis = p1 - p0
		length = np.linalg.norm(axis)
		if length < 1e-6:
			return
		fwd = axis / length
		ref = np.array([0.0, 0.0, 1.0]) if abs(fwd[2]) < 0.9 else np.array([1.0, 0.0, 0.0])
		u_vec = np.cross(ref, fwd)
		u_vec /= np.linalg.norm(u_vec)
		v_vec = np.cross(fwd, u_vec)
		u0, v0, u1, v1 = uv_rect
		verts, norms, uvs, tris = [], [], [], []
		for ring_idx, (c, r, vr) in enumerate(((p0, r0, v0), (p1, r1, v0 + (v1 - v0) * v_repeat))):
			for i in range(sides + 1):
				ang = 2.0 * math.pi * i / sides
				d = u_vec * math.cos(ang) + v_vec * math.sin(ang)
				verts.append(c + d * r)
				norms.append(d)
				uvs.append((u0 + (u1 - u0) * (i / sides), vr))
		stride = sides + 1
		for i in range(sides):
			a, b = i, i + 1
			c, d = stride + i, stride + i + 1
			tris.append((a, c, d))
			tris.append((a, d, b))
		self.add(verts, norms, uvs, tris)
		if cap:
			for c_pt, r, n_dir, flip in ((p0, r0, -fwd, True), (p1, r1, fwd, False)):
				cv = [c_pt]
				cn = [n_dir]
				cu = [((u0 + u1) * 0.5, (v0 + v1) * 0.5)]
				ct = []
				for i in range(sides):
					ang = 2.0 * math.pi * i / sides
					d = u_vec * math.cos(ang) + v_vec * math.sin(ang)
					cv.append(c_pt + d * r)
					cn.append(n_dir)
					cu.append((u0 + (u1 - u0) * (0.5 + 0.4 * math.cos(ang)), v0 + (v1 - v0) * (0.5 + 0.4 * math.sin(ang))))
				for i in range(sides):
					nxt = 1 + (i + 1) % sides
					cur = 1 + i
					ct.append((0, nxt, cur) if flip else (0, cur, nxt))
				self.add(cv, cn, cu, ct)

	def add_wheel(self, center, axis, radius, width, sides=18, tire_uv=UV_TIRE):
		"""Rubber tire drum with recessed beveled sidewalls."""
		center = np.asarray(center, float)
		axis = np.asarray(axis, float)
		axis /= np.linalg.norm(axis)
		ref = np.array([1.0, 0.0, 0.0]) if abs(axis[0]) < 0.9 else np.array([0.0, 0.0, 1.0])
		u_vec = np.cross(ref, axis)
		u_vec /= np.linalg.norm(u_vec)
		v_vec = np.cross(axis, u_vec)
		hw = width * 0.5
		profile = [
			(-hw * 0.85, radius * 0.46),
			(-hw, radius * 0.78),
			(-hw * 0.88, radius),
			(hw * 0.88, radius),
			(hw, radius * 0.78),
			(hw * 0.85, radius * 0.46),
		]
		u0, v0, u1, v1 = tire_uv
		verts, norms, uvs, tris = [], [], [], []
		n_prof = len(profile)
		for pi, (ax_off, rad) in enumerate(profile):
			for i in range(sides + 1):
				ang = 2.0 * math.pi * i / sides
				d = u_vec * math.cos(ang) + v_vec * math.sin(ang)
				verts.append(center + axis * ax_off + d * rad)
				#approximate smooth radial + side normal
				n = d * (1.0 if 1 <= pi <= 4 else 0.5) + axis * (-0.7 if pi == 0 else (0.7 if pi == n_prof - 1 else 0.0))
				n /= np.linalg.norm(n)
				norms.append(n)
				uvs.append((u0 + (u1 - u0) * (pi / (n_prof - 1)), v0 + (v1 - v0) * (i / sides)))
		stride = sides + 1
		for pi in range(n_prof - 1):
			for i in range(sides):
				a = pi * stride + i
				b = a + 1
				c = a + stride
				d = c + 1
				tris.append((a, b, d))
				tris.append((a, d, c))
		self.add(verts, norms, uvs, tris)

	def to_arrays(self):
		return (
			np.asarray(self.verts, float),
			np.asarray(self.norms, float),
			np.asarray(self.uvs, float),
			np.asarray(self.tris, int),
		)


def smooth_normals(verts, tris):
	verts = np.asarray(verts, float)
	norms = np.zeros_like(verts)
	for a, b, c in tris:
		n = np.cross(verts[b] - verts[a], verts[c] - verts[a])
		norms[a] += n
		norms[b] += n
		norms[c] += n
	lens = np.linalg.norm(norms, axis=1, keepdims=True)
	return norms / np.maximum(lens, 1e-8)


def build_sail_mesh():
	"""Cambered double-sided delta sail with exact span stations on every rib + 4 sub-stations per bay."""
	half_ys = []
	for a, b in zip(RIB_HALF_YS[:-1], RIB_HALF_YS[1:]):
		for k in range(5):
			half_ys.append(a + (b - a) * (k / 5.0))
	half_ys.append(RIB_HALF_YS[-1])
	half_ys.append(HALF_SPAN)
	ys = [-y for y in reversed(half_ys[1:])] + half_ys
	ss = np.linspace(0.025, 1.0, 14)

	verts, uvs, tris = [], [], []
	ny, ns = len(ys), len(ss)
	for y in ys:
		for s in ss:
			p = wing_point(y, float(s), include_billow=True)
			verts.append(p)
			uvs.append(sail_uv(p))
	for iy in range(ny - 1):
		for is_ in range(ns - 1):
			a = iy * ns + is_
			b = a + 1
			c = (iy + 1) * ns + is_
			d = c + 1
			#outward normal points +Z (top of wing)
			tris.append((a, b, d))
			tris.append((a, d, c))
	verts = np.asarray(verts, float)
	norms = smooth_normals(verts, tris)
	return verts, norms, np.asarray(uvs, float), np.asarray(tris, int)


def build_leading_edge_and_ribs():
	"""Riveted D-channel steel leading edge fairings, bolted nose gusset, and 11 chordwise steel ribs."""
	mb = MeshBuilder()

	#1. Contoured D-section riveted steel leading-edge shell on both port (+y) and starboard (-y) wings
	n_span = 26
	#local profile offsets (back_along_chord, z_offset) wrapping tightly around leading edge
	d_profile = [
		(22.0, -2.2),
		(11.0, -3.6),
		(3.0, -3.5),
		(-1.8, -1.6),
		(-3.2, 0.2),
		(-1.8, 2.2),
		(3.0, 4.0),
		(11.0, 4.4),
		(22.0, 3.0),
	]
	n_prof = len(d_profile)
	for side in (-1.0, 1.0):
		verts, uvs, tris = [], [], []
		for i in range(n_span + 1):
			t = i / n_span
			y = side * HALF_SPAN * t
			p_le = wing_le(y)
			p_te = wing_te(y, include_scallop=False)
			chord = p_te - p_le
			chord_len = np.linalg.norm(chord)
			chord_dir = chord / max(chord_len, 1e-6)
			scale = 1.0 - 0.36 * t
			for pi, (back, dz) in enumerate(d_profile):
				#follow local sail camber along the wrap distance back from leading edge
				s_local = np.clip((back * scale) / max(chord_len, 1.0), 0.0, 0.28)
				if back > 0:
					base_pt = wing_point(y, s_local, include_billow=False)
					pt = base_pt + np.array([0.0, 0.0, dz * scale])
				else:
					pt = p_le + chord_dir * (back * scale) + np.array([0.0, 0.0, dz * scale])
				verts.append(pt)
				uvs.append((t * 4.0, pi / (n_prof - 1)))
		for i in range(n_span):
			for pi in range(n_prof - 1):
				a = i * n_prof + pi
				b = a + 1
				c = a + n_prof
				d = c + 1
				if side > 0:
					tris.append((a, c, d))
					tris.append((a, d, b))
				else:
					tris.append((a, d, c))
					tris.append((a, b, d))
		norms = smooth_normals(verts, tris)
		mb.add(verts, norms, uvs, tris)
		#flush beveled tip cap tucked cleanly inside the swept leading-edge end
		tip_y = side * (HALF_SPAN - 2.0)
		p_tip_le = wing_le(tip_y)
		mb.add_box(p_tip_le + np.array([-1.0, 0.0, 0.3]), p_tip_le + np.array([-14.0, 0.0, 0.6]), 3.8, 4.4, uv_rect=(0, 0, 0.4, 0.25))

	#2. Heavy bolted steel nose fairing / gusset plate capping the apex (x = +116..+155)
	nose_p0 = np.array([154.5, 0.0, 115.0])
	nose_p1 = np.array([112.0, 0.0, 121.0])
	mb.add_box(nose_p0, nose_p1, 14.0, 8.8, uv_rect=(0.0, 0.0, 0.5, 0.25))
	#angled twin steel cheek gussets clamping the left & right leading edges at the nose
	for side in (-1.0, 1.0):
		p_in = np.array([148.0, side * 4.0, 116.5])
		p_out = wing_le(side * 58.0) + np.array([-10.0, 0.0, 2.2])
		mb.add_box(p_in, p_out, 11.5, 5.4, uv_rect=(0.0, 0.25, 0.6, 0.5))
		#bolt bosses on the cheek gusset
		for f in (0.2, 0.5, 0.8):
			bp = p_in * (1 - f) + p_out * f
			mb.add_tube(bp + np.array([0, 0, 1.8]), bp + np.array([0, 0, 4.0]), 1.3, 1.0, sides=6, uv_rect=(0, 0, 0.2, 0.2))
	#front steel tow-shackle ring at the very nose tip
	mb.add_tube(np.array([153.5, -2.5, 114.5]), np.array([159.0, -2.5, 114.5]), 0.8, 0.8, sides=6, uv_rect=(0, 0, 0.2, 0.2))
	mb.add_tube(np.array([153.5, 2.5, 114.5]), np.array([159.0, 2.5, 114.5]), 0.8, 0.8, sides=6, uv_rect=(0, 0, 0.2, 0.2))
	mb.add_tube(np.array([159.0, -2.5, 114.5]), np.array([159.0, 2.5, 114.5]), 0.85, 0.85, sides=6, uv_rect=(0, 0, 0.2, 0.2))

	#3. Bolted chordwise steel wing ribs / battens (center dorsal spine + 5 symmetric pairs)
	rib_ys = [0.0]
	for ry in RIB_HALF_YS[1:]:
		rib_ys.extend((-ry, ry))
	for ry in rib_ys:
		is_center = abs(ry) < 1e-3
		is_tip = abs(abs(ry) - RIB_HALF_YS[-1]) < 1.0
		w_rib = 5.4 if is_center else (4.2 if is_tip else 3.4)
		h_rib = 4.8 if is_center else (4.0 if is_tip else 3.4)
		ss = np.linspace(0.04, 1.01, 13)
		pts = [wing_point(ry, float(s), include_billow=False) for s in ss]
		for a, b in zip(pts[:-1], pts[1:]):
			#slight upward offset so rib proudly caps upper & underside of sail
			mb.add_box(a + np.array([0, 0, 0.5]), b + np.array([0, 0, 0.5]), w_rib, h_rib, uv_rect=(0.0, 0.5, 0.5, 0.75))
		#raised bolted flange clamp at the leading-edge junction and trailing-edge clip
		mb.add_box(pts[0] + np.array([3.5, 0, 0.8]), pts[1] + np.array([0, 0, 0.8]), w_rib * 1.75, h_rib * 1.25, uv_rect=(0.5, 0.0, 0.9, 0.25))
		mb.add_box(pts[-2] + np.array([0, 0, 0.4]), pts[-1] + np.array([-3.0, 0, 0.4]), w_rib * 1.35, h_rib * 1.05, uv_rect=(0.5, 0.25, 0.8, 0.5))
		#visible bolt heads along the rib top
		for idx in (2, 5, 8, 11):
			bp = pts[idx]
			mb.add_tube(bp + np.array([0, 0, h_rib * 0.5]), bp + np.array([0, 0, h_rib * 0.5 + 1.4]), 1.15, 0.95, sides=6, uv_rect=(0, 0, 0.2, 0.2))

	return mb.to_arrays()


def build_frame():
	"""Welded tubular steel keel, internal crossbar, kingpost mast, A-frame trapeze, rear struts, wheel hubs and tail skid."""
	mb = MeshBuilder()

	#central structural keel tube under the wing
	mb.add_tube((142.0, 0.0, 112.5), (-80.0, 0.0, 99.0), 2.5, 2.2, sides=10, uv_rect=(0, 0, 0.5, 1.0), v_repeat=3.0)
	#rear keel tail end-collar
	mb.add_tube((-76.0, 0.0, 99.3), (-84.0, 0.0, 98.8), 3.1, 2.7, sides=10, uv_rect=(0.5, 0, 1.0, 0.25))

	#internal wing crossbar running under the sail from apex out to mid-span rib brackets
	for side in (-1.0, 1.0):
		p_mid = wing_point(side * 178.0, 0.34, include_billow=False) + np.array([0.0, 0.0, -3.5])
		mb.add_tube((12.0, 0.0, 116.0), p_mid, 2.2, 1.8, sides=10, uv_rect=(0, 0, 0.5, 1.0), v_repeat=2.5)
		#bolted steel junction sleeve at the crossbar-to-rib fitting
		mb.add_box(p_mid + np.array([5.0, 0.0, 0.5]), p_mid + np.array([-5.0, 0.0, 0.5]), 5.5, 4.5, uv_rect=(0.5, 0.5, 1.0, 0.75))

	#heavy welded apex hang-bracket / keel-to-A-frame gusset block
	mb.add_box((22.0, 0.0, 117.5), (2.0, 0.0, 116.5), 11.0, 9.5, uv_rect=(0.5, 0.0, 1.0, 0.5))

	#dorsal kingpost mast rising above the apex for upper landing/reflex wires + streamer mount
	mb.add_tube((12.0, 0.0, 121.0), (12.0, 0.0, 157.0), 2.0, 1.5, sides=10, uv_rect=(0, 0, 0.5, 0.5))
	mb.add_tube((12.0, 0.0, 155.0), (12.0, 0.0, 159.5), 2.6, 2.2, sides=10, uv_rect=(0.5, 0.5, 1.0, 0.75))

	#A-frame trapeze downtubes (from apex down-forward to horizontal control bar corners)
	bar_x, bar_y, bar_z = 46.0, 44.0, 26.0
	for side in (-1.0, 1.0):
		top = np.array([15.0, side * 4.5, 115.0])
		corner = np.array([bar_x, side * bar_y, bar_z])
		mb.add_tube(top, corner, 2.3, 2.2, sides=10, uv_rect=(0, 0, 0.5, 1.0), v_repeat=2.0)
		#welded corner elbow bracket
		mb.add_box(corner + np.array([-3.5, -side * 1.5, 3.0]), corner + np.array([3.5, side * 1.5, -3.0]), 6.8, 6.2, uv_rect=(0.5, 0.25, 1.0, 0.5))
		#diagonal upper stiffener strut from downtube (35% down) to nose keel
		p_down = top * 0.65 + corner * 0.35
		mb.add_tube(p_down, (72.0, side * 3.0, 114.0), 1.4, 1.4, sides=8, uv_rect=(0, 0, 0.5, 0.75))
		#rear diagonal brace from downtube corner up-aft to rear keel collar (keeps rider cockpit open!)
		mb.add_tube(corner + np.array([-2.0, 0.0, 4.0]), (-46.0, side * 3.0, 102.0), 1.55, 1.45, sides=8, uv_rect=(0, 0, 0.5, 1.0), v_repeat=2.0)

	#horizontal control basebar (y = -44..+44 at x = 46, z = 26)
	mb.add_tube((bar_x, -bar_y - 2.0, bar_z), (bar_x, bar_y + 2.0, bar_z), 2.05, 2.05, sides=12, uv_rect=(0, 0, 0.5, 1.0), v_repeat=1.5)

	#twin caster wheel steel forks, axles, and wheel hub discs (bottom of tires at z = 0)
	axle_z = 8.0
	for side in (-1.0, 1.0):
		wy = side * bar_y
		#twin vertical fork blades straddling each tire
		for dy in (-3.4, 3.4):
			mb.add_box((bar_x, wy + dy, bar_z - 1.5), (bar_x, wy + dy, axle_z - 1.5), 3.6, 1.5, up_hint=(0, 1, 0), uv_rect=(0.5, 0.5, 1.0, 0.75))
		#compact rearward anti-tip skid-heel behind each wheel fork (keeps A-frame sleek in flight)
		mb.add_tube((bar_x, wy, bar_z - 4.0), (bar_x - 22.0, wy, 4.5), 1.35, 1.2, sides=8, uv_rect=(0, 0, 0.5, 0.75))
		mb.add_box((bar_x - 16.0, wy, 1.4), (bar_x - 28.0, wy, 1.4), 4.6, 2.2, uv_rect=(0.5, 0.5, 1.0, 0.75))
		#steel axle bolt & inner hub disc
		mb.add_tube((bar_x, wy - 4.4, axle_z), (bar_x, wy + 4.4, axle_z), 1.35, 1.35, sides=8, uv_rect=(0.5, 0.0, 1.0, 0.25))
		mb.add_tube((bar_x, wy - 2.5, axle_z), (bar_x, wy + 2.5, axle_z), 4.0, 4.0, sides=14, uv_rect=(0.5, 0.25, 1.0, 0.5))

	#steel hang-loop carabiner bracket under apex
	mb.add_tube((8.0, -2.6, 112.0), (8.0, 2.6, 112.0), 1.0, 1.0, sides=8, uv_rect=(0.5, 0, 1.0, 0.25))
	mb.add_tube((8.0, -2.6, 116.0), (8.0, -2.6, 109.0), 0.9, 0.9, sides=8, uv_rect=(0.5, 0, 1.0, 0.25))
	mb.add_tube((8.0, 2.6, 116.0), (8.0, 2.6, 109.0), 0.9, 0.9, sides=8, uv_rect=(0.5, 0, 1.0, 0.25))

	return mb.to_arrays()


def build_hardware():
	"""Wrapped control-bar grip tape, rubber caster tires, and suspended pilot harness sling."""
	mb = MeshBuilder()

	#wrapped dark grip-tape sleeves on left and right control-bar hand positions
	for side in (-1.0, 1.0):
		y0, y1 = sorted((side * 13.0, side * 35.0))
		mb.add_tube((46.0, y0, 26.0), (46.0, y1, 26.0), 2.65, 2.65, sides=12, uv_rect=UV_GRIP, v_repeat=2.0)

	#rubber caster wheel tires (radius 8.0, centered at z = 8.0 -> rests cleanly on z = 0.0)
	for side in (-1.0, 1.0):
		mb.add_wheel((46.0, side * 44.0, 8.0), (0.0, 1.0, 0.0), radius=8.0, width=4.6, sides=18, tire_uv=UV_TIRE)

	#surplus leather/canvas hang-strap & folded prone harness sling beneath the keel apex
	mb.add_box((8.0, 0.0, 111.0), (5.0, 0.0, 74.0), 3.4, 1.4, up_hint=(1, 0, 0), uv_rect=UV_HARNESS)
	#chest/waist sling cradle loop
	mb.add_box((16.0, -10.5, 72.0), (-14.0, -10.5, 67.0), 4.2, 1.8, uv_rect=UV_HARNESS)
	mb.add_box((16.0, 10.5, 72.0), (-14.0, 10.5, 67.0), 4.2, 1.8, uv_rect=UV_HARNESS)
	mb.add_box((14.0, -11.0, 72.0), (14.0, 11.0, 72.0), 5.0, 2.0, uv_rect=UV_HARNESS)
	mb.add_box((-12.0, -11.0, 67.0), (-12.0, 11.0, 67.0), 5.5, 2.0, uv_rect=UV_HARNESS)
	mb.add_tube((5.0, 0.0, 75.0), (14.0, -10.0, 72.0), 0.9, 0.9, sides=6, uv_rect=UV_HARNESS)
	mb.add_tube((5.0, 0.0, 75.0), (14.0, 10.0, 72.0), 0.9, 0.9, sides=6, uv_rect=UV_HARNESS)
	mb.add_tube((5.0, 0.0, 75.0), (-12.0, -10.0, 67.5), 0.9, 0.9, sides=6, uv_rect=UV_HARNESS)
	mb.add_tube((5.0, 0.0, 75.0), (-12.0, 10.0, 67.5), 0.9, 0.9, sides=6, uv_rect=UV_HARNESS)

	return mb.to_arrays()


def build_cables():
	"""Taut braided steel lower flying wires and upper kingpost landing/reflex wires."""
	mb = MeshBuilder()
	r_wire = 0.52
	kp_top = np.array([12.0, 0.0, 157.5])
	nose_top = np.array([144.0, 0.0, 117.5])
	nose_bot = np.array([142.0, 0.0, 112.0])
	tail_top = np.array([-76.0, 0.0, 102.5])
	tail_bot = np.array([-76.0, 0.0, 99.0])

	#upper fore-and-aft kingpost stays
	mb.add_tube(kp_top, nose_top, r_wire, r_wire, sides=6, cap=False, uv_rect=UV_CABLE, v_repeat=4.0)
	mb.add_tube(kp_top, tail_top, r_wire, r_wire, sides=6, cap=False, uv_rect=UV_CABLE, v_repeat=3.0)

	for side in (-1.0, 1.0):
		corner = np.array([46.0, side * 44.0, 26.5])
		mid_bot = wing_point(side * 178.0, 0.34, include_billow=False) + np.array([0.0, 0.0, -2.5])
		mid_top = wing_point(side * 178.0, 0.34, include_billow=False) + np.array([0.0, 0.0, 2.5])
		out_bot = wing_point(side * 284.0, 0.30, include_billow=False) + np.array([0.0, 0.0, -2.0])
		out_top = wing_point(side * 284.0, 0.30, include_billow=False) + np.array([0.0, 0.0, 2.2])
		#lower flying wires from A-frame corners
		mb.add_tube(corner, nose_bot, r_wire, r_wire, sides=6, cap=False, uv_rect=UV_CABLE, v_repeat=4.0)
		mb.add_tube(corner, tail_bot, r_wire, r_wire, sides=6, cap=False, uv_rect=UV_CABLE, v_repeat=4.0)
		mb.add_tube(corner, mid_bot, r_wire, r_wire, sides=6, cap=False, uv_rect=UV_CABLE, v_repeat=5.0)
		mb.add_tube(corner, out_bot, r_wire, r_wire, sides=6, cap=False, uv_rect=UV_CABLE, v_repeat=7.0)
		#upper landing / reflex wires from kingpost top
		mb.add_tube(kp_top, mid_top, r_wire, r_wire, sides=6, cap=False, uv_rect=UV_CABLE, v_repeat=5.0)
		mb.add_tube(kp_top, out_top, r_wire, r_wire, sides=6, cap=False, uv_rect=UV_CABLE, v_repeat=7.0)

	return mb.to_arrays()


def build_folded_parts():
	"""Compact strapped carryable military hang-glider pack (rolled sail + exposed steel nose/tubes + leather straps)."""
	#axis along X (-82..+82), resting centered on z = 0..19
	zc = 9.5
	sail_mb = MeshBuilder()
	#slightly tapered rolled olive canvas sail bag
	stations = [
		(-72.0, 7.2),
		(-58.0, 9.2),
		(-22.0, 9.8),
		(22.0, 9.5),
		(58.0, 8.6),
		(70.0, 6.4),
	]
	sides = 16
	verts, norms, uvs, tris = [], [], [], []
	for si, (x, r) in enumerate(stations):
		v = si / (len(stations) - 1)
		for i in range(sides + 1):
			ang = 2.0 * math.pi * i / sides
			#slight organic ripple so it reads like rolled heavy duck, not a machine cylinder
			rad = r * (1.0 + 0.04 * math.sin(ang * 3.0 + si * 1.1))
			dy, dz = math.cos(ang), math.sin(ang)
			verts.append(np.array([x, dy * rad, zc + dz * rad]))
			norms.append(np.array([0.0, dy, dz]))
			uvs.append((0.15 + 0.70 * (i / sides), 0.12 + 0.76 * v))
	stride = sides + 1
	for si in range(len(stations) - 1):
		for i in range(sides):
			a = si * stride + i
			b = a + 1
			c = a + stride
			d = c + 1
			tris.append((a, c, d))
			tris.append((a, d, b))
	sail_mb.add(verts, norms, uvs, tris)
	#end caps of canvas roll
	sail_mb.add_tube((-73.0, 0, zc), (-71.5, 0, zc), 5.5, 7.2, sides=16, uv_rect=(0.2, 0.2, 0.8, 0.8))
	sail_mb.add_tube((69.5, 0, zc), (71.5, 0, zc), 6.4, 4.8, sides=16, uv_rect=(0.2, 0.2, 0.8, 0.8))

	steel_mb = MeshBuilder()
	#exposed riveted steel nose fairing cone at +x end and bundled tube tips at -x end
	steel_mb.add_tube((68.0, 0, zc), (83.0, 0, zc), 5.6, 2.4, sides=12, uv_rect=(0, 0, 0.5, 0.5))
	for dy, dz in ((-3.0, 2.2), (3.0, 2.2), (0.0, -2.8)):
		steel_mb.add_tube((-70.0, dy, zc + dz), (-83.0, dy, zc + dz), 1.8, 1.7, sides=8, uv_rect=(0, 0, 0.5, 0.5))
	#folded control basebar strapped neatly along the side
	steel_mb.add_tube((-46.0, 10.8, zc + 0.5), (46.0, 10.8, zc + 0.5), 1.8, 1.8, sides=10, uv_rect=(0, 0, 0.5, 1.0))
	#small folded caster wheel hubs peeking at the basebar ends
	for sx in (-44.0, 44.0):
		steel_mb.add_tube((sx, 10.8, zc - 2.0), (sx, 10.8, zc + 3.0), 2.8, 2.8, sides=10, uv_rect=(0.5, 0.25, 1.0, 0.5))

	hw_mb = MeshBuilder()
	#3 leather cinch straps holding the rolled bundle tight, plus flush carry handle strap
	for sx in (-44.0, 0.0, 44.0):
		hw_mb.add_tube((sx - 2.2, 0.4, zc), (sx + 2.2, 0.4, zc), 10.4, 10.4, sides=16, uv_rect=UV_HARNESS)
	hw_mb.add_box((-44.0, 0.4, zc + 10.3), (44.0, 0.4, zc + 10.3), 3.4, 1.0, uv_rect=UV_HARNESS)
	#grip sleeves on the strapped control bar
	hw_mb.add_tube((-32.0, 10.8, zc + 0.5), (-12.0, 10.8, zc + 0.5), 2.3, 2.3, sides=10, uv_rect=UV_GRIP)
	hw_mb.add_tube((12.0, 10.8, zc + 0.5), (32.0, 10.8, zc + 0.5), 2.3, 2.3, sides=10, uv_rect=UV_GRIP)

	return sail_mb.to_arrays(), steel_mb.to_arrays(), hw_mb.to_arrays()


def deform_wreck(verts, tris):
	"""Crumple a glider mesh for hang_glider_wreck.nif: snap starboard wing, bend A-frame, settle onto z = 0."""
	v = np.array(verts, float, copy=True)
	#snap starboard wing (y < -42) downward by 34 deg and backward by 14 deg around the hinge
	mask_sb = v[:, 1] < -42.0
	if np.any(mask_sb):
		dy = v[mask_sb, 1] + 42.0
		dz = v[mask_sb, 2] - 110.0
		ang = math.radians(34.0)
		c, s = math.cos(ang), math.sin(ang)
		v[mask_sb, 1] = -42.0 + dy * c - dz * s
		v[mask_sb, 2] = 110.0 + dy * s + dz * c
		v[mask_sb, 0] += dy * 0.22
	#mild droop on outer port wing (y > 160)
	mask_pt = v[:, 1] > 160.0
	if np.any(mask_pt):
		dy = v[mask_pt, 1] - 160.0
		v[mask_pt, 2] -= 0.16 * dy
	#collapse the lower A-frame slightly aft and sideways so the nose pitches down
	low = np.clip((105.0 - v[:, 2]) / 105.0, 0.0, 1.0)
	v[:, 0] -= low * 22.0
	v[:, 1] += low * 11.0
	v[:, 2] *= 0.62
	#pitch whole wreck nose-down ~11 deg and drop lowest point to z = 0
	p_ang = math.radians(-11.0)
	cp, sp = math.cos(p_ang), math.sin(p_ang)
	x0, z0 = v[:, 0].copy(), v[:, 2].copy()
	v[:, 0] = x0 * cp - z0 * sp
	v[:, 2] = x0 * sp + z0 * cp
	#organic cloth/frame crumple ripple
	v[:, 2] += 2.2 * np.sin(v[:, 1] * 0.045) * np.cos(v[:, 0] * 0.035)
	return v, smooth_normals(v, tris)


def material(finish):
	mat = N.NiMaterialProperty()
	for c in (mat.ambient_color, mat.diffuse_color):
		c.r = c.g = c.b = 1
	spec, gloss = {"canvas": (0.06, 6), "matte": (0.14, 12), "metal": (0.62, 48)}[finish]
	mat.specular_color.r = mat.specular_color.g = mat.specular_color.b = spec
	mat.glossiness = gloss
	mat.alpha = 1
	mat.emit_multi = 1
	return mat


def shader(texture):
	sh = N.BSShaderPPLightingProperty()
	sh.shader_type = N.BSShaderType.SHADERDEFAULT
	sh.shader_flags.sf_specular = 1
	sh.shader_flags.sf_remappable_textures = 1
	sh.shader_flags.sf_z_buffer_test = 1
	sh.shader_flags_2.sf_2_z_buffer_write = 1
	sh.texture_clamp_mode = 3
	sh.environment_map_scale = 1
	ts = sh.texture_set = N.BSShaderTextureSet()
	ts.num_textures = 6
	ts.textures.update_size()
	ts.textures[0] = (TEX + texture + ".dds").encode()
	ts.textures[1] = (TEX + texture + "_n.dds").encode()
	return sh


def stencil():
	st = N.NiStencilProperty()
	st.flags = 19840
	return st


def shape(name, verts, norms, uvs, tris, props):
	s = N.NiTriShape()
	s.name = name.encode()
	s.flags = 14
	s.scale = 1
	s.rotation.set_identity()
	d = s.data = N.NiTriShapeData()
	d.num_vertices = len(verts)
	d.has_vertices = True
	d.vertices.update_size()
	for slot, p in zip(d.vertices, verts):
		slot.x, slot.y, slot.z = map(float, p)
	d.has_normals = True
	d.normals.update_size()
	for slot, n in zip(d.normals, norms):
		slot.x, slot.y, slot.z = map(float, n)
	d.num_uv_sets = 1
	d.uv_sets.update_size()
	for slot, t in zip(d.uv_sets[0], uvs):
		slot.u, slot.v = map(float, t)
	d.set_triangles([tuple(int(i) for i in t) for t in tris])
	s.num_properties = len(props)
	s.properties.update_size()
	for i, p in enumerate(props):
		s.properties[i] = p
	d.update_center_radius()
	s.update_tangent_space()
	return s


def streamer(at):
	root = make_node("##Streamer", tuple(at))
	parent = root
	for i in range(STREAMER_SEGMENTS):
		node = root if i == 0 else make_node(f"##Streamer{i}", (0, 0, -STREAMER_LENGTH))
		if i:
			parent.add_child(node)
		w0 = np.interp(i, (0, STREAMER_SEGMENTS), STREAMER_WIDTH) / 2.0
		w1 = np.interp(i + 1, (0, STREAMER_SEGMENTS), STREAMER_WIDTH) / 2.0
		v0, v1 = i / STREAMER_SEGMENTS, (i + 1) / STREAMER_SEGMENTS
		verts = np.array([(-w0, 0, 0), (w0, 0, 0), (w1, 0, -STREAMER_LENGTH), (-w1, 0, -STREAMER_LENGTH)])
		uvs = np.array([(0, v0), (1, v0), (1, v1), (0, v1)])
		node.add_child(shape(
			f"HangGliderStreamer{i}",
			verts,
			np.tile([0.0, 1.0, 0.0], (4, 1)),
			uvs,
			np.array([(0, 1, 2), (0, 2, 3)]),
			[material("canvas"), shader("hang_glider_streamer"), stencil()],
		))
		parent = node
	return root


def box_shape(centre, half):
	b = N.bhkBoxShape()
	b.material.material = 9
	b.radius = 0.1
	b.dimensions.x, b.dimensions.y, b.dimensions.z = (h / KHK for h in half)
	b.minimum_size = min(b.dimensions.x, b.dimensions.y, b.dimensions.z)
	t = N.bhkTransformShape()
	t.shape = b
	t.material.material = 9
	t.transform.set_identity()
	t.transform.m_14, t.transform.m_24, t.transform.m_34 = (c / KHK for c in centre)
	return t


def hull_shape(points, limit=48):
	points = np.asarray(points, float)
	hull = ConvexHull(points)
	ids = list(hull.vertices)
	if len(ids) > limit:
		chosen = [ids[int(np.argmax(points[ids, 2]))]]
		dist = np.linalg.norm(points[ids] - points[chosen[0]], axis=1)
		while len(chosen) < limit:
			k = int(np.argmax(dist))
			chosen.append(ids[k])
			dist = np.minimum(dist, np.linalg.norm(points[ids] - points[ids[k]], axis=1))
		ids = chosen
	sub, verts, _ = convex_shape(points[ids], 9)
	return sub, len(verts)


def set_body(rig_root, shapes, centre, inertia, mass=MASS):
	body = rig_root.collision_object.body
	ls = N.bhkListShape()
	ls.material.material = 9
	ls.num_sub_shapes = len(shapes)
	ls.sub_shapes.update_size()
	for i, s in enumerate(shapes):
		ls.sub_shapes[i] = s
	ls.num_unknown_ints = len(shapes)
	ls.unknown_ints.update_size()
	body.shape = ls
	body.mass = mass
	body.center.x, body.center.y, body.center.z, body.center.w = centre[0] / KHK, centre[1] / KHK, centre[2] / KHK, 0
	for row in range(1, 4):
		for col in range(1, 5):
			setattr(body.inertia, f"m_{row}{col}", 0)
	for i, value in enumerate(inertia, 1):
		setattr(body.inertia, f"m_{i}{i}", value)
	body.linear_damping = 0.02
	body.angular_damping = 0.35
	body.max_linear_velocity = 1068
	body.friction = 0.65
	body.restitution = 0.04
	body.quality_type = 5
	body.havok_col_filter.layer = body.havok_col_filter_copy.layer = 35


def fresh_rig(name):
	rig = load(RIG)
	root = rig.roots[0]
	root.name = name.encode()
	rot = find(root, "RotControl")
	for child in list(rot.children):
		if child:
			rot.remove_child(child)
	for child in list(root.children):
		if child and child.name != b"Bip01":
			root.remove_child(child)
	return rig, root, rot


def swap_textures(data, paths):
	swapped = 0
	for block in data.get_global_iterator():
		if isinstance(block, N.BSShaderTextureSet):
			for i, path in enumerate(block.textures):
				if path in paths:
					block.textures[i] = paths[path]
					swapped += 1
	return swapped


def write_liveries():
	base = (OUT / "hang_glider_onebody.nif").read_bytes()
	for faction in LIVERIES:
		paths = {
			(TEX + "hang_glider_sail.dds").encode(): (TEX + f"hang_glider_sail_{faction}.dds").encode(),
			(TEX + "hang_glider_sail_n.dds").encode(): (TEX + f"hang_glider_sail_{faction}_n.dds").encode(),
		}
		data = N.Data()
		data.read(io.BytesIO(base))
		assert swap_textures(data, paths) == 2, faction
		stream = io.BytesIO()
		data.write(stream)
		(OUT / f"hang_glider_{faction}.nif").write_bytes(stream.getvalue())
		#roundtrip verification
		check = N.Data()
		check.read(io.BytesIO(stream.getvalue()))
		swap_textures(check, {v: k for k, v in paths.items()})
		back = io.BytesIO()
		check.write(back)
		assert back.getvalue() == base, f"{faction}: livery changed more than sail texture"
		for path in paths.values():
			assert (ROOT / "mod" / path.decode().replace("\\", "/")).exists(), path


def inventory_icon(part_arrays, output):
	"""Crisp 128x128 white-alpha Pip-Boy silhouette icon of the swept hang glider."""
	tris_list = []
	for verts, _, _, tris in part_arrays:
		tris_list.append(verts[tris])
	triangles = np.concatenate(tris_list, axis=0)
	view = np.array([0.46, -0.58, -0.67])
	view /= np.linalg.norm(view)
	right = np.cross([0, 0, 1], view)
	right /= np.linalg.norm(right)
	up = np.cross(view, right)
	pixels = triangles @ np.array([right, -up]).T
	low = pixels.min(axis=(0, 1))
	high = pixels.max(axis=(0, 1))
	pixels = (pixels - (low + high) / 2.0) * (460.0 / max(high - low)) + 256.0
	normals = np.cross(triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0])
	normals /= np.maximum(np.linalg.norm(normals, axis=1, keepdims=True), 1e-10)
	light = -0.35 * right + 0.55 * up + 0.75 * view
	shade = (96 + 155 * np.clip(np.abs(normals @ light), 0, 1)).astype(int)
	alpha = Image.new("L", (512, 512), 0)
	draw = ImageDraw.Draw(alpha)
	for i in np.argsort(triangles.mean(axis=1) @ view):
		draw.polygon([tuple(p) for p in pixels[i]], fill=int(shade[i]))
	icon = Image.new("RGBA", (128, 128), (255, 255, 255, 0))
	icon.putalpha(alpha.resize(icon.size, Image.Resampling.LANCZOS))
	output.parent.mkdir(parents=True, exist_ok=True)
	icon.save(output)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--report", type=Path, default=OUT / "build_report.json")
	parser.add_argument("--export-render", type=Path, default=None)
	args = parser.parse_args()
	OUT.mkdir(parents=True, exist_ok=True)

	sail = build_sail_mesh()
	ribs = build_leading_edge_and_ribs()
	frame = build_frame()
	hw = build_hardware()
	cables = build_cables()

	parts = [
		("HangGliderSail", sail, "hang_glider_sail", "canvas", True),
		("HangGliderSteelWing", ribs, "hang_glider_steel", "metal", False),
		("HangGliderFrame", frame, "hang_glider_steel", "metal", False),
		("HangGliderHardware", hw, "hang_glider_hardware", "matte", False),
		("HangGliderCables", cables, "hang_glider_hardware", "metal", False),
	]

	#1. Main flyable onebody NIF
	rig, root, rot = fresh_rig("hang_glider")
	body = make_node("Body", (0, 0, 0))
	rot.add_child(body)
	for name, (v, n, uv, tr), tex, finish, dbl in parts:
		props = [material(finish), shader(tex)]
		if dbl:
			props.append(stencil())
		body.add_child(shape(name, v, n, uv, tr, props))

	#named attachment & runtime nodes
	body.add_child(make_node("LeftHandGrip", (46.0, 24.0, 26.0)))
	body.add_child(make_node("RightHandGrip", (46.0, -24.0, 26.0)))
	body.add_child(make_node("HarnessPivot", (8.0, 0.0, 115.0)))
	body.add_child(make_node("HoverSeat", (-2.0, 0.0, 68.0)))
	body.add_child(make_node("WingTrailL", (-116.0, 318.0, 103.0)))
	body.add_child(make_node("WingTrailR", (-116.0, -318.0, 103.0)))
	body.add_child(streamer((12.0, 0.0, 158.0)))

	#compound Havok collision: A-frame + wheel-skid trolley box + port/starboard wing hulls
	aframe_box = box_shape((26.0, 0.0, 58.0), (36.0, 48.0, 58.0))
	port_pts = []
	star_pts = []
	for y in np.linspace(0.0, HALF_SPAN, 9):
		for s in (0.0, 0.35, 1.0):
			p = wing_point(float(y), s, include_billow=False)
			port_pts.append(p + np.array([0.0, 0.0, 6.0]))
			port_pts.append(p + np.array([0.0, 0.0, -5.0]))
			ps = p.copy()
			ps[1] = -ps[1]
			star_pts.append(ps + np.array([0.0, 0.0, 6.0]))
			star_pts.append(ps + np.array([0.0, 0.0, -5.0]))
	port_hull, port_v = hull_shape(port_pts)
	star_hull, star_v = hull_shape(star_pts)
	set_body(root, [aframe_box, port_hull, star_hull], centre=(8.0, 0.0, 82.0), inertia=(420.0, 140.0, 520.0))

	main_nif = OUT / "hang_glider_onebody.nif"
	with main_nif.open("wb") as f:
		rig.write(f)

	#2. Faction liveries
	write_liveries()

	#3. Wreck NIF
	wrig, wroot, wrot = fresh_rig("hang_glider_wreck")
	wbody = make_node("Body", (0, 0, 0))
	wrot.add_child(wbody)
	wreck_all = []
	wreck_parts = []
	for name, (v, n, uv, tr), tex, finish, dbl in parts:
		wv, wn = deform_wreck(v, tr)
		wreck_all.append(wv)
		wreck_parts.append((name, wv, wn, uv, tr, tex, finish, dbl))
	z_min_wreck = min(float(a[:, 2].min()) for a in wreck_all)
	wreck_pts = []
	for name, wv, wn, uv, tr, tex, finish, dbl in wreck_parts:
		wv = wv.copy()
		wv[:, 2] -= z_min_wreck
		wreck_pts.append(wv)
		props = [material(finish), shader(tex)]
		if dbl:
			props.append(stencil())
		wbody.add_child(shape(name + "Wreck", wv, wn, uv, tr, props))
	w_pts = np.concatenate(wreck_pts, axis=0)
	w_hull, _ = hull_shape(w_pts, limit=48)
	w_centre = ((w_pts.min(axis=0) + w_pts.max(axis=0)) * 0.5).tolist()
	set_body(wroot, [w_hull], centre=w_centre, inertia=(320.0, 160.0, 420.0))
	wreck_nif = OUT / "hang_glider_wreck.nif"
	with wreck_nif.open("wb") as f:
		wrig.write(f)

	#4. Folded carryable clutter NIF + inventory silhouette icon
	f_sail, f_steel, f_hw = build_folded_parts()
	clutter = load(CLUTTER_DONOR)
	croot = clutter.roots[0]
	croot.name = b"DrvCarriedHangGlider"
	croot.set_children([])
	folded_defs = [
		("FoldedGliderSail", f_sail, "hang_glider_sail", "canvas"),
		("FoldedGliderSteel", f_steel, "hang_glider_steel", "metal"),
		("FoldedGliderHardware", f_hw, "hang_glider_hardware", "matte"),
	]
	folded_verts = []
	for name, (v, n, uv, tr), tex, finish in folded_defs:
		croot.add_child(shape(name, v, n, uv, tr, [material(finish), shader(tex)]))
		folded_verts.append(v)
	all_folded = np.concatenate(folded_verts, axis=0)
	cbody = croot.collision_object.body
	c_hull, c_hverts, _ = convex_shape(all_folded, 9)
	cbody.shape = c_hull
	set_mass_properties(cbody, c_hverts, 16.0)
	CLUTTER_OUT.parent.mkdir(parents=True, exist_ok=True)
	with CLUTTER_OUT.open("wb") as f:
		clutter.write(f)

	inventory_icon([sail, ribs, frame, hw], ICON_PNG)

	#5. Optional Blender preview geometry export
	if args.export_render:
		tex_root = ROOT / "assets/work/hang_glider/textures_png"

		def pack_asset(aname, item_list, sail_tex="hang_glider_sail"):
			meshes = []
			for pname, (v, _, uv, tr), tex, finish, _ in item_list:
				tname = sail_tex if tex == "hang_glider_sail" else tex
				meshes.append({
					"name": pname,
					"vertices": [[round(float(c), 4) for c in p] for p in v],
					"triangles": [[int(i) for i in t] for t in tr],
					"uv": [[round(float(u), 5), round(1.0 - float(vv), 5)] for u, vv in uv],
					"texture": str(tex_root / f"{tname}.png"),
					"normal": str(tex_root / f"{tname}_n.png"),
					"finish": finish,
				})
			return {"name": aname, "meshes": meshes}

		render_assets = [
			pack_asset("hang_glider_surplus", parts, "hang_glider_sail"),
			pack_asset("hang_glider_ncr", parts, "hang_glider_sail_ncr"),
			pack_asset("hang_glider_legion", parts, "hang_glider_sail_legion"),
			pack_asset("hang_glider_brotherhood", parts, "hang_glider_sail_brotherhood"),
			pack_asset("hang_glider_wreck", [(n, (wv - np.array([0, 0, z_min_wreck]), wn, uv, tr), tex, fin, dbl)
				for n, wv, wn, uv, tr, tex, fin, dbl in wreck_parts], "hang_glider_sail"),
			pack_asset("hang_glider_folded", [(n, arr, tex, fin, False) for n, arr, tex, fin in folded_defs], "hang_glider_sail"),
		]
		args.export_render.parent.mkdir(parents=True, exist_ok=True)
		args.export_render.write_text(json.dumps(render_assets))

	#6. Build report
	all_v = np.concatenate([p[1][0] for p in parts], axis=0)
	report = {
		"source": "procedural (tools/build_hang_glider.py)",
		"bounds_min": [round(float(x), 2) for x in all_v.min(axis=0)],
		"bounds_max": [round(float(x), 2) for x in all_v.max(axis=0)],
		"span": round(float(all_v[:, 1].max() - all_v[:, 1].min()), 2),
		"length": round(float(all_v[:, 0].max() - all_v[:, 0].min()), 2),
		"height": round(float(all_v[:, 2].max() - all_v[:, 2].min()), 2),
		"triangles": {name: len(arr[3]) for name, arr, _, _, _ in parts},
		"total_triangles": sum(len(arr[3]) for _, arr, _, _, _ in parts),
		"collision_hull_verts": {"port_wing": port_v, "starboard_wing": star_v},
		"nodes": {
			"LeftHandGrip": [46.0, 24.0, 26.0],
			"RightHandGrip": [46.0, -24.0, 26.0],
			"HarnessPivot": [8.0, 0.0, 115.0],
			"HoverSeat": [-2.0, 0.0, 68.0],
			"WingTrailL": [-116.0, 318.0, 103.0],
			"WingTrailR": [-116.0, -318.0, 103.0],
			"Streamer": [12.0, 0.0, 158.0],
		},
		"outputs": {
			path.name: hashlib.sha256(path.read_bytes()).hexdigest()[:16]
			for path in [main_nif, wreck_nif, CLUTTER_OUT] + [OUT / f"hang_glider_{f}.nif" for f in LIVERIES]
		},
	}
	args.report.write_text(json.dumps(report, indent=2) + "\n")
	print(f"built hang glider ({report['total_triangles']} tris, span={report['span']}, height={report['height']})")


if __name__ == "__main__":
	main()
