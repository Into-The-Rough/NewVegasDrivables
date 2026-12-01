"""assemble alien_craft_onebody.nif from the vanilla level saucer.

usage: python3 tools/build_alien_craft.py [--report assets/work/alien_craft/build_report.json]
needs: tools/extract_alien_craft.py, then tools/make_alien_craft_textures.py and
       tools/compile_texture_manifest.sh assets/work/alien_craft/bake for the hull sheet.

the donor is DLC05UFOCrash.nif (AlienShipCrashed 00174366), the Fallout 3 crash-site
saucer stood level at 0.64 scale. it came down nose first: the rear two thirds are
mirror-true about x -33.4, the front is not. repairs, in the donor frame (nose -y,
port +x): the starboard spine nose is rebuilt as the mirror of the port one from
y -400 forward, the crumpled front rim is snapped back onto the rear rim's turned
profile (centre -33.4 -116.3, radius 413), and the three loose parts hanging out of
the rear belly bay are dropped. the dome's shattered windscreen sheet (cracks and a
punched hole cut by alpha test) is swapped for Zeta's clear blended glass.

the hull then goes into the hoverbike onebody rig (BSFadeNode > Bip01 > Base >
RotControl > Body, a four-box list shape on the root) turned to +x forward with the
disc centre on the origin. a tripod of telescoping legs is authored with the gear
contract the plugin binds: Forward deploy and Backward retract over 3 s, Left down
hold and Right up hold, one joint list shared by all four. the deployed foot pads sit
32 below the origin, the rest gap the gear policy holds a parked or landing craft at.
the hoverbike's jet plumes ride along on the two rear nozzle clusters.
"""
import argparse
import hashlib
import json
import math
import time
from pathlib import Path

if not hasattr(time, "clock"):
	time.clock = time.perf_counter

import numpy as np
from pyffi.formats.nif import NifFormat as N
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets/work/alien_craft/source/DLC05UFOCrash.nif"
BEAM_SOURCE = ROOT / "assets/work/alien_craft/source/DLC05FXBeamMeUp.nif"
GLASS_SOURCE = ROOT / "assets/work/alien_craft/source/DLC05GlassButterCupMachineGlass.nif"
GLASS_PANE = "DLC05GlassButterCupMachineGlass:7"
RIG = ROOT / "mod/meshes/drivables/hoverbike/hoverbike_onebody.nif"
OUT = ROOT / "mod/meshes/drivables/alien_craft/alien_craft_onebody.nif"
KHK = 7.0

MIRROR_X = -33.4
DISC = (-33.4, -116.3)
RIM_RADIUS = 413.0
#donor z that lands on the onebody origin; the deployed pads then reach -32
Z0 = 110.0
#the starboard side is the crushed one end to end, so each shell takes the port side's mirror
#over its donor x band, forward of the cut in donor y (forward is -y), the cockpit left alone
NOSE_CUT = 600.0
STARBOARD_BOX = (-446.0, -33.4)
SHELL_CUT = 600.0
SHELL_BOX = (-446.0, -33.4)
COCKPIT_DONOR = ((-153.0, 87.0), (-316.0, 44.0))
#featureless stretches of each sheet that patch the capped holes, pixel boxes
PATCH_A = ((1120, 608, 1248, 736), 2048.0)
PATCH_B = ((672, 752, 736, 816), 1024.0)
#loops inside the cockpit pod are the glass seats and the skirt, they stay open
POD_BOX = ((-160.0, 200.0), 117.0, (60.0, 300.0))
THIN_CAP = 12.0
#the pod skirt's bottom rim runs a few units off the disc opening's edge, it is pulled onto it
SKIRT_SNAP = 8.0
#the crash spar: one inner part running from the rear bay up under the cockpit, starboard only.
#its centre strip is the keel the outer shell leaves open, so only what lies outside KEEL_HALF goes
DEBRIS_SPAN = (-300.0, 50.0, 160.0)
KEEL_HALF = 16.0
#bay parts hang below the belly at the rear, slightly starboard of centre
BAY_BOX = ((-140.0, -50.0), (115.0, 240.0), 275.0)
SPINE_BANDS = ((-240.0, -150.0), (85.0, 175.0))
HULL_A_DIFFUSE = b"textures\\drivables\\alien_craft_a.dds"
HULL_A_NORMAL = b"textures\\drivables\\alien_craft_a_n.dds"
HULL_A_MASK = b"textures\\drivables\\alien_craft_a_m.dds"
HULL_B_DIFFUSE = b"textures\\drivables\\alien_craft_b.dds"
HULL_B_NORMAL = b"textures\\drivables\\alien_craft_b_n.dds"
#the vanilla materials have no specular at all, bare metal wants a highlight for the new maps
HULL_SPECULAR = (0.55, 0.55, 0.5)
HULL_GLOSS = 40.0

#gear: radius and bearing (deg, +x forward, +y left) of each hip in the drive frame
LEGS = (("F", 110.0, 0.0), ("L", 306.0, 131.0), ("R", 306.0, -131.0))
SPLAY = math.radians(-15.0)
STOWED = math.radians(80.0)
TELESCOPE = 40.0
REST_GAP = 32.0
PAD_RADIUS = 26.0
PAD_DEPTH = 10.0
DURATION = 3.0
SAMPLE_HZ = 30
LEG_UV = (0.480, 0.655, 0.535, 0.710)

#drive frame, game units: (centre, half extents, yaw deg)
BOXES = (
	((0.0, 0.0, 145.0), (400.0, 205.0, 95.0), 0.0),
	((0.0, 0.0, 145.0), (400.0, 205.0, 95.0), 60.0),
	((0.0, 0.0, 145.0), (400.0, 205.0, 95.0), 120.0),
	((150.0, 0.0, 250.0), (170.0, 110.0, 60.0), 0.0),
)
NODES = (
	("HoverSeat", (154.0, 0.0, 210.0)),
	("HoverContactFL", (260.0, 60.0, -REST_GAP)),
	("HoverContactFR", (260.0, -60.0, -REST_GAP)),
	("HoverContactRL", (-200.0, 150.0, -REST_GAP)),
	("HoverContactRR", (-200.0, -150.0, -REST_GAP)),
)
#donor nozzle clusters (x, y, z): port and starboard, both pairs of three by two
JETS = (("##JetVentL", (27.6, 305.0, 282.0)), ("##JetVentR", (-93.3, 305.0, 282.0)))
JET_SCALE = 2.5
MUZZLE = (405.0, 0.0, 150.0)
#tractor beam cone under the belly: rings as (fraction of reach, radius, vertex alpha)
BEAM_REACH = 1600.0
BEAM_RINGS = ((0.0, 95.0, 0.35), (0.08, 110.0, 1.0), (0.5, 200.0, 0.75), (1.0, 300.0, 0.0))
BEAM_SIDES = 24
BEAM_SCROLL_SECONDS = 1.6
#running lights: bulbs on the rim outline, a chase that walks round the disc
#port lamp sockets on the rim band, centres in the 2048 px hull sheet: rear strip, then front strip
HULL_SHEET = 2048.0
RIM_SOCKETS_PX = tuple((110, y) for y in (110, 234, 370, 510, 644, 1246, 1366, 1486, 1610, 1730))
RIM_SOCKET_LIFT = 3.0
RIM_BULB_SIZE = 22.0
RIM_CHASE_SECONDS = 1.8
RIM_TEAL = (0.35, 1.0, 0.8)
#the warp set swaps in while boosting: same sockets, a faster chase, hotter and larger bulbs
RIM_WARP_CHASE_SECONDS = 0.6
RIM_WARP_SIZE = 1.3
RIM_WARP_COLOUR = (0.7, 1.0, 0.95)
BULB_TEXTURE = b"textures\\effects\\FXPartTinyGlowy.dds"
GLOW_TEXTURE = b"textures\\effects\\fxsoftglowspot01.dds"
BELLY_GLOW_RADIUS = 250.0
#dust and spray sample points for the vertibird wash patches, either side under the disc
WASH_HUBS = (("WashHubL", (0.0, 180.0)), ("WashHubR", (0.0, -180.0)))


def load(path):
	data = N.Data()
	with open(path, "rb") as stream:
		data.read(stream)
	return data


def name(block):
	value = getattr(block, "name", b"")
	return value.decode("ascii", "replace") if isinstance(value, bytes) else str(value)


def local_matrix(node):
	r = node.rotation
	m = np.eye(4)
	m[:3, :3] = np.array([[r.m_11, r.m_21, r.m_31], [r.m_12, r.m_22, r.m_32], [r.m_13, r.m_23, r.m_33]]) * node.scale
	m[:3, 3] = [node.translation.x, node.translation.y, node.translation.z]
	return m


class Mesh:
	def __init__(self, label, positions, normals, colours, uvs, tris, properties):
		self.label = label
		self.positions = positions
		self.normals = normals
		self.colours = colours
		self.uvs = uvs
		self.tris = tris
		self.properties = properties

	def keep_triangles(self, keep):
		self.tris = self.tris[keep]
		used = np.unique(self.tris)
		remap = -np.ones(len(self.positions), dtype=int)
		remap[used] = np.arange(len(used))
		self.tris = remap[self.tris]
		for field in ("positions", "normals", "colours", "uvs"):
			value = getattr(self, field)
			if value is not None:
				setattr(self, field, value[used])

	def append(self, positions, normals, colours, uvs, tris):
		base = len(self.positions)
		self.positions = np.vstack([self.positions, positions])
		self.normals = np.vstack([self.normals, normals])
		if self.colours is not None:
			self.colours = np.vstack([self.colours, colours])
		self.uvs = np.vstack([self.uvs, uvs])
		self.tris = np.vstack([self.tris, tris + base])


def collect(root):
	meshes = []

	def visit(node, parent):
		world = parent @ local_matrix(node)
		if isinstance(node, N.NiTriBasedGeom) and node.data is not None:
			d = node.data
			pos = np.array([[v.x, v.y, v.z, 1.0] for v in d.vertices]) @ world.T
			nrm = np.array([[v.x, v.y, v.z] for v in d.normals]) @ world[:3, :3].T
			nrm /= np.maximum(np.linalg.norm(nrm, axis=1, keepdims=True), 1e-9)
			col = (np.array([[c.r, c.g, c.b, c.a] for c in d.vertex_colors])
				if d.has_vertex_colors else None)
			uv = np.array([[t.u, t.v] for t in d.uv_sets[0]])
			tris = np.array([t for t in d.get_triangles() if len(set(t)) == 3], dtype=int)
			props = [p for p in node.properties if p is not None]
			meshes.append(Mesh(name(node), pos[:, :3], nrm, col, uv, tris, props))
		for child in getattr(node, "children", []) or []:
			if child is not None:
				visit(child, world)

	visit(root, np.eye(4))
	return meshes


def components(mesh):
	parent = np.arange(len(mesh.positions))

	def find(a):
		while parent[a] != a:
			parent[a] = parent[parent[a]]
			a = parent[a]
		return a

	seen = {}
	for i, key in enumerate(map(tuple, np.round(mesh.positions, 2))):
		if key in seen:
			parent[find(i)] = find(seen[key])
		else:
			seen[key] = i
	for a, b, c in mesh.tris:
		parent[find(b)] = find(a)
		parent[find(c)] = find(a)
	return np.array([find(i) for i in range(len(parent))])


def drop_bay_parts(mesh):
	label = components(mesh)
	(x0, x1), (y0, y1), ztop = BAY_BOX
	dropped = []
	for comp in np.unique(label):
		p = mesh.positions[label == comp]
		if (p[:, 0].min() > x0 and p[:, 0].max() < x1 and p[:, 1].min() > y0
				and p[:, 1].max() < y1 and p[:, 2].max() < ztop and p[:, 2].min() < 175.0):
			dropped.append(comp)
	gone = np.isin(label, dropped)
	mesh.keep_triangles(~gone[mesh.tris].any(axis=1))
	return int(gone.sum())


def rebuild_starboard_nose(mesh, cut, box):
	"""replace the starboard front with the mirror of the port front, welded at the cut"""
	centroid = mesh.positions[mesh.tris].mean(axis=1)
	lo, hi = box
	mirror_lo, mirror_hi = 2 * MIRROR_X - hi, 2 * MIRROR_X - lo
	(cx0, cx1), (cy0, cy1) = COCKPIT_DONOR
	cockpit = (centroid[:, 0] > cx0) & (centroid[:, 0] < cx1) & (centroid[:, 1] > cy0) & (centroid[:, 1] < cy1)
	starboard = (centroid[:, 1] < cut) & (centroid[:, 0] > lo) & (centroid[:, 0] < hi) & ~cockpit
	port = (centroid[:, 1] < cut) & (centroid[:, 0] > mirror_lo) & (centroid[:, 0] < mirror_hi) & ~cockpit
	source = mesh.tris[port]
	used = np.unique(source)
	remap = {v: i for i, v in enumerate(used)}
	positions = mesh.positions[used].copy()
	positions[:, 0] = 2 * MIRROR_X - positions[:, 0]
	normals = mesh.normals[used].copy()
	normals[:, 0] = -normals[:, 0]
	colours = mesh.colours[used] if mesh.colours is not None else None
	uvs = mesh.uvs[used]
	#a mirror flips handedness, so the copied triangles reverse their winding
	tris = np.array([[remap[a], remap[c], remap[b]] for a, b, c in source], dtype=int).reshape(-1, 3)
	removed = int(starboard.sum())
	mesh.keep_triangles(~starboard)
	#weld the copy onto the surviving starboard vertices along the cut
	tree = cKDTree(mesh.positions)
	dist, idx = tree.query(positions)
	near = dist < 2.0
	positions[near] = mesh.positions[idx[near]]
	mesh.append(positions, normals, colours, uvs, tris)
	return removed, len(tris), int(near.sum())


def in_spine(x):
	return any(lo < x < hi for lo, hi in SPINE_BANDS)


def restore_rim(mesh):
	"""snap the front rim back onto the turned profile of the intact rear rim"""
	cx, cy = DISC
	p = mesh.positions
	r = np.hypot(p[:, 0] - cx, p[:, 1] - cy)
	spine = np.array([in_spine(x) for x in p[:, 0]])
	rim = (r > 360.0) & ~spine
	rear = rim & (p[:, 1] > cy + 60.0)
	profile = np.column_stack([r[rear], p[rear, 2]])
	tree = cKDTree(profile)
	front = rim & (p[:, 1] < cy - 20.0)
	#blend in across the side so the snapped arc meets the untouched rear smoothly
	weight = np.clip((cy - 20.0 - p[:, 1]) / 120.0, 0, 1)
	dist, idx = tree.query(np.column_stack([r[front], p[front, 2]]))
	target_r = profile[idx, 0]
	target_z = profile[idx, 1]
	theta = np.arctan2(p[front, 1] - cy, p[front, 0] - cx)
	w = weight[front]
	new_r = r[front] + (target_r - r[front]) * w
	p[front, 0] = cx + new_r * np.cos(theta)
	p[front, 1] = cy + new_r * np.sin(theta)
	p[front, 2] = p[front, 2] + (target_z - p[front, 2]) * w
	return int(front.sum()), float(np.median(dist)) if len(dist) else 0.0, float(dist.max()) if len(dist) else 0.0


def recompute_normals(mesh, only=None):
	"""face-weighted normals per vertex index, the donor's hard edges are split vertices"""
	p = mesh.positions
	face = np.cross(p[mesh.tris[:, 1]] - p[mesh.tris[:, 0]], p[mesh.tris[:, 2]] - p[mesh.tris[:, 0]])
	acc = np.zeros_like(p)
	for k in range(3):
		np.add.at(acc, mesh.tris[:, k], face)
	length = np.linalg.norm(acc, axis=1, keepdims=True)
	fresh = acc / np.maximum(length, 1e-9)
	mask = (length[:, 0] > 1e-9) if only is None else (only & (length[:, 0] > 1e-9))
	mesh.normals[mask] = fresh[mask]


def weld_index(positions, tol=0.5):
	"""one canonical index per position, split vertices of a seam share it"""
	key = np.round(positions / tol).astype(int)
	seen, canon = {}, np.zeros(len(positions), dtype=int)
	for i, k in enumerate(map(tuple, key)):
		canon[i] = seen.setdefault(k, i)
	return canon


def directed_edges(canon, tris):
	directed = {}
	for ti, (a, b, c) in enumerate(canon[tris]):
		for e in ((a, b), (b, c), (c, a)):
			if e[0] != e[1]:
				directed.setdefault(e, []).append(ti)
	return directed


def fix_winding(mesh):
	"""flip triangles that run a shared edge the same way as a neighbour, the crumple left some inside out"""
	canon = weld_index(mesh.positions)
	directed = directed_edges(canon, mesh.tris)
	conflicts, agreements = {}, {}
	for e, ts in directed.items():
		if len(ts) > 1:
			for t in ts:
				conflicts[t] = conflicts.get(t, 0) + 1
		elif (e[1], e[0]) in directed and len(directed[(e[1], e[0])]) == 1:
			agreements[ts[0]] = agreements.get(ts[0], 0) + 1
	flipped = [t for t, n in conflicts.items() if n > agreements.get(t, 0)]
	for t in flipped:
		a, b, c = mesh.tris[t]
		mesh.tris[t] = (a, c, b)
	return len(flipped)


def boundary_loops(positions, tris):
	"""open edges chained into loops, each directed against its owning triangle so a cap
	wound along it faces outward"""
	canon = weld_index(positions)
	directed = directed_edges(canon, tris)
	count = {}
	for (a, b), ts in directed.items():
		count[(min(a, b), max(a, b))] = count.get((min(a, b), max(a, b)), 0) + len(ts)
	nxt = {}
	for (a, b), n in count.items():
		if n != 1:
			continue
		head, tail = (b, a) if (a, b) in directed else (a, b)
		nxt.setdefault(head, []).append(tail)
	loops, used = [], set()
	for start in list(nxt):
		if start in used:
			continue
		loop, cur = [start], start
		used.add(start)
		while True:
			cands = [v for v in nxt.get(cur, []) if v not in used]
			if not cands:
				break
			cur = cands[0]
			loop.append(cur)
			used.add(cur)
		if len(loop) >= 3:
			loops.append(loop)
	return loops


def ear_clip(poly):
	"""triangulate a 2d polygon, fanning whatever a pinched loop leaves behind"""
	n = len(poly)
	idx = list(range(n))
	area = sum(poly[i][0] * poly[(i + 1) % n][1] - poly[(i + 1) % n][0] * poly[i][1] for i in range(n))
	ccw = area > 0

	def convex(a, b, c):
		cross = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
		return cross > 1e-9 if ccw else cross < -1e-9

	def inside(p, a, b, c):
		def side(p1, p2, p3):
			return (p1[0] - p3[0]) * (p2[1] - p3[1]) - (p2[0] - p3[0]) * (p1[1] - p3[1])
		d1, d2, d3 = side(p, a, b), side(p, b, c), side(p, c, a)
		return not ((d1 < 0 or d2 < 0 or d3 < 0) and (d1 > 0 or d2 > 0 or d3 > 0))

	tris = []
	guard = 0
	while len(idx) > 3 and guard < 4 * n:
		guard += 1
		for k in range(len(idx)):
			i0, i1, i2 = idx[k - 1], idx[k], idx[(k + 1) % len(idx)]
			a, b, c = poly[i0], poly[i1], poly[i2]
			if convex(a, b, c) and not any(inside(poly[j], a, b, c) for j in idx if j not in (i0, i1, i2)):
				tris.append((i0, i1, i2))
				idx.pop(k)
				break
		else:
			break
	for k in range(1, len(idx) - 1):
		tris.append((idx[0], idx[k], idx[k + 1]))
	return tris


def in_pod(lo, hi):
	(x0, x1), y_max, (z0, z1) = POD_BOX
	return lo[0] >= x0 and hi[0] <= x1 and max(abs(lo[1]), abs(hi[1])) <= y_max and lo[2] >= z0 and hi[2] <= z1


def drop_debris(mesh):
	"""the spar that fell through the rear bay is the one inner part that runs the length of the
	hull along one side, it has no port twin and would wall the bay off from the capper. its keel
	strip down the centreline stays, that is the only skin the outer shell has there"""
	label = components(mesh)
	tri_label = label[mesh.tris[:, 0]]
	x0, x1, y_max = DEBRIS_SPAN
	gone = []
	for c in np.unique(tri_label):
		p = mesh.positions[label == c]
		lo, hi = p.min(0), p.max(0)
		if lo[0] < x0 and hi[0] > x1 and max(abs(lo[1]), abs(hi[1])) < y_max:
			gone.append(c)
	centroid_y = mesh.positions[mesh.tris][:, :, 1].mean(axis=1)
	drop = np.isin(tri_label, gone) & (np.abs(centroid_y) > KEEL_HALF)
	mesh.keep_triangles(~drop)
	return {"parts": len(gone), "triangles": int(drop.sum())}


def seal_pod_skirt(shell, pod):
	"""pull the pod skirt's open rim onto the disc opening's rim where they run side by side,
	so the two shells meet instead of leaving a slot into the cockpit from below. both rims
	only show up as loops of the two shells together, each owned by one of them"""
	n = len(shell.positions)
	P = np.vstack([shell.positions, pod.positions])
	T = np.vstack([shell.tris, pod.tris + n])
	(x0, x1), y_max, (z0, z1) = POD_BOX
	rim, span, shell_edge = None, 0.0, []
	for loop in boundary_loops(P, T):
		Q = P[loop]
		lo, hi = Q.min(0), Q.max(0)
		#every open shell edge under the pod is a candidate target, the opening's rim among them
		shell_edge += [P[v] for v in loop if v < n and x0 <= P[v][0] <= x1 and abs(P[v][1]) <= y_max and z0 <= P[v][2] <= z1]
		if not in_pod(lo, hi) or len(loop) < 30 or sum(1 for v in loop if v >= n) <= len(loop) / 2:
			continue
		#the skirt rim is the pod loop that spans the whole footprint, the glass seats do not
		if (hi[0] - lo[0]) * (hi[1] - lo[1]) > span:
			rim, span = loop, (hi[0] - lo[0]) * (hi[1] - lo[1])
	if rim is None or not shell_edge:
		raise SystemExit("pod skirt rim or shell opening not found")
	targets = np.array(shell_edge)
	moved = 0
	for v in rim:
		if v < n:
			continue
		local = v - n
		d = np.linalg.norm(targets - pod.positions[local], axis=1)
		k = int(np.argmin(d))
		if d[k] < SKIRT_SNAP:
			same = np.linalg.norm(pod.positions - pod.positions[local], axis=1) < 0.5
			pod.positions[same] = targets[k]
			moved += 1
	return {"shell_edge": len(targets), "pod_rim": len(rim), "snapped": moved}


def cap_holes(shells, patches, accept=None):
	"""close every open loop across the shells together: a thin seam takes its own vertices and
	texture, a real hole gets a flat plate on duplicated vertices mapped to a plain patch of the
	sheet of the shell that owns most of its edge. accept(lo, hi, centre) narrows the loops"""
	offsets = np.cumsum([0] + [len(s.positions) for s in shells])
	P = np.vstack([s.positions for s in shells])
	T = np.vstack([s.tris + off for s, off in zip(shells, offsets)])
	loops = boundary_loops(P, T)
	report = {"loops": len(loops), "thin": 0, "plates": 0, "skipped": 0}
	additions = [[] for _ in shells]
	for loop in loops:
		Q = P[loop]
		lo, hi = Q.min(0), Q.max(0)
		perim = sum(np.linalg.norm(P[loop[i]] - P[loop[(i + 1) % len(loop)]]) for i in range(len(loop)))
		if in_pod(lo, hi) and (perim > 150.0 or max(abs(lo[1]), abs(hi[1])) < 40.0):
			report["skipped"] += 1
			continue
		if accept is not None and not accept(lo, hi, Q.mean(0)):
			report["skipped"] += 1
			continue
		owner = int(np.argmax(np.bincount(np.searchsorted(offsets, loop, side="right") - 1, minlength=len(shells))))
		centre = Q.mean(0)
		u, s, vt = np.linalg.svd(Q - centre)
		e0, e1 = vt[0], vt[1]
		flat = [(float((q - centre) @ e0), float((q - centre) @ e1)) for q in Q]
		tris = ear_clip(flat)
		if not tris:
			continue
		#newell normal of the loop as wound, the owning triangles run the other way
		normal = np.zeros(3)
		for i in range(len(loop)):
			a, b = Q[i], Q[(i + 1) % len(loop)]
			normal += np.cross(a, b)
		normal /= max(np.linalg.norm(normal), 1e-9)
		local = [v - offsets[owner] for v in loop]
		thin = s[1] < THIN_CAP and all(offsets[owner] <= v < offsets[owner + 1] for v in loop)
		if thin:
			additions[owner].append(("reuse", local, tris))
			report["thin"] += 1
		else:
			(l, t, r, b), size = patches[owner]
			extent = max(s[0], 1e-6)
			uvs = [((l + r) / 2 + x / extent * (r - l) / 2.2, (t + b) / 2 + y / extent * (b - t) / 2.2) for x, y in flat]
			uvs = np.array(uvs) / size
			#the plate takes the baked shade of its edge so it sits in the same light as the panels round it
			shade = [shells[k].colours[v - offsets[k]] for v in loop for k in (np.searchsorted(offsets, v, side="right") - 1,)
				if shells[k].colours is not None]
			shade = np.mean(shade, axis=0) if shade else None
			additions[owner].append(("plate", Q, normal, uvs, tris, shade))
			report["plates"] += 1
	for shell, items in zip(shells, additions):
		for item in items:
			if item[0] == "reuse":
				_, local, tris = item
				shell.tris = np.vstack([shell.tris, [[local[a], local[b], local[c]] for a, b, c in tris]])
			else:
				_, Q, normal, uvs, tris, shade = item
				colours = None
				if shell.colours is not None:
					colours = np.tile(shade if shade is not None else np.ones(4), (len(Q), 1))
				shell.append(Q, np.tile(normal, (len(Q), 1)), colours, uvs, np.array(tris, dtype=int))
	return report


def intact_dome(glass):
	"""the clear pane's own properties; blended glass is drawn one-sided, so the dome must face out"""
	pane = next((b for b in load(GLASS_SOURCE).roots[0].tree() if name(b) == GLASS_PANE), None)
	if pane is None:
		raise SystemExit(f"{GLASS_PANE} missing from the glass donor")
	props = [p for p in pane.properties if p is not None]
	alpha = next(p for p in props if isinstance(p, N.NiAlphaProperty))
	if alpha.flags != 0x10ED or any(isinstance(p, N.NiStencilProperty) for p in props):
		raise SystemExit(f"{GLASS_PANE} is not a one-sided blended pane")
	P, T = glass.positions, glass.tris
	facing = np.einsum("ij,ij->i", np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]),
		P[T].mean(1) - P.mean(0))
	if (facing <= 0).any():
		raise SystemExit(f"{int((facing <= 0).sum())} dome triangles face inward")
	glass.properties = props
	return {"pane": GLASS_PANE, "triangles": len(T)}


def to_drive_frame(mesh):
	cx, cy = DISC
	p = mesh.positions - np.array([cx, cy, Z0])
	mesh.positions = np.column_stack([-p[:, 1], p[:, 0], p[:, 2]])
	n = mesh.normals
	mesh.normals = np.column_stack([-n[:, 1], n[:, 0], n[:, 2]])


def drive_point(x, y, z):
	cx, cy = DISC
	return (-(y - cy), x - cx, z - Z0)


def make_node(label, pos=(0.0, 0.0, 0.0), rows=None, scale=1.0):
	node = N.NiNode()
	node.name = label.encode("ascii")
	node.flags = 14
	node.translation.x, node.translation.y, node.translation.z = pos
	set_rows(node, rows if rows is not None else np.eye(3))
	node.scale = scale
	return node


def set_rows(node, rows):
	r = node.rotation
	(r.m_11, r.m_12, r.m_13), (r.m_21, r.m_22, r.m_23), (r.m_31, r.m_32, r.m_33) = [tuple(map(float, row)) for row in rows]


def rotation_xyz(x, y, z):
	#row-vector nif matrices, the convention the gear keys are read in (see build_vertibird_gear)
	cx, sx, cy, sy, cz, sz = math.cos(x), math.sin(x), math.cos(y), math.sin(y), math.cos(z), math.sin(z)
	return (np.array([[1, 0, 0], [0, cx, sx], [0, -sx, cx]])
		@ np.array([[cy, 0, -sy], [0, 1, 0], [sy, 0, cy]])
		@ np.array([[cz, sz, 0], [-sz, cz, 0], [0, 0, 1]]))


def make_shape(label, mesh):
	shape = N.NiTriShape()
	shape.name = label.encode("ascii")
	shape.flags = 14
	shape.scale = 1.0
	set_rows(shape, np.eye(3))
	data = N.NiTriShapeData()
	data.num_vertices = len(mesh.positions)
	data.has_vertices = True
	data.vertices.update_size()
	for v, p in zip(data.vertices, mesh.positions):
		v.x, v.y, v.z = map(float, p)
	data.has_normals = True
	data.normals.update_size()
	for v, n in zip(data.normals, mesh.normals):
		v.x, v.y, v.z = map(float, n)
	if mesh.colours is not None:
		data.has_vertex_colors = True
		data.vertex_colors.update_size()
		for c, value in zip(data.vertex_colors, mesh.colours):
			c.r, c.g, c.b, c.a = map(float, value)
	data.num_uv_sets = 1
	data.extra_vectors_flags = 16
	data.consistency_flags = 16384
	data.uv_sets.update_size()
	for t, uv in zip(data.uv_sets[0], mesh.uvs):
		t.u, t.v = map(float, uv)
	data.set_triangles([tuple(map(int, t)) for t in mesh.tris])
	data.update_center_radius()
	shape.data = data
	for prop in mesh.properties:
		shape.add_property(own_property(prop))
	shape.update_tangent_space()
	return shape


def own_property(prop):
	"""a private copy per shape: vanilla meshes never share a shader property between
	shapes, and shapes sharing one drop out of the render with the light direction"""
	copy = clone_block(prop)
	if isinstance(prop, N.BSShaderPPLightingProperty) and prop.texture_set is not None:
		copy.texture_set = clone_block(prop.texture_set)
	return copy


def clone_block(block):
	#through the stored values, some nif properties (shader_flags) wrap them read-only
	copy = type(block)()
	for attr in block._get_filtered_attribute_list():
		src = getattr(block, "_%s_value_" % attr.name)
		dst = getattr(copy, "_%s_value_" % attr.name)
		if hasattr(dst, "update_size"):
			dst.update_size()
		if hasattr(dst, "deepcopy") and not hasattr(dst, "set_value"):
			dst.deepcopy(src)
		else:
			dst.set_value(src.get_value())
	return copy


def cylinder(radius, top, bottom, sides=14, cap=True):
	ring = [(math.cos(2 * math.pi * k / sides), math.sin(2 * math.pi * k / sides)) for k in range(sides + 1)]
	u0, v0, u1, v1 = LEG_UV
	pos, nrm, uv, tris = [], [], [], []
	for k, (c, s) in enumerate(ring):
		u = u0 + (u1 - u0) * k / sides
		pos += [(radius * c, radius * s, top), (radius * c, radius * s, bottom)]
		nrm += [(c, s, 0.0), (c, s, 0.0)]
		uv += [(u, v0), (u, v1)]
	for k in range(sides):
		a, b, c2, d = 2 * k, 2 * k + 1, 2 * k + 2, 2 * k + 3
		tris += [(a, b, d), (a, d, c2)]
	if cap:
		for z, sign in ((top, 1.0), (bottom, -1.0)):
			centre = len(pos)
			pos.append((0.0, 0.0, z))
			nrm.append((0.0, 0.0, sign))
			uv.append(((u0 + u1) / 2, (v0 + v1) / 2))
			for k, (c, s) in enumerate(ring):
				pos.append((radius * c, radius * s, z))
				nrm.append((0.0, 0.0, sign))
				uv.append((u0 + (u1 - u0) * (0.5 + 0.5 * c), v0 + (v1 - v0) * (0.5 + 0.5 * s)))
			for k in range(sides):
				a, b = centre + 1 + k, centre + 2 + k
				tris.append((centre, a, b) if sign > 0 else (centre, b, a))
	return np.array(pos), np.array(nrm), np.array(uv), np.array(tris, dtype=int)


def leg_mesh(parts, properties):
	pos, nrm, uv, tris = [], [], [], []
	for p, n, t, f in parts:
		base = sum(len(x) for x in pos)
		pos.append(p); nrm.append(n); uv.append(t); tris.append(f + base)
	return Mesh("leg", np.vstack(pos), np.vstack(nrm), None, np.vstack(uv), np.vstack(tris), properties)


def hull_floor(meshes, x, y):
	"""lowest hull surface straight above or below (x, y), by vertical ray against every triangle"""
	lows = []
	for mesh in meshes:
		tri = mesh.positions[mesh.tris]
		a, b, c = tri[:, 0], tri[:, 1], tri[:, 2]
		v0, v1 = b[:, :2] - a[:, :2], c[:, :2] - a[:, :2]
		v2 = np.array([x, y]) - a[:, :2]
		den = v0[:, 0] * v1[:, 1] - v1[:, 0] * v0[:, 1]
		ok = np.abs(den) > 1e-9
		u = np.where(ok, (v2[:, 0] * v1[:, 1] - v1[:, 0] * v2[:, 1]) / np.where(ok, den, 1), -1)
		v = np.where(ok, (v0[:, 0] * v2[:, 1] - v2[:, 0] * v0[:, 1]) / np.where(ok, den, 1), -1)
		hit = ok & (u >= 0) & (v >= 0) & (u + v <= 1)
		if hit.any():
			z = a[hit, 2] + u[hit] * (b[hit, 2] - a[hit, 2]) + v[hit] * (c[hit, 2] - a[hit, 2])
			lows.append(float(z.min()))
	if not lows:
		raise SystemExit(f"no hull above the hip at {x:.0f} {y:.0f}")
	return min(lows)


def build_legs(body, meshes, properties):
	joints, poses, report = [], {}, []
	for label, radius, bearing in LEGS:
		phi = math.radians(bearing)
		x, y = radius * math.cos(phi), radius * math.sin(phi)
		z_hip = hull_floor(meshes, x, y) - 4.0
		#pad bottom lands REST_GAP under the origin with the leg splayed out
		reach = (z_hip - PAD_DEPTH + REST_GAP) / math.cos(SPLAY)
		mount = make_node(f"Leg{label}Mount", (x, y, z_hip), rotation_xyz(0, 0, phi))
		hip = make_node(f"Leg{label}Hip", rows=rotation_xyz(0, SPLAY, 0))
		strut = make_node(f"Leg{label}Strut")
		foot = make_node(f"Leg{label}Foot", (0.0, 0.0, -reach), rotation_xyz(0, -SPLAY, 0))
		sleeve = reach - TELESCOPE - 8.0
		hip.add_child(make_shape(f"Leg{label}Knuckle", leg_mesh([cylinder(16.0, 8.0, -14.0)], properties)))
		hip.add_child(make_shape(f"Leg{label}Sleeve", leg_mesh([cylinder(10.0, -10.0, -sleeve)], properties)))
		strut.add_child(make_shape(f"Leg{label}Piston",
			leg_mesh([cylinder(6.5, -sleeve + TELESCOPE + 6.0, -reach + 2.0)], properties)))
		foot.add_child(make_shape(f"Leg{label}Pad",
			leg_mesh([cylinder(PAD_RADIUS, 0.0, -PAD_DEPTH), cylinder(9.0, 14.0, 0.0)], properties)))
		strut.add_child(foot)
		hip.add_child(strut)
		mount.add_child(hip)
		body.add_child(mount)
		joints += [(hip, "hip"), (strut, "strut")]
		report.append({"leg": label, "hip": [round(x, 1), round(y, 1), round(z_hip, 1)],
			"reach": round(reach, 1), "sleeve": round(sleeve, 1)})
	return joints, report


def leg_pose(kind, t):
	"""t 0 deployed, 1 stowed: the piston draws in first, then the leg folds under"""
	slide = min(1.0, t / 0.35)
	fold = max(0.0, (t - 0.25) / 0.75)
	fold = fold * fold * (3 - 2 * fold)
	if kind == "hip":
		return (0.0, SPLAY + (STOWED - SPLAY) * fold, 0.0), (0.0, 0.0, 0.0)
	return (0.0, 0.0, 0.0), (0.0, 0.0, TELESCOPE * slide)


def set_keys(group, times, values, vector=False):
	if all(np.max(np.abs(np.asarray(v) - np.asarray(values[0]))) < 1e-9 for v in values):
		times, values = [0.0], [values[0]]
	group.interpolation = 1
	group.num_keys = len(times)
	group.keys.update_size()
	for key, seconds, value in zip(group.keys, times, values):
		key.time = seconds
		if vector:
			key.value.x, key.value.y, key.value.z = value
		else:
			key.value = value


def make_sequence(label, joints, times, phases, root, manager, controller, loop=False):
	seq = N.NiControllerSequence()
	seq.name = label.encode()
	seq.unknown_int_1 = 1
	seq.weight = seq.frequency = 1.0
	seq.start_time, seq.stop_time = 0.0, times[-1]
	seq.cycle_type = 0 if loop else 2
	seq.target_name = root.name
	seq.manager = manager
	seq.text_keys = N.NiTextKeyExtraData()
	seq.text_keys.num_text_keys = 2
	seq.text_keys.text_keys.update_size()
	for key, seconds, text in zip(seq.text_keys.text_keys, [0, times[-1]], [b"start", b"end"]):
		key.time, key.value = seconds, text
	seq.num_controlled_blocks = len(joints)
	seq.controlled_blocks.update_size()
	for cb, (node, kind) in zip(seq.controlled_blocks, joints):
		frames = [leg_pose(kind, p) for p in phases]
		cb.node_name = node.name
		cb.controller_type = b"NiTransformController"
		cb.controller = controller
		cb.priority = 26
		cb.interpolator = N.NiTransformInterpolator()
		it = cb.interpolator
		it.translation.x, it.translation.y, it.translation.z = frames[0][1]
		it.rotation.w, it.rotation.x, it.rotation.y, it.rotation.z = 1, 0, 0, 0
		it.scale = 1.0
		it.data = N.NiTransformData()
		it.data.num_rotation_keys = 1
		it.data.rotation_type = 4
		for axis, group in enumerate(it.data.xyz_rotations):
			set_keys(group, times, [f[0][axis] for f in frames])
		set_keys(it.data.translations, times, [f[1] for f in frames], True)
		set_keys(it.data.scales, times, [1.0 for _ in frames])
	return seq


def install_gear(rig, joints):
	root = rig.roots[0]
	if root.controller is not None:
		raise SystemExit("rig already carries controllers")
	manager = N.NiControllerManager()
	controller = N.NiMultiTargetTransformController()
	for out in (manager, controller):
		out.flags = 0x4C if out is manager else 0x6C
		out.frequency = 1.0
		out.start_time, out.stop_time = 3.4028234663852886e38, -3.4028234663852886e38
		out.target = root
	manager.cumulative = False
	manager.next_controller = controller
	controller.num_extra_targets = len(joints)
	controller.extra_targets.update_size()
	for i, (node, _) in enumerate(joints):
		controller.extra_targets[i] = node
	palette = N.NiDefaultAVObjectPalette()
	palette.num_objs = len(joints)
	palette.objs.update_size()
	for entry, (node, _) in zip(palette.objs, joints):
		entry.name, entry.av_object = node.name, node
	manager.object_palette = palette
	steps = round(DURATION * SAMPLE_HZ)
	times = [DURATION * i / steps for i in range(steps + 1)]
	stow = [t / DURATION for t in times]
	sequences = [
		make_sequence("Forward", joints, times, stow[::-1], root, manager, controller),
		make_sequence("Backward", joints, times, stow, root, manager, controller),
		make_sequence("Left", joints, [0.0, 1.0], [0.0, 0.0], root, manager, controller, True),
		make_sequence("Right", joints, [0.0, 1.0], [1.0, 1.0], root, manager, controller, True),
	]
	manager.num_controller_sequences = len(sequences)
	manager.controller_sequences.update_size()
	for i, seq in enumerate(sequences):
		manager.controller_sequences[i] = seq
	root.controller = manager
	bsx = next(x for x in root.extra_data_list if isinstance(x, N.BSXFlags))
	bsx.integer_data |= 1 | 8


def resize_boxes(root):
	co = root.collision_object
	co.body.center.x, co.body.center.y, co.body.center.z = 0.0, 0.0, 150.0 / KHK
	subs = list(co.body.shape.sub_shapes)
	if len(subs) != len(BOXES):
		raise SystemExit(f"expected {len(BOXES)} sub shapes, rig has {len(subs)}")
	for (centre, half, yaw), tshape in zip(BOXES, subs):
		box = tshape.shape
		box.dimensions.x, box.dimensions.y, box.dimensions.z = (h / KHK for h in half)
		c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw))
		m = tshape.transform
		m.m_11, m.m_12, m.m_13, m.m_14 = c, -s, 0.0, centre[0] / KHK
		m.m_21, m.m_22, m.m_23, m.m_24 = s, c, 0.0, centre[1] / KHK
		m.m_31, m.m_32, m.m_33, m.m_34 = 0.0, 0.0, 1.0, centre[2] / KHK
		m.m_41, m.m_42, m.m_43, m.m_44 = 0.0, 0.0, 0.0, 1.0


def glow_properties(donor, texture, emissive, alpha):
	"""the beam-up column's additive unlit material on another texture"""
	column = next(b for b in donor.blocks if isinstance(b, N.NiTriBasedGeom) and name(b) == "Cylinder01:0")
	props = []
	for prop in column.properties:
		if prop is None:
			continue
		copy = clone_block(prop)
		copy.controller = None
		if isinstance(copy, N.NiTexturingProperty):
			copy.base_texture.source = clone_block(prop.base_texture.source)
			copy.base_texture.source.file_name = texture
		elif isinstance(copy, N.BSShaderNoLightingProperty):
			copy.file_name = texture
		elif isinstance(copy, N.NiMaterialProperty):
			copy.emissive_color.r, copy.emissive_color.g, copy.emissive_color.b = emissive
			copy.alpha = alpha
		props.append(copy)
	return props


def alpha_pulse(material, keys, period, phase):
	"""free-running alpha keys on a material, phase shifts one bulb along the chase"""
	ctrl = N.NiAlphaController()
	ctrl.flags = 0x48
	ctrl.frequency = 1.0
	ctrl.phase = phase
	ctrl.start_time, ctrl.stop_time = 0.0, period
	ctrl.target = material
	ctrl.interpolator = N.NiFloatInterpolator()
	data = ctrl.interpolator.data = N.NiFloatData()
	data.data.interpolation = 1
	data.data.num_keys = len(keys)
	data.data.keys.update_size()
	for key, (t, v) in zip(data.data.keys, keys):
		key.time, key.value = t, v
	material.controller = ctrl


def card_shape(label, quads, props):
	"""quads as lists of four corners, each drawn from both sides"""
	pos, uv, tris = [], [], []
	for corners in quads:
		base = len(pos)
		pos += corners
		uv += [(0, 0), (1, 0), (1, 1), (0, 1)]
		tris += [(base, base + 1, base + 2), (base, base + 2, base + 3),
			(base, base + 2, base + 1), (base, base + 3, base + 2)]
	shape = N.NiTriShape()
	shape.name = label.encode("ascii")
	shape.flags = 14
	shape.scale = 1.0
	set_rows(shape, np.eye(3))
	data = N.NiTriShapeData()
	data.num_vertices = len(pos)
	data.has_vertices = True
	data.vertices.update_size()
	for v, p in zip(data.vertices, pos):
		v.x, v.y, v.z = p
	data.has_normals = True
	data.normals.update_size()
	for v in data.normals:
		v.x, v.y, v.z = 0.0, 0.0, 1.0
	data.has_vertex_colors = True
	data.vertex_colors.update_size()
	for c in data.vertex_colors:
		c.r = c.g = c.b = c.a = 1.0
	data.num_uv_sets = 1
	data.consistency_flags = 16384
	data.uv_sets.update_size()
	for t, value in zip(data.uv_sets[0], uv):
		t.u, t.v = value
	data.set_triangles(tris)
	data.update_center_radius()
	shape.data = data
	for prop in props:
		shape.add_property(prop)
	return shape


def uv_points(mesh, uv):
	"""every surface point of the mesh that wears this texel"""
	P, T, UV = mesh.positions, mesh.tris, mesh.uvs
	a, b, c = UV[T[:, 0]], UV[T[:, 1]], UV[T[:, 2]]
	d = (b[:, 1] - c[:, 1]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 1] - c[:, 1])
	valid = np.abs(d) > 1e-12
	d = np.where(valid, d, 1.0)
	l1 = ((b[:, 1] - c[:, 1]) * (uv[0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (uv[1] - c[:, 1])) / d
	l2 = ((c[:, 1] - a[:, 1]) * (uv[0] - c[:, 0]) + (a[:, 0] - c[:, 0]) * (uv[1] - c[:, 1])) / d
	l3 = 1.0 - l1 - l2
	hit = valid & (l1 >= -1e-6) & (l2 >= -1e-6) & (l3 >= -1e-6)
	return np.einsum("ij,ijk->ik", np.column_stack([l1, l2, l3])[hit], P[T[hit]])


def rim_sockets(hull):
	"""the painted lamp sockets, port from the sheet and starboard as their mirror, in bearing order"""
	port = []
	for x, y in RIM_SOCKETS_PX:
		hits = uv_points(hull, (x / HULL_SHEET, y / HULL_SHEET))
		hits = hits[hits[:, 1] > 0]
		if len(hits) != 1:
			raise SystemExit(f"rim socket {x},{y} px lands on {len(hits)} port points")
		port.append(hits[0])
	sockets = port + [p * np.array([1.0, -1.0, 1.0]) for p in port]
	return sorted(sockets, key=lambda p: math.atan2(p[1], p[0]) % (2.0 * math.pi))


def rim_set(label, prefix, sockets, donor, size, colour, keys, period):
	"""one chasing bulb per socket, each card facing out of the rim, hidden until the plugin shows it"""
	rim = make_node(label, scale=0.001)
	up = np.array([0.0, 0.0, 1.0])

	def plane(u, v):
		return [tuple(map(float, (i * u + j * v) * size)) for i, j in ((-1, -1), (1, -1), (1, 1), (-1, 1))]

	for k, socket in enumerate(sockets):
		out = np.array([socket[0], socket[1], 0.0]) / math.hypot(socket[0], socket[1])
		side = np.cross(up, out)
		props = glow_properties(donor, BULB_TEXTURE, colour, 0.25)
		material = next(p for p in props if isinstance(p, N.NiMaterialProperty))
		alpha_pulse(material, keys, period, -period * k / len(sockets))
		bulb = make_node(f"{prefix}{k:02d}", tuple(map(float, socket + out * RIM_SOCKET_LIFT)))
		bulb.add_child(card_shape(f"{prefix}{k:02d}Glow", [plane(side, up), plane(side, out), plane(out, up)], props))
		rim.add_child(bulb)
	return rim


def build_lights(rot, hull, z_belly):
	donor = load(BEAM_SOURCE)
	sockets = rim_sockets(hull)
	c = RIM_CHASE_SECONDS
	rot.add_child(rim_set("##RimLights", "RimBulb", sockets, donor, RIM_BULB_SIZE, RIM_TEAL,
		((0.0, 0.2), (0.12, 1.0), (0.45, 0.2), (c, 0.2)), c))
	w = RIM_WARP_CHASE_SECONDS
	rot.add_child(rim_set("##RimLightsWarp", "RimWarpBulb", sockets, donor, RIM_BULB_SIZE * RIM_WARP_SIZE,
		RIM_WARP_COLOUR, ((0.0, 0.45), (0.06, 1.0), (0.2, 0.45), (w, 0.45)), w))
	r = BELLY_GLOW_RADIUS
	props = glow_properties(donor, GLOW_TEXTURE, RIM_TEAL, 0.8)
	material = next(p for p in props if isinstance(p, N.NiMaterialProperty))
	alpha_pulse(material, ((0.0, 0.55), (1.2, 0.85), (2.4, 0.55)), 2.4, 0.0)
	belly = make_node("##BellyGlow", (0.0, 0.0, z_belly - 3.0), scale=0.001)
	belly.add_child(card_shape("BellyGlowDisc", [[(-r, -r, 0), (r, -r, 0), (r, r, 0), (-r, r, 0)]], props))
	rot.add_child(belly)
	for label, (x, y) in WASH_HUBS:
		rot.add_child(make_node(label, (x, y, z_belly)))
	return {"rim_bulbs": len(sockets), "rim_bearings": [round(math.degrees(math.atan2(p[1], p[0])), 1) for p in sockets],
		"belly_glow_radius": r}


def build_beam(rot, rig, z_top):
	"""the vanilla beam-up column's material on a cone that reaches the ground, scrolled by a
	free-running controller cloned from the rig's own jet flames, hidden until the beam opens"""
	donor = load(BEAM_SOURCE)
	column = next(b for b in donor.blocks if isinstance(b, N.NiTriBasedGeom) and name(b) == "Cylinder01:0")
	shape = N.NiTriShape()
	shape.name = b"TractorBeamCone"
	shape.flags = 14
	shape.scale = 1.0
	set_rows(shape, np.eye(3))
	texturing = None
	for prop in column.properties:
		if prop is None:
			continue
		copy = clone_block(prop)
		copy.controller = None
		if isinstance(copy, N.NiTexturingProperty):
			texturing = copy
		shape.add_property(copy)
	if texturing is None:
		raise SystemExit("beam donor has no texturing property")
	flame = next(b for b in rig.blocks if isinstance(b, N.NiTextureTransformController)
		and isinstance(b.interpolator, N.NiFloatInterpolator))
	scroll = clone_block(flame)
	scroll.next_controller = None
	scroll.target = texturing
	scroll.interpolator = clone_block(flame.interpolator)
	scroll.interpolator.data = clone_block(flame.interpolator.data)
	keys = scroll.interpolator.data.data
	keys.interpolation = 1
	keys.num_keys = 2
	keys.keys.update_size()
	for key, (t, v) in zip(keys.keys, ((0.0, 0.0), (BEAM_SCROLL_SECONDS, -1.0))):
		key.time, key.value = t, v
	scroll.start_time, scroll.stop_time = 0.0, BEAM_SCROLL_SECONDS
	texturing.controller = scroll
	pos, nrm, col, uv = [], [], [], []
	for side in (1.0, -1.0):
		for fraction, radius, alpha in BEAM_RINGS:
			for k in range(BEAM_SIDES + 1):
				a = 2 * math.pi * k / BEAM_SIDES
				pos.append((radius * math.cos(a), radius * math.sin(a), -fraction * BEAM_REACH))
				nrm.append((side * math.cos(a), side * math.sin(a), 0.0))
				col.append((1.0, 1.0, 1.0, alpha))
				uv.append((2.0 * k / BEAM_SIDES, fraction * BEAM_REACH / 400.0))
	tris = []
	ring = BEAM_SIDES + 1
	for half, side in enumerate((1.0, -1.0)):
		base = half * ring * len(BEAM_RINGS)
		for r in range(len(BEAM_RINGS) - 1):
			for k in range(BEAM_SIDES):
				a, b = base + r * ring + k, base + r * ring + k + 1
				c, d = a + ring, b + ring
				tris += [(a, c, d), (a, d, b)] if side > 0 else [(a, d, c), (a, b, d)]
	data = N.NiTriShapeData()
	data.num_vertices = len(pos)
	data.has_vertices = True
	data.vertices.update_size()
	for v, p in zip(data.vertices, pos):
		v.x, v.y, v.z = p
	data.has_normals = True
	data.normals.update_size()
	for v, n in zip(data.normals, nrm):
		v.x, v.y, v.z = n
	data.has_vertex_colors = True
	data.vertex_colors.update_size()
	for c, value in zip(data.vertex_colors, col):
		c.r, c.g, c.b, c.a = value
	data.num_uv_sets = 1
	data.consistency_flags = 16384
	data.uv_sets.update_size()
	for t, value in zip(data.uv_sets[0], uv):
		t.u, t.v = value
	data.set_triangles(tris)
	data.update_center_radius()
	shape.data = data
	node = make_node("##TractorBeam", (0.0, 0.0, z_top), scale=0.001)
	node.add_child(shape)
	rot.add_child(node)
	return {"top": round(z_top, 1), "reach": BEAM_REACH, "triangles": len(tris)}


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--report", type=Path, default=ROOT / "assets/work/alien_craft/build_report.json")
	args = parser.parse_args()
	donor = load(SOURCE)
	meshes = collect(donor.roots[0])
	labels = [m.label for m in meshes]
	if labels != ["UFOGlass1:0", "DLC05UFOCrashRoot:0", "DLC05UFOCrashRoot:1"]:
		raise SystemExit(f"unexpected donor shapes {labels}")
	glass, hull_a, hull_b = meshes
	report = {"source_sha256": hashlib.sha256(SOURCE.read_bytes()).hexdigest()}
	report["bay_vertices_dropped"] = drop_bay_parts(hull_b)
	report["nose"] = {}
	for mesh, cut, box in ((hull_a, SHELL_CUT, SHELL_BOX), (hull_b, NOSE_CUT, STARBOARD_BOX)):
		removed, copied, welded = rebuild_starboard_nose(mesh, cut, box)
		report["nose"][mesh.label] = {"removed_tris": removed, "mirrored_tris": copied, "welded": welded}
	before = hull_a.positions.copy()
	moved, median, worst = restore_rim(hull_a)
	changed = np.linalg.norm(hull_a.positions - before, axis=1) > 0.01
	recompute_normals(hull_a, changed)
	report["rim"] = {"vertices": moved, "median_offset": round(median, 2), "max_offset": round(worst, 2)}
	report["flipped"] = {mesh.label: fix_winding(mesh) for mesh in (hull_a, hull_b)}
	report["dome"] = intact_dome(glass)
	for mesh in meshes:
		to_drive_frame(mesh)
	report["debris"] = drop_debris(hull_b)
	report["skirt"] = seal_pod_skirt(hull_a, hull_b)
	report["caps"] = cap_holes([hull_a, hull_b], [PATCH_A, PATCH_B])
	for mesh, diffuse, normal, mask in ((hull_a, HULL_A_DIFFUSE, HULL_A_NORMAL, HULL_A_MASK), (hull_b, HULL_B_DIFFUSE, HULL_B_NORMAL, None)):
		for prop in mesh.properties:
			if isinstance(prop, N.BSShaderPPLightingProperty):
				prop.texture_set.textures[0] = diffuse
				prop.texture_set.textures[1] = normal
				if mask is not None:
					prop.texture_set.textures[5] = mask
			elif isinstance(prop, N.NiMaterialProperty):
				prop.specular_color.r, prop.specular_color.g, prop.specular_color.b = HULL_SPECULAR
				prop.glossiness = HULL_GLOSS

	rig = load(RIG)
	root = rig.roots[0]
	root.name = b"alien_craft"
	rot = next(b for b in root.tree() if name(b) == "RotControl")
	keep = {"##JetVentL", "##JetVentR"}
	for child in list(rot.children):
		if child is not None and name(child) not in keep:
			rot.remove_child(child)
	body = make_node("Body")
	rot.add_child(body)
	for mesh, label in ((hull_a, "AlienCraftHull"), (hull_b, "AlienCraftDetail"), (glass, "AlienCraftDome")):
		body.add_child(make_shape(label, mesh))
	joints, legs = build_legs(body, [hull_a, hull_b], hull_a.properties)
	for label, pos in NODES:
		rot.add_child(make_node(label, pos))
	rot.add_child(make_node("ProjectileNode", MUZZLE, np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]])))
	for label, donor_point in JETS:
		vent = next(c for c in rot.children if c is not None and name(c) == label)
		vent.translation.x, vent.translation.y, vent.translation.z = drive_point(*donor_point)
		vent.scale = JET_SCALE
	belly = hull_floor([hull_a, hull_b], 0.0, 0.0)
	beam = build_beam(rot, rig, belly - 4.0)
	lights = build_lights(rot, hull_a, belly)
	from build_vertibird_wash import install_wash
	install_wash(rig)
	resize_boxes(root)
	install_gear(rig, joints)

	OUT.parent.mkdir(parents=True, exist_ok=True)
	with open(OUT, "wb") as stream:
		rig.write(stream)
	check = load(OUT)
	everything = np.vstack([m.positions for m in meshes])
	report.update({
		"output": str(OUT.relative_to(ROOT)),
		"output_sha256": hashlib.sha256(OUT.read_bytes()).hexdigest(),
		"hull_bounds": [np.floor(everything.min(0)).tolist(), np.ceil(everything.max(0)).tolist()],
		"triangles": int(sum(len(m.tris) for m in meshes)),
		"legs": legs,
		"tractor_beam": beam,
		"lights": lights,
		"gear_joints": [name(n) for n, _ in joints],
		"rest_gap": REST_GAP,
		"blocks": len(check.blocks),
	})
	args.report.parent.mkdir(parents=True, exist_ok=True)
	args.report.write_text(json.dumps(report, indent=1) + "\n")
	print(json.dumps(report, indent=1))


if __name__ == "__main__":
	main()
