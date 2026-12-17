"""Refit a saddle sculpted on one animal onto another: rigid parts rest on the new back, leather keeps its gap from the hide."""
import math

import numpy as np


class Hide:
	"""an animal's skin, queried in slices across its length (x right, y forward, z up)"""

	def __init__(self, verts, tris):
		self.tri = np.asarray(verts, dtype=float)[np.asarray(tris)]
		self.lo = self.tri[:, :, 1].min(1)
		self.hi = self.tri[:, :, 1].max(1)
		self._slices = {}
		self._grid_y = np.arange(math.floor(self.lo.min()), math.ceil(self.hi.max()) + 1.0, 1.0)
		top = np.array([self._column(y, 1.0) for y in self._grid_y])
		bottom = np.array([self._column(y, -1.0) for y in self._grid_y])
		ok = np.isfinite(top) & np.isfinite(bottom)
		self._top = np.interp(self._grid_y, self._grid_y[ok], top[ok])
		self._bottom = np.interp(self._grid_y, self._grid_y[ok], bottom[ok])
		kernel = np.ones(9) / 9.0
		pad = np.pad((self._top + self._bottom) * 0.5, 4, mode="edge")
		self._axis = np.convolve(pad, kernel, mode="valid")

	def slice(self, y):
		key = round(float(y), 1)
		seg = self._slices.get(key)
		if seg is None:
			t = self.tri[(self.lo < key) & (self.hi > key)]
			d = t[:, :, 1] - key
			pts = np.zeros((len(t), 2, 2))
			filled = np.zeros(len(t), dtype=int)
			for i, j in ((0, 1), (1, 2), (2, 0)):
				cross = d[:, i] * d[:, j] < 0
				f = np.where(cross, d[:, i] / np.where(cross, d[:, i] - d[:, j], 1.0), 0.0)
				p = t[:, i] + (t[:, j] - t[:, i]) * f[:, None]
				for slot in (0, 1):
					put = cross & (filled == slot)
					pts[put, slot, 0] = p[put, 0]
					pts[put, slot, 1] = p[put, 2]
				filled += cross
			seg = self._slices[key] = pts[filled >= 2]
		return seg

	def radius(self, y, oz, ux, uz, ox=0.0):
		"""farthest skin crossing of a ray leaving (ox, oz) in the slice at y, -1 when it misses"""
		seg = self.slice(y)
		if not len(seg):
			return -1.0
		ex = seg[:, 1, 0] - seg[:, 0, 0]
		ez = seg[:, 1, 1] - seg[:, 0, 1]
		den = ux * ez - uz * ex
		den = np.where(np.abs(den) < 1e-12, np.nan, den)
		wx = seg[:, 0, 0] - ox
		wz = seg[:, 0, 1] - oz
		r = (wx * ez - wz * ex) / den
		s = (wx * uz - wz * ux) / den
		hit = (r > 0) & (s >= 0) & (s <= 1)
		return float(r[hit].max()) if hit.any() else -1.0

	def _column(self, y, direction, x=0.0):
		r = self.radius(y, -1e4 * direction, 0.0, direction, x)
		return -1e4 * direction + direction * r if r > 0 else math.nan

	def top(self, y):
		return float(np.interp(y, self._grid_y, self._top))

	def bottom(self, y):
		return float(np.interp(y, self._grid_y, self._bottom))

	def axis(self, y):
		return float(np.interp(y, self._grid_y, self._axis))

	def back(self, xs, ys):
		"""height of the back over a grid, -inf where there is no animal"""
		out = np.full((len(ys), len(xs)), -np.inf)
		for row, y in enumerate(ys):
			seg = self.slice(y)
			if not len(seg):
				continue
			x0 = seg[:, 0, 0][:, None]
			x1 = seg[:, 1, 0][:, None]
			span = (np.minimum(x0, x1) <= xs) & (np.maximum(x0, x1) >= xs)
			f = (xs - x0) / np.where(np.abs(x1 - x0) < 1e-9, 1.0, x1 - x0)
			z = seg[:, 0, 1][:, None] + (seg[:, 1, 1] - seg[:, 0, 1])[:, None] * np.clip(f, 0, 1)
			out[row] = np.where(span, z, -np.inf).max(0)
		return out

	def clearance(self, points):
		"""gap between each point and the skin, along the ray from the barrel's axis through the point"""
		out = np.full(len(points), np.inf)
		for i, (x, y, z) in enumerate(points):
			oz = self.axis(y)
			rho = math.hypot(x, z - oz)
			if rho < 1e-6:
				continue
			r = self.radius(y, oz, x / rho, (z - oz) / rho)
			if r > 0:
				out[i] = rho - r
		return out

	def clear(self, points, keep):
		"""move points out along their rays until each has at least its own gap from the skin"""
		out = points.copy()
		for i, (x, y, z) in enumerate(points):
			if not np.isfinite(keep[i]):
				continue
			oz = self.axis(y)
			rho = math.hypot(x, z - oz)
			if rho < 1e-6:
				continue
			ux, uz = x / rho, (z - oz) / rho
			r = self.radius(y, oz, ux, uz)
			if r > 0 and rho < r + keep[i]:
				out[i, 0] = ux * (r + keep[i])
				out[i, 2] = oz + uz * (r + keep[i])
		return out


def half_width(hide, seat, back, reach=12.0, below=(80.0, 10.0)):
	"""how far the flank stands out from the centre line where a rider steps down, beside and below the seat"""
	p = hide.tri.reshape(-1, 3)
	y = seat[1] - back
	m = (np.abs(p[:, 1] - y) < reach) & (p[:, 2] > seat[2] - below[0]) & (p[:, 2] < seat[2] - below[1])
	return float(np.percentile(np.abs(p[m, 0]), 98))


def weld(verts):
	"""one index per position, uv seams split a vertex without splitting the leather"""
	keys = {}
	return np.array([keys.setdefault(tuple(p), len(keys)) for p in np.round(verts, 2)])


def components(verts, tris):
	ids = weld(verts)
	parent = list(range(int(ids.max()) + 1))

	def find(a):
		while parent[a] != a:
			parent[a] = parent[parent[a]]
			a = parent[a]
		return a

	for a, b, c in ids[tris]:
		parent[find(b)] = find(a)
		parent[find(c)] = find(a)
	return np.array([find(i) for i in ids])


STACK, STRAP, HARDWARE, CINCH = 0, 1, 2, 3


def classify(verts, comp, clear, hide):
	"""seat stack, straps lying on the flank, stirrup hardware hanging clear, and the cinch under the belly"""
	kind = np.zeros(len(verts), dtype=int)
	for k in np.unique(comp):
		m = comp == k
		p = verts[m]
		axis = hide.axis(float(p[:, 1].mean()))
		if p[:, 0].min() < -10 and p[:, 0].max() > 10:
			if p[:, 2].min() < axis:
				kind[m] = CINCH
		elif p[:, 2].min() < axis + 5:
			kind[m] = HARDWARE if np.median(clear[m]) > 10 else STRAP
	return kind


def pitched(rel, degrees):
	"""positive lifts the front"""
	c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
	return rel @ np.array([[1, 0, 0], [0, c, -s], [0, s, c]]).T


def _bilinear(grid, xs, ys, x, y):
	fx = np.clip((x - xs[0]) / (xs[1] - xs[0]), 0, len(xs) - 1.001)
	fy = np.clip((y - ys[0]) / (ys[1] - ys[0]), 0, len(ys) - 1.001)
	i, j = fx.astype(int), fy.astype(int)
	u, w = fx - i, fy - j
	return (grid[j, i] * (1 - u) * (1 - w) + grid[j, i + 1] * u * (1 - w)
		+ grid[j + 1, i] * (1 - u) * w + grid[j + 1, i + 1] * u * w)


def rest(rel, gap, hide, seat_y):
	"""where a rigid seat settles: for each spot and pitch it is lowered onto the high points, the snuggest wins

	rel are the underside points about the rider's seat, gap their height above the back they were sculpted on.
	returns seat (y, z), pitch in degrees and the rms of what still stands off."""
	xs = np.arange(-40.0, 40.01, 1.0)
	ys = np.arange(seat_y[0] - 45.0, seat_y[1] + 45.01, 1.0)
	back = hide.back(xs, ys)
	floor = np.where(np.isfinite(back), back, np.nanmin(np.where(np.isfinite(back), back, np.nan)))
	best = None
	for y in np.arange(seat_y[0], seat_y[1] + 0.01, 1.0):
		for degrees in np.arange(-8.0, 14.01, 0.5):
			p = pitched(rel, degrees)
			lift = gap - (p[:, 2] - _bilinear(floor, xs, ys, p[:, 0], p[:, 1] + y))
			z = float(np.percentile(lift, 99.0))
			off = np.clip(z - lift, 0, None)
			cost = float(np.sqrt(np.mean(off * off)))
			if best is None or cost < best[3]:
				best = (float(y), z, float(degrees), cost)
	return best


def subdivide(verts, tris, attrs, pick, longest):
	"""split the picked triangles' long edges until none exceeds longest, attributes follow"""
	verts = [np.array(v, dtype=float) for v in verts]
	attrs = [[np.array(a, dtype=float) for a in attr] for attr in attrs]
	tris = [tuple(t) for t in tris]
	pick = list(pick)
	while True:
		mids = {}
		out, out_pick, split = [], [], False
		for t, chosen in zip(tris, pick):
			if not chosen:
				out.append(t)
				out_pick.append(False)
				continue
			edges = [(t[i], t[(i + 1) % 3]) for i in range(3)]
			lengths = [np.linalg.norm(verts[a] - verts[b]) for a, b in edges]
			i = int(np.argmax(lengths))
			if lengths[i] <= longest:
				out.append(t)
				out_pick.append(True)
				continue
			a, b = edges[i]
			c = t[(i + 2) % 3]
			key = (tuple(np.round(verts[a], 3)), tuple(np.round(verts[b], 3)), a, b)
			m = mids.get(key)
			if m is None:
				m = mids[key] = len(verts)
				verts.append((verts[a] + verts[b]) * 0.5)
				for attr in attrs:
					attr.append((attr[a] + attr[b]) * 0.5)
			out += [(a, m, c), (m, b, c)]
			out_pick += [True, True]
			split = True
		tris, pick = out, out_pick
		if not split:
			break
	return np.array(verts), np.array(tris), [np.array(a) for a in attrs]


def _smooth(t):
	t = np.clip(t, 0.0, 1.0)
	return t * t * (3 - 2 * t)


def rake(hide, y0, y1, reach=14.0, steepest=0.5):
	"""a cinch hangs plumb unless the belly under it is too steep to hold a strap, then it reaches forward to the first place that will"""
	for shift in np.arange(0.0, reach + 0.01, 0.5):
		ys = np.arange(y0 + shift, y1 + shift + 0.01, 1.0)
		bottoms = np.array([hide.bottom(y) for y in ys])
		if np.abs(np.diff(bottoms)).max() <= steepest:
			return float(shift)
	return reach


def wrap(source_points, rigid_points, gap, source, target, shift, attach=0.3):
	"""lay the cinch round the new barrel with the gap it had, its top stays with the saddle"""
	top, low = source_points[:, 2].max(), source_points[:, 2].min()
	t = (top - source_points[:, 2]) / (top - low)
	out = rigid_points.copy()
	for i, (x, y, z) in enumerate(source_points):
		oz = source.axis(y)
		rho = math.hypot(x, z - oz)
		ux, uz = x / rho, (z - oz) / rho
		ty = rigid_points[i, 1] + shift * float(_smooth(t[i]))
		taxis = target.axis(ty)
		r = target.radius(ty, taxis, ux, uz)
		if r <= 0:
			continue
		laid = np.array([ux * (r + gap[i]), ty, taxis + uz * (r + gap[i])])
		s = float(_smooth(t[i] / attach))
		out[i] = rigid_points[i] * (1 - s) + laid * s
	return out


def vertex_normals(verts, tris):
	ids = weld(verts)
	n = np.cross(verts[tris[:, 1]] - verts[tris[:, 0]], verts[tris[:, 2]] - verts[tris[:, 0]])
	acc = np.zeros((int(ids.max()) + 1, 3))
	for k in range(3):
		np.add.at(acc, ids[tris[:, k]], n)
	out = acc[ids]
	length = np.linalg.norm(out, axis=1, keepdims=True)
	return np.where(length > 1e-9, out / np.maximum(length, 1e-9), np.array([0.0, 0.0, 1.0]))


def follow(points, kind, target, near=1.5, far=6.0):
	"""how far each vertex rides with the hide under it: all the way when it lies on it, not at all standing off"""
	gap = target.clearance(points)
	ride = np.clip((far - gap) / (far - near), 0.0, 1.0)
	ride = ride * ride * (3.0 - 2.0 * ride)
	ride[kind == HARDWARE] = 0.0
	return ride


def closest_on(p, a, b, c):
	"""barycentric weights of the point of triangle abc nearest p"""
	ab, ac, ap = b - a, c - a, p - a
	d1, d2 = ab @ ap, ac @ ap
	if d1 <= 0 and d2 <= 0:
		return 1.0, 0.0, 0.0
	bp = p - b
	d3, d4 = ab @ bp, ac @ bp
	if d3 >= 0 and d4 <= d3:
		return 0.0, 1.0, 0.0
	vc = d1 * d4 - d3 * d2
	if vc <= 0 and d1 >= 0 and d3 <= 0:
		v = d1 / (d1 - d3)
		return 1.0 - v, v, 0.0
	cp = p - c
	d5, d6 = ab @ cp, ac @ cp
	if d6 >= 0 and d5 <= d6:
		return 0.0, 0.0, 1.0
	vb = d5 * d2 - d1 * d6
	if vb <= 0 and d2 >= 0 and d6 <= 0:
		w = d2 / (d2 - d6)
		return 1.0 - w, 0.0, w
	va = d3 * d6 - d5 * d4
	if va <= 0 and d4 - d3 >= 0 and d5 - d6 >= 0:
		w = (d4 - d3) / ((d4 - d3) + (d5 - d6))
		return 0.0, 1.0 - w, w
	den = 1.0 / (va + vb + vc)
	return 1.0 - (vb + vc) * den, vb * den, vc * den


def skin_to(points, ride, rigid, hide_points, hide_tris, hide_weights, most=4):
	"""each vertex's bones: the rigid seat bone, shared by how far it rides with the bones of the hide point under it"""
	from scipy.spatial import cKDTree
	corners = hide_points[hide_tris]
	_, near = cKDTree(corners.mean(1)).query(points, k=min(24, len(hide_tris)))
	out = []
	for i, p in enumerate(points):
		bones = {rigid: 1.0 - ride[i]}
		if ride[i] > 0:
			best = None
			for t in near[i]:
				bary = closest_on(p, *corners[t])
				d = np.linalg.norm(bary[0] * corners[t][0] + bary[1] * corners[t][1] + bary[2] * corners[t][2] - p)
				if best is None or d < best[0]:
					best = (d, t, bary)
			for part, j in zip(best[2], hide_tris[best[1]]):
				for bone, weight in hide_weights[j].items():
					bones[bone] = bones.get(bone, 0.0) + ride[i] * part * weight
		top = sorted(bones.items(), key=lambda kv: -kv[1])[:most]
		total = sum(w for _, w in top)
		out.append({b: w / total for b, w in top if w > 1e-4})
	return out


def strap_round(points, tris, start, end, along, toward, width=1.3, thick=0.35, gap=0.8, segments=28):
	"""a strap round the hide where the line start->end runs through it, and the point on it facing toward"""
	axis = (end - start) / np.linalg.norm(end - start)
	origin = start + (end - start) * along
	side = np.cross(axis, [0.0, 0.0, 1.0])
	side /= np.linalg.norm(side)
	up = np.cross(side, axis)
	a, b, c = (points[tris[:, k]] for k in range(3))
	e1, e2 = b - a, c - a
	reach = np.zeros(segments)
	rays = []
	for k in range(segments):
		angle = 2.0 * math.pi * k / segments
		ray = side * math.cos(angle) + up * math.sin(angle)
		h = np.cross(ray, e2)
		det = (e1 * h).sum(1)
		ok = np.abs(det) > 1e-9
		inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
		s0 = origin - a
		u = (s0 * h).sum(1) * inv
		q = np.cross(s0, e1)
		v = (q * ray).sum(1) * inv
		t = (e2 * q).sum(1) * inv
		hit = ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 1e-6)
		assert hit.any(), "the strap's line is not inside the hide"
		reach[k] = t[hit].min()
		rays.append(ray)
	#a strap pulls tight across hollows
	reach = np.maximum(reach, (np.roll(reach, 1) + np.roll(reach, -1)) * 0.5)
	verts, uvs = [], []
	run = 0.0
	for k in range(segments + 1):
		j = k % segments
		if k:
			run += np.linalg.norm(rays[j] * reach[j] - rays[(k - 1) % segments] * reach[(k - 1) % segments])
		for radial, fore, v in ((gap + thick, -0.5, 0.0), (gap + thick, 0.5, 1.0), (gap, 0.5, 0.0), (gap, -0.5, 1.0)):
			verts.append(origin + rays[j] * (reach[j] + radial) + axis * (fore * width))
			uvs.append((run, v))
	faces = []
	for k in range(segments):
		for f in range(4):
			p0, p1 = k * 4 + f, k * 4 + (f + 1) % 4
			q0, q1 = p0 + 4, p1 + 4
			faces += [(p0, q0, p1), (p1, q0, q1)]
	facing = int(np.argmax([ray @ toward for ray in rays]))
	knot = origin + rays[facing] * (reach[facing] + gap + thick)
	return np.array(verts), np.array(faces), np.array(uvs), knot

def refit(verts, normals, tris, attrs, source, target, seat, seat_y, strap_edge=3.0, least_gap=0.25, iron_gap=1.0):
	"""place a saddle sculpted on source onto target

	seat is the rider's seat point on the source animal: the stack pitches about it, stirrups and straps hang
	plumb from it, so a rider posed for the source saddle meets the same seat and stirrups.
	returns the new arrays, the seat point on target and a report."""
	seat = np.asarray(seat, dtype=float)
	clear = source.clearance(verts)
	comp = components(verts, tris)
	kind = classify(verts, comp, clear, source)
	cinch_tri = kind[tris[:, 0]] == CINCH
	verts, tris, (normals, clear_a, kind_a, *attrs) = subdivide(
		verts, tris, [normals, clear[:, None], kind[:, None].astype(float)] + list(attrs), cinch_tri, strap_edge)
	clear = clear_a[:, 0]
	kind = np.rint(kind_a[:, 0]).astype(int)
	keep = np.maximum(clear, least_gap)

	xs = np.arange(-40.0, 40.01, 1.0)
	ys = np.arange(verts[:, 1].min() - 2, verts[:, 1].max() + 2.01, 1.0)
	under = verts[:, 2] - _bilinear(source.back(xs, ys), xs, ys, verts[:, 0], verts[:, 1])
	contact = (kind == STACK) & (np.abs(verts[:, 0]) < 15) & (under > -2) & (under < 3)
	rel = verts - seat
	y, z, degrees, stand_off = rest(rel[contact], under[contact], target, seat_y)
	place = np.array([0.0, y, z])

	out = rel + place
	stack = kind == STACK
	out[stack] = pitched(rel[stack], degrees) + place
	new_normals = normals.copy()
	new_normals[stack] = pitched(normals[stack], degrees)

	cinch = kind == CINCH
	low = verts[cinch, 1].min() - seat[1] + y
	high = verts[cinch, 1].max() - seat[1] + y
	shift = rake(target, low, high)
	out[cinch] = wrap(verts[cinch], out[cinch], keep[cinch], source, target, shift)

	leather = kind != HARDWARE
	out[leather] = target.clear(out[leather], keep[leather])
	pushed = {}
	for side in (-1.0, 1.0):
		iron = (kind == HARDWARE) & (verts[:, 0] * side > 0)
		if not iron.any():
			continue
		#the irons hang at the rider's feet, they move out only to come clear of the hide
		for _ in range(3):
			short = iron_gap - target.clearance(out[iron]).min()
			if short <= 0:
				break
			out[iron, 0] += side * short
			pushed[side] = pushed.get(side, 0.0) + short
	fresh = vertex_normals(out, tris)
	new_normals[cinch] = fresh[cinch]

	gap = target.clearance(out)
	report = {
		"seat": [round(float(v), 3) for v in place],
		"pitch": degrees,
		"stand_off": round(stand_off, 3),
		"rake": shift,
		"vertices": int(len(out)),
		"gap_median": {name: round(float(np.median(gap[kind == k])), 2) for k, name in
			((STACK, "stack"), (STRAP, "straps"), (HARDWARE, "hardware"), (CINCH, "cinch"))},
		"source_gap_median": {name: round(float(np.median(clear[kind == k])), 2) for k, name in
			((STACK, "stack"), (STRAP, "straps"), (HARDWARE, "hardware"), (CINCH, "cinch"))},
		"leather_buried": int(np.sum(gap[leather] < 0)),
		"irons_out": round(float(max(pushed.values(), default=0.0)), 2),
	}
	return out, new_normals, tris, attrs, kind, place, report
