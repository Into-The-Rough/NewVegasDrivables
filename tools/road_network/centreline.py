import numpy as np
from scipy.spatial import cKDTree

#src/LaneRoad.cpp kSmoothWindow, the runtime's centre line heading is the chord this far either side
kHeadingSpan = 100.0
#tools/lanesim Anchors.h, a turn is judged every kKinkStep and counted sharper than kTightestRadius
kKinkStep = 50.0
kTightestRadius = 450.0
#the route is worked at this step
kDense = 16.0
#a moved point keeps a corridor sample this close, and every segment stands, as the follower rows test them
kRowReach = 25.0
kRowRise = 24.0
#each smoothing pass moves a point this share of the way to the average of the points this far either side
kPull = .5
kPullReach = 96.0
kPasses = 800
#bent stretches keep this much road either side under smoothing
kBendMargin = kHeadingSpan + kKinkStep
#a point moved beside one the corridor holds steps at most this far sideways per unit of road between them
kStepSlope = .3
#the surface walk across, as build_patrol_roads surface_reach
kSurfaceStep = 16.0
#a seam between road pieces no wider than this does not end the surface
kSurfaceGap = 32.0
kSampleReach = 24.0
kMaxReach = 1000.0
#a recentring shift holds this much road either side of where it is wanted and eases in and out over as much again
kShiftWindow = 320.0
#the room a ray finds across, at most, and the height a boundary edge counts within
kRayReach = 1000.0
kRayRise = 240.0
#walls are found across from stations this far apart along the road, closer than any post a body cannot pass
kWallStation = 8.0
#a node turning sharper than this that stands within the deviation of the chord between its neighbours is sideways
#jitter, not road, and a node risen above the chord by more than the rise over legs this short is a height spike
kSpikeTurn = np.radians(30)
kSpikeDeviation = 24.0
kSpikeLeg = 60.0
kSpikeRise = 6.0


def progress(points):
	return np.r_[0, np.cumsum(np.linalg.norm(np.diff(points[:, :2], axis=0), axis=1))]


def headings(points, at):
	"""the runtime's heading at each along, the chord kHeadingSpan either side, clockwise from +y"""
	along = progress(points)
	a = np.clip(at - kHeadingSpan, 0, along[-1])
	b = np.clip(at + kHeadingSpan, 0, along[-1])
	dx = np.interp(b, along, points[:, 0]) - np.interp(a, along, points[:, 0])
	dy = np.interp(b, along, points[:, 1]) - np.interp(a, along, points[:, 1])
	return np.arctan2(dx, dy)


def kinks(points, radius=kTightestRadius):
	"""alongs where the runtime's heading turns sharper than the radius over one kink step"""
	along = progress(points)
	at = np.arange(0, along[-1] + 1e-6, kKinkStep)
	h = headings(points, at)
	turn = np.abs(np.remainder(np.diff(h) + np.pi, 2 * np.pi) - np.pi)
	return at[1:][turn > kKinkStep / radius]


def normals(points):
	"""the right of the runtime's heading at each point"""
	h = headings(points, progress(points))
	return np.column_stack((np.cos(h), -np.sin(h)))


class Support:
	"""the corridor samples a moved point must stand on, every segment tested as the follower rows test it"""

	def __init__(self, corridor):
		self.points = corridor['points']
		self.tree = cKDTree(self.points)

	def snap(self, points):
		"""each point at the mean height of its samples near enough, and whether it has one"""
		distance, nearest = self.tree.query(points, k=4, distance_upper_bound=kRowReach)
		near = np.isfinite(distance)
		ok = near[:, 0]
		z = np.where(near, self.points[np.minimum(nearest, len(self.points) - 1), 2], 0)
		snapped = points.copy()
		snapped[ok, 2] = z[ok].sum(1) / near[ok].sum(1)
		return snapped, ok

	def segments(self, a, b):
		"""whether each straight segment stands: its line within kRowReach of a sample and kRowRise of its height"""
		length = np.linalg.norm(b[:, :2] - a[:, :2], axis=1)
		counts = np.ceil(np.maximum(length, 1) / 16).astype(int) + 1
		owner = np.repeat(np.arange(len(a)), counts)
		t = np.concatenate([np.linspace(0, 1, c) for c in counts]) if len(a) else np.zeros(0)
		line = a[owner] + (b[owner] - a[owner]) * t[:, None]
		distance, nearest = self.tree.query(line)
		bad = (distance > kRowReach) | (np.abs(line[:, 2] - self.points[nearest, 2]) > kRowRise)
		return ~np.bincount(owner, weights=bad, minlength=len(a)).astype(bool)

	def settle(self, old, new, mask):
		"""the masked points moved to new where they and the segments they touch still stand, the rest left as they
		were, and which moved"""
		snapped, ok = self.snap(new)
		mask = mask & ok
		result = old.copy()
		result[mask] = snapped[mask]
		while True:
			bad = ~self.segments(result[:-1], result[1:]) & (mask[:-1] | mask[1:])
			if not bad.any():
				return result, mask
			revert = np.zeros(len(mask), dtype=bool)
			revert[:-1] |= bad & mask[:-1]
			revert[1:] |= bad & mask[1:]
			mask &= ~revert
			result[revert] = old[revert]


def subdivide(route, support, step=kDense):
	"""each segment split into pieces of at least the step and under twice it, kept whole where a piece would not stand"""
	pieces = [route[:1]]
	for a, b in zip(route[:-1], route[1:]):
		for count in range(max(1, int(np.linalg.norm(b[:2] - a[:2]) // step)), 0, -1):
			points = a + (b - a) * (np.arange(1, count + 1) / count)[:, None]
			if count == 1 or support.segments(np.vstack((a, points[:-1])), points).all():
				break
		pieces.append(points)
	return np.vstack(pieces)


def thin(route, support, shortest):
	"""a node closer than the shortest to the node kept before it is dropped where the chord past it stands, else the
	node before it is where the chord to it stands, else the two become one at their middle where its chords stand,
	else the node slides on toward the next until it is the shortest away, where that stands. a pair the corridor
	admits no way round is kept and the follower refuses the road"""
	points = route.copy()
	kept = [0]
	for i in range(1, len(points)):
		if np.linalg.norm(points[i, :2] - points[kept[-1], :2]) < shortest:
			following = i + 1 if i + 1 < len(points) else None
			if following is not None and support.segments(points[kept[-1]][None], points[following][None])[0]:
				continue
			if len(kept) > 1 and support.segments(points[kept[-2]][None], points[i][None])[0]:
				kept[-1] = i
				continue
			middle = (points[kept[-1]] + points[i]) / 2
			if (len(kept) < 2 or support.segments(points[kept[-2]][None], middle[None])[0]) and (following is None
					or support.segments(middle[None], points[following][None])[0]):
				points[kept[-1]] = middle
				continue
			if following is not None:
				leg = points[following] - points[i]
				span = np.linalg.norm(leg[:2])
				for t in np.linspace(0, 1, 9)[1:]:
					slid = points[i] + leg * t
					if np.linalg.norm(slid[:2] - points[kept[-1], :2]) < shortest or span * (1 - t) < shortest:
						continue
					if support.segments(points[kept[-1]][None], slid[None])[0] and support.segments(slid[None], points[following][None])[0]:
						points[i] = slid
						break
		kept.append(i)
	return points[kept]


def surface_sides(points, right, road):
	"""the recognised road surface's reach left and right of each point along its right, walked across seams, and whether
	it stands on one"""
	tree = cKDTree(road[:, :2])
	paved = np.isfinite(tree.query(points[:, :2], distance_upper_bound=kSampleReach)[0])
	steps = np.arange(kSurfaceStep, kMaxReach, kSurfaceStep)
	reach = np.zeros((len(points), 2))
	for k, side in enumerate((-1, 1)):
		probe = points[:, None, :2] + right[:, None, :] * side * steps[None, :, None]
		hit = np.isfinite(tree.query(probe.reshape(-1, 2), distance_upper_bound=kSampleReach)[0]).reshape(len(points), -1)
		miss = np.zeros(len(points))
		alive = np.ones(len(points), dtype=bool)
		for j, step in enumerate(steps):
			reach[:, k] = np.where(alive & hit[:, j], step, reach[:, k])
			miss = np.where(hit[:, j], 0, miss + kSurfaceStep)
			alive &= miss <= kSurfaceGap
	reach[~paved] = 0
	return reach, paved


def _average(values, along, window):
	"""a triangular average over window either side, along the road"""
	result = np.empty_like(values)
	for i in range(len(values)):
		lo, hi = np.searchsorted(along, along[i] - window), np.searchsorted(along, along[i] + window, side='right')
		weight = 1 - np.abs(along[lo:hi] - along[i]) / window
		result[i] = (values[lo:hi] * weight).sum() / weight.sum()
	return result


def _widest(values, along, window):
	"""the value of largest magnitude within window either side, along the road"""
	result = np.empty_like(values)
	for i in range(len(values)):
		lo, hi = np.searchsorted(along, along[i] - window), np.searchsorted(along, along[i] + window, side='right')
		result[i] = values[lo + int(np.argmax(np.abs(values[lo:hi])))]
	return result


def _envelope(shift, along, slope):
	"""the shift field with no step steeper than slope between neighbours, each magnitude held under its neighbours' plus
	the slope times the road between them"""
	m = np.abs(shift).copy()
	for i in range(1, len(m)):
		m[i] = min(m[i], m[i - 1] + slope * (along[i] - along[i - 1]))
	for i in range(len(m) - 2, -1, -1):
		m[i] = min(m[i], m[i + 1] + slope * (along[i + 1] - along[i]))
	return np.sign(shift) * m


def recentre(points, corridor, floor, limit):
	"""points whose nearer surface edge is closer than the floor shift toward the surface middle, by what brings that
	side up to the floor or to the middle, capped by the limit, held and eased along the road and kept on the corridor.
	where the corridor refuses a point its shift is cut and the cut is eased into its neighbours, so no point is left
	standing beside moved ones as a kink. returns the points and each point's shift to the right"""
	right = normals(points)
	reach, paved = surface_sides(points, right, corridor['road'])
	left, rightward = reach[:, 0], reach[:, 1]
	short = np.minimum(left, rightward)
	want = np.where(paved & (short < floor), np.minimum(floor - short, np.abs(rightward - left) / 2), 0)
	want = np.clip(want * np.sign(rightward - left), -limit, limit)
	along = progress(points)
	slope = limit / kShiftWindow
	shift = _envelope(_average(_widest(want, along, kShiftWindow), along, kShiftWindow), along, slope)
	support = Support(corridor)
	everyone = np.ones(len(points), dtype=bool)
	moved, ok = points.copy(), everyone
	for attempt in range(6):
		trial = points.copy()
		trial[:, :2] += right * shift[:, None]
		moved, ok = support.settle(points, trial, everyone)
		if ok.all():
			break
		shift = _envelope(np.where(ok, shift, shift * .5 if attempt < 5 else 0), along, slope)
	if not ok.all():
		trial = points.copy()
		trial[:, :2] += right * shift[:, None]
		moved, ok = support.settle(points, trial, everyone)
		shift[~ok] = 0
	return moved, shift


def _window_mean(points, reach):
	count = max(1, int(round(reach / kDense)))
	padded = np.vstack([np.repeat(points[:1], count, 0), points, np.repeat(points[-1:], count, 0)])
	total = np.cumsum(np.vstack((np.zeros((1, points.shape[1])), padded)), axis=0)
	return (total[2 * count + 1:] - total[:-2 * count - 1]) / (2 * count + 1)


def straightened(route, near=64.0, ratio=3.0, knot=100.0, short=64.0, level=48.0, spacing=10.0, report=None, allowed=None):
	"""the route without the places it doubles back on itself: an out-and-back spur or a loop is cut where the road passes
	itself again, and a knot of short legs turning sharper than any ride can is opened. Only nodes are dropped, none moves,
	and with allowed(a, b) given a cut is made only where the leg that bridges it is allowed"""
	points = np.asarray(route)
	keep = list(range(len(points)))
	refused = set()

	def bridged(first, last):
		pair = (keep[first - 1], keep[last])
		if pair in refused:
			return False
		if allowed is None or allowed(points[pair[0]], points[pair[1]]):
			return True
		refused.add(pair)
		return False

	while True:
		xy, z = points[keep, :2], points[keep, 2]
		along = np.r_[0, np.cumsum(np.linalg.norm(np.diff(xy, axis=0), axis=1))]
		cut = None
		for i in range(len(keep) - 2):
			gap = np.linalg.norm(xy[i + 2:] - xy[i], axis=1)
			again = np.nonzero((gap < near) & (np.abs(z[i + 2:] - z[i]) < level) & (along[i + 2:] - along[i] > ratio * near))[0]
			for j in again[::-1]:
				if bridged(i + 1, i + 2 + j):
					cut = (i + 1, i + 2 + j, 'doubles back')
					break
			if cut:
				break
		if cut is None and len(keep) > 2:
			leg = np.diff(xy, axis=0)
			length = np.linalg.norm(leg, axis=1)
			heading = np.arctan2(leg[:, 0], leg[:, 1])
			turn = np.abs(np.degrees(np.remainder(np.diff(heading) + np.pi, 2 * np.pi) - np.pi))
			for at in np.nonzero((turn > knot) & (np.minimum(length[:-1], length[1:]) < short))[0] + 1:
				if bridged(at, at + 1):
					cut = (at, at + 1, 'knot')
					break
			if cut is None:
				#a leg left shorter than the follower reads loses its far end, the road's last node stays
				for near_end in np.nonzero(length < spacing)[0]:
					at = near_end + 1 if near_end + 1 < len(keep) - 1 else near_end
					if 0 < at < len(keep) - 1 and bridged(at, at + 1):
						cut = (at, at + 1, 'short leg')
						break
		if cut is None:
			return points[keep]
		if report is not None:
			report.append((cut[2], float(along[min(cut[1], len(keep) - 1)] - along[cut[0] - 1]), xy[cut[0] - 1].round().tolist()))
		del keep[cut[0]:cut[1]]


def smooth_bends(points, corridor, radius):
	"""ease every turn the runtime would read sharper than the radius, pulling the bent stretch sideways toward its local
	average and along it toward even spacing, a point only moving where it still stands on the corridor"""
	support = Support(corridor)
	for _ in range(kPasses):
		bent = kinks(points, radius)
		if not len(bent):
			break
		along = progress(points)
		mark = np.zeros(len(points), dtype=bool)
		for at in bent:
			mark[np.searchsorted(along, at - kBendMargin):np.searchsorted(along, at + kBendMargin, side='right')] = True
		mark[[0, -1]] = False
		tangent = np.gradient(points[:, :2], axis=0)
		side = np.column_stack((tangent[:, 1], -tangent[:, 0])) / np.maximum(np.linalg.norm(tangent, axis=1), 1e-6)[:, None]
		pull = ((_window_mean(points[:, :2], kPullReach) - points[:, :2]) * side).sum(1)
		forward = np.column_stack((-side[:, 1], side[:, 0]))
		even = ((_window_mean(points[:, :2], kDense) - points[:, :2]) * forward).sum(1)
		move = kPull * (pull[:, None] * side + even[:, None] * forward)
		move[~mark] = 0
		scale = mark.astype(float)
		for _ in range(4):
			target = points.copy()
			target[:, :2] += move * scale[:, None]
			settled, moved = support.settle(points, target, mark)
			if moved.sum() == mark.sum():
				break
			#where the corridor refuses a point its move is cut and the cut eased into its neighbours, since a point moved
			#beside a point held is a new kink
			magnitude = np.linalg.norm(move, axis=1)
			allowed = _envelope(np.where(moved, magnitude * scale, 0), along, kStepSlope)
			scale = np.where(magnitude > 0, allowed / np.maximum(magnitude, 1e-6), 0)
		if not moved.any():
			break
		points = settled
	return points


def places(alongs, points, gap=kBendMargin * 2):
	"""alongs grouped into stretches, each with its extent and middle point"""
	if not len(alongs):
		return []
	along = progress(points)
	groups = [[alongs[0], alongs[0]]]
	for at in alongs[1:]:
		if at - groups[-1][1] <= gap:
			groups[-1][1] = at
		else:
			groups.append([at, at])
	result = []
	for a, b in groups:
		mid = (a + b) / 2
		result.append(dict(begin=float(a), end=float(b), x=float(np.interp(mid, along, points[:, 0])),
			y=float(np.interp(mid, along, points[:, 1])), z=float(np.interp(mid, along, points[:, 2]))))
	return result


def offsets(points, reference):
	"""each point's plan distance to the reference polyline"""
	a, b = reference[:-1, :2], reference[1:, :2]
	d = b - a
	length = np.maximum((d ** 2).sum(1), 1e-9)
	tree = cKDTree((a + b) / 2)
	reach = np.sqrt(length.max()) / 2 + 1
	result = np.empty(len(points))
	for i, p in enumerate(points[:, :2]):
		near = np.asarray(tree.query_ball_point(p, tree.query(p)[0] + reach), dtype=int)
		t = np.clip(((p - a[near]) * d[near]).sum(1) / length[near], 0, 1)
		result[i] = np.hypot(*(p - (a[near] + t[:, None] * d[near])).T).min()
	return result


def ray_room(stations, right, edges, z):
	"""distance from each station along +right and -right to the nearest boundary edge at its height, the reach where
	none is crossed. edges as (n, 2, 3)"""
	room = np.full((len(stations), 2), kRayReach)
	if not len(edges):
		return room
	a, b = edges[:, 0], edges[:, 1]
	middle = (a[:, :2] + b[:, :2]) / 2
	tree = cKDTree(middle)
	half = float(np.linalg.norm(b[:, :2] - a[:, :2], axis=1).max()) / 2
	for i, near in enumerate(tree.query_ball_point(stations[:, :2], kRayReach + half)):
		if not near:
			continue
		near = np.asarray(near)
		ea, eb = a[near], b[near]
		e = eb[:, :2] - ea[:, :2]
		w = ea[:, :2] - stations[i, :2]
		for k, side in enumerate((-1, 1)):
			r = right[i] * side
			cross = r[0] * e[:, 1] - r[1] * e[:, 0]
			with np.errstate(divide='ignore', invalid='ignore'):
				t = (w[:, 0] * e[:, 1] - w[:, 1] * e[:, 0]) / cross
				u = (w[:, 0] * r[1] - w[:, 1] * r[0]) / cross
			hit = np.isfinite(t) & (t >= 0) & (u >= 0) & (u <= 1)
			hit &= np.abs(ea[:, 2] + (eb[:, 2] - ea[:, 2]) * np.clip(u, 0, 1) - z[i]) <= kRayRise
			if hit.any():
				room[i, k] = min(kRayReach, float(t[hit].min()))
	return room


def _stations(route, step):
	"""the nodes and the stations on each segment at most the step apart, each station's nearer and farther node and its
	right"""
	nodes = np.arange(len(route))
	stations, nearer, farther, directions = [route[:, :3]], [nodes], [nodes], [normals(route)]
	for i in range(len(route) - 1):
		a, b = route[i], route[i + 1]
		span = np.linalg.norm(b[:2] - a[:2])
		count = max(1, int(np.ceil(span / step)))
		t = (np.arange(count) + .5) / count
		stations.append(a + (b - a) * t[:, None])
		nearer.append(np.where(t < .5, i, i + 1))
		farther.append(np.where(t < .5, i + 1, i))
		d = (b[:2] - a[:2]) / max(span, 1e-6)
		directions.append(np.repeat([[d[1], -d[0]]], count, 0))
	return np.vstack(stations), np.concatenate(nearer), np.concatenate(farther), np.vstack(directions)


def node_room(route, edges, step=32.0, walls=None, floors=None):
	"""each node's room left and right to the navmesh boundary, the least of the rays cast from the node and from the
	stations the step apart on the half of each of its segments nearest it, and to the walls of road_network.statics walls
	over the floor each station stands on when given, from stations kWallStation apart on the whole of each of its
	segments, so the reach read between two nodes never passes a wall beside the segment"""
	stations, nearer, _, directions = _stations(route, step)
	room = np.full((len(route), 2), kRayReach)
	np.minimum.at(room, nearer, ray_room(stations, directions, edges, stations[:, 2]))
	if walls is not None and len(walls):
		from road_network.corridor import wall_rays
		stations, nearer, farther, directions = _stations(route, kWallStation)
		rays = wall_rays(stations, directions, walls, kRayReach, floors)[0]
		np.minimum.at(room, nearer, rays)
		np.minimum.at(room, farther, rays)
	return room


def despike(points, support=None, turn=kSpikeTurn, deviation=kSpikeDeviation, protect=None, index=False):
	"""nodes that are sideways jitter are dropped: a node whose heading turns sharper than the turn yet stands within the
	deviation of the chord between its neighbours, or within twice it over a leg too short to turn in, the chord standing
	on the corridor when one is given. a node's height spiking above its neighbours over short legs is set to theirs. the
	columns past x y z ride with their nodes. protected nodes are neither dropped nor moved, so tarmac two roads share
	keeps one geometry when the second is cleaned to the first's decisions. with index the surviving nodes' original
	positions come back too"""
	points = np.asarray(points, dtype=float).copy()
	held = np.zeros(len(points), dtype=bool) if protect is None else np.asarray(protect, dtype=bool).copy()
	where = np.arange(len(points))
	for _ in range(16):
		if len(points) < 3:
			break
		a, b, c = points[:-2, :2], points[1:-1, :2], points[2:, :2]
		ab, bc = b - a, c - b
		bend = np.abs(np.remainder(np.arctan2(bc[:, 1], bc[:, 0]) - np.arctan2(ab[:, 1], ab[:, 0]) + np.pi, 2 * np.pi) - np.pi)
		chord = c - a
		length = np.maximum(np.linalg.norm(chord, axis=1), 1e-6)
		off = np.abs((b - a)[:, 0] * chord[:, 1] - (b - a)[:, 1] * chord[:, 0]) / length
		legs = np.minimum(np.linalg.norm(ab, axis=1), np.linalg.norm(bc, axis=1))
		#a wider excursion over a leg too short to turn in is jitter too
		spike = (bend > turn) & ((off <= deviation) | ((legs <= kSpikeLeg) & (off <= 2 * deviation))) & ~held[1:-1]
		if support is not None and spike.any():
			which = np.flatnonzero(spike)
			stands = support.segments(points[which], points[which + 2])
			spike[which[~stands]] = False
		if not spike.any():
			break
		drop = np.zeros(len(points), dtype=bool)
		previous = -2
		for i in np.flatnonzero(spike) + 1:
			if i - previous < 2:
				continue
			drop[i] = True
			previous = i
		points, held, where = points[~drop], held[~drop], where[~drop]
	for _ in range(4):
		if len(points) < 3:
			break
		a, b, c = points[:-2], points[1:-1], points[2:]
		legs = np.maximum(np.linalg.norm((b - a)[:, :2], axis=1), np.linalg.norm((c - b)[:, :2], axis=1))
		run = np.maximum(np.linalg.norm((c - a)[:, :2], axis=1), 1e-6)
		t = ((b - a)[:, :2] * (c - a)[:, :2]).sum(1) / run ** 2
		level = a[:, 2] + np.clip(t, 0, 1) * (c[:, 2] - a[:, 2])
		rise = (legs <= kSpikeLeg) & (np.abs(b[:, 2] - level) > kSpikeRise) & ~held[1:-1]
		if not rise.any():
			break
		points[1:-1, 2] = np.where(rise, level, b[:, 2])
	return (points, where) if index else points


def despike_shared(roads):
	"""the roads despiked in turn, a node a road shares with one cleaned before it taking that road's decision: dropped
	with it, else kept where it is at its height, so shared tarmac keeps one geometry across the roads that run it"""
	seen = {}
	out = []
	for data in roads:
		data = np.asarray(data, dtype=float).copy()
		keys = [tuple(np.round(p[:2], 2)) for p in data]
		keep = np.ones(len(data), dtype=bool)
		protect = np.zeros(len(data), dtype=bool)
		for i, key in enumerate(keys):
			if key in seen:
				kept, z = seen[key]
				keep[i] = kept
				if kept:
					protect[i] = True
					data[i, 2] = z
		data, keys = data[keep], [k for k, on in zip(keys, keep) if on]
		cleaned, where = despike(data, protect=protect[keep], index=True)
		survived = set(where.tolist())
		for i, key in enumerate(keys):
			if key not in seen:
				seen[key] = (i in survived, float(cleaned[where.tolist().index(i), 2]) if i in survived else 0.0)
		out.append(cleaned)
	return out
