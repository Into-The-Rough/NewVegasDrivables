"""Remap the wooden cart's body onto its board sheet at one texel density, grain down each plank.

The converted model stretched the wood up to 45 times across the grain. Each flat run of faces is laid out flat, like
faces share texels, and the boxes pack round the shafts and wheels, which keep their places. The baked shading follows
each face to where it sits on the sheet."""
import io
import os
import struct
import sys
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage
from build_alien_craft import load
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
NIF = ROOT / 'mod/meshes/drivables/wooden_cart/wooden_cart.nif'
#the body's vertices and texture coordinates as build_cart.py makes them, five floats a vertex
SOURCE = ROOT / 'assets/work/wooden_cart/body_source.npy'
#blurred brightness of the source model's base colour sheet, in the source layout
SHADE = ROOT / 'assets/source/wooden-cart/shade.png'
SIZE = 1024
BOARD_WIDTH = 26
#texels to the unit, the most the room round the shafts and wheels allows
DENSITY = 2.8
PAD = 2
KEEP = 3
MERGE_DEG = 10.0
SPLIT_DEG = 25.0
#faces within this share of each other's size share texels
PAIR = 0.85
SHARE = 4
SMALL = 900
SMALL_SHARE = 8
#a face under this many times as long as it is wide may be boarded either way
TURN = 2.5
EVEN = 1.02


class Sets:
	def __init__(self, count):
		self.parent = list(range(count))

	def find(self, x):
		while self.parent[x] != x:
			self.parent[x] = self.parent[self.parent[x]]
			x = self.parent[x]
		return x

	def join(self, a, b):
		self.parent[self.find(b)] = self.find(a)


def shapes(data):
	return {block.name.decode(): block for block in data.roots[0].tree() if isinstance(block, N.NiTriShape)}


def arrays(shape):
	geometry = shape.data
	return (np.array([[p.x, p.y, p.z] for p in geometry.vertices]), np.array([[c.u, c.v] for c in geometry.uv_sets[0]]),
		np.array([list(tri) for tri in geometry.get_triangles()]))


def analyse(v, t):
	"""face normals and areas, the welded plank each face belongs to and the flat run it is laid out with"""
	key = {}
	pid = np.array([key.setdefault(tuple(np.round(p, 3)), len(key)) for p in v])
	fn = np.cross(v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]])
	area = np.linalg.norm(fn, axis=1) / 2
	fn = fn / np.maximum(np.linalg.norm(fn, axis=1, keepdims=True), 1e-12)
	#triangles joined through shared vertex indices keep one coordinate per vertex
	index = Sets(len(v))
	for a, b, c in t:
		index.join(a, b)
		index.join(a, c)
	chart = np.array([index.find(tri[0]) for tri in t])
	weld = Sets(len(key))
	for a, b, c in pid[t]:
		weld.join(a, b)
		weld.join(a, c)
	plank = np.array([weld.find(pid[tri[0]]) for tri in t])
	#charts that meet nearly flat across a welded edge share one projection
	edges = {}
	for i, tri in enumerate(pid[t]):
		for a, b in ((tri[0], tri[1]), (tri[1], tri[2]), (tri[2], tri[0])):
			edges.setdefault((min(a, b), max(a, b)), []).append(i)
	ids = {c: k for k, c in enumerate(np.unique(chart))}
	merged = Sets(len(ids))
	limit = np.cos(np.radians(MERGE_DEG))
	for tris in edges.values():
		for i in tris:
			for j in tris:
				if i < j and fn[i] @ fn[j] > limit:
					merged.join(ids[chart[i]], ids[chart[j]])
	run = np.array([merged.find(ids[c]) for c in chart])
	#a merged run that curls too far goes back to its charts
	group = np.empty(len(t), dtype=int)
	count = 0
	for g in np.unique(run):
		tris = np.where(run == g)[0]
		mean = (fn[tris] * area[tris, None]).sum(0)
		mean /= np.linalg.norm(mean) + 1e-12
		if np.degrees(np.arccos(np.clip(fn[tris] @ mean, -1, 1))).max() > SPLIT_DEG:
			for c in np.unique(chart[tris]):
				group[tris[chart[tris] == c]] = count
				count += 1
		else:
			group[tris] = count
			count += 1
	return fn, area, plank, group


def frames(v, t, fn, area, plank, group):
	"""per group its grain and cross axes in the group's plane, the grain along the long side"""
	axes = {}
	for c in np.unique(plank):
		points = v[np.unique(t[plank == c])]
		centred = points - points.mean(0)
		_, vectors = np.linalg.eigh(centred.T @ centred)
		axes[c] = (vectors[:, 2], vectors[:, 1])
	out = {}
	for g in np.unique(group):
		tris = np.where(group == g)[0]
		normal = (fn[tris] * area[tris, None]).sum(0)
		normal /= np.linalg.norm(normal)
		points = v[np.unique(t[tris])]
		centred = points - points.mean(0)
		flat = centred - np.outer(centred @ normal, normal)
		_, vectors = np.linalg.eigh(flat.T @ flat)
		major = vectors[:, 2]
		spans = [np.ptp(flat @ vectors[:, 2]), np.ptp(flat @ vectors[:, 1])]
		grain = major
		#a face with no long side takes its plank's
		if spans[0] < 1.5 * max(spans[1], 1e-6):
			for candidate in axes[plank[tris[0]]]:
				lying = candidate - (candidate @ normal) * normal
				if np.linalg.norm(lying) > 0.5:
					grain = lying / np.linalg.norm(lying)
					break
		grain = grain - (grain @ normal) * normal
		grain /= np.linalg.norm(grain)
		#one sign for the grain so twins map alike
		if grain[np.argmax(np.abs(grain))] < 0:
			grain = -grain
		out[g] = (grain, np.cross(grain, normal))
	return out


def footprint(shape, grow):
	_, uv, t = arrays(shape)
	image = Image.new('L', (SIZE, SIZE), 0)
	draw = ImageDraw.Draw(image)
	for tri in t:
		draw.polygon([tuple(p) for p in uv[tri] * SIZE], fill=255, outline=255)
	mask = np.asarray(image) > 0
	return ndimage.binary_dilation(mask, iterations=grow) if grow else mask


def sample(image, uv):
	x = np.clip(uv[:, 0] * SIZE - 0.5, 0, SIZE - 1.001)
	y = np.clip(uv[:, 1] * SIZE - 0.5, 0, SIZE - 1.001)
	x0, y0 = x.astype(int), y.astype(int)
	fx, fy = x - x0, y - y0
	return (image[y0, x0] * (1 - fx) * (1 - fy) + image[y0, x0 + 1] * fx * (1 - fy)
		+ image[y0 + 1, x0] * (1 - fx) * fy + image[y0 + 1, x0 + 1] * fx * fy)


def empty(mask, w, h):
	"""top left corners where a w by h box covers no texel of the mask"""
	total = np.pad(mask.astype(np.int32).cumsum(0).cumsum(1), ((1, 0), (1, 0)))
	return (total[h:, w:] - total[:-h, w:] - total[h:, :-w] + total[:-h, :-w]) == 0


def layout(every):
	v, _, t = arrays(every['CartBody'])
	source = np.load(SOURCE).astype(float)
	assert np.array_equal(source[:, :3], v), 'the body is not the one its source mapping was kept from'
	uv = source[:, 3:]
	fn, area, plank, group = analyse(v, t)
	shade = np.asarray(Image.open(SHADE).convert('L')).astype(float)
	#the source layout's winding in the image tells which way u runs
	du1, dv1 = (uv[t[:, 1]] - uv[t[:, 0]]).T
	du2, dv2 = (uv[t[:, 2]] - uv[t[:, 0]]).T
	handed = 1.0 if (area * np.sign(du1 * dv2 - du2 * dv1)).sum() >= 0 else -1.0
	items = []
	for g, (grain, cross) in frames(v, t, fn, area, plank, group).items():
		tris = np.where(group == g)[0]
		verts = np.unique(t[tris])
		flat = np.c_[v[verts] @ cross, v[verts] @ grain]
		a, b, c = (np.searchsorted(verts, k) for k in t[tris[0]])
		p, q = flat[b] - flat[a], flat[c] - flat[a]
		if np.sign(p[0] * q[1] - p[1] * q[0]) != handed:
			flat[:, 0] = -flat[:, 0]
		flat -= flat.min(0)
		tone = (sample(shade, uv[t[tris]].mean(1)) * area[tris]).sum() / area[tris].sum()
		items.append(dict(tris=tris, verts=verts, flat=flat, w=flat[:, 0].max(), h=flat[:, 1].max(), tone=tone))
	items.sort(key=lambda item: -(item['w'] * item['h']))
	#twins and near twins share texels, the closest in baked tone first
	stacks, used = [], set()
	for k, item in enumerate(items):
		if k in used:
			continue
		used.add(k)
		stack = [item]
		room = SMALL_SHARE if item['w'] * item['h'] * DENSITY * DENSITY < SMALL else SHARE
		while len(stack) < room:
			best = None
			for j in range(k + 1, len(items)):
				other = items[j]
				if j in used or other['w'] > item['w'] + 0.01 or other['h'] > item['h'] + 0.01:
					continue
				if other['w'] < PAIR * item['w'] - 0.5 or other['h'] < PAIR * item['h'] - 0.5:
					continue
				gap = abs(other['tone'] - item['tone'])
				if best is None or gap < best[0]:
					best = (gap, j)
			if best is None:
				break
			used.add(best[1])
			stack.append(items[best[1]])
		stacks.append(stack)
	kept = footprint(every['CartShafts'], KEEP) | footprint(every['CartWheelL'], KEEP) | footprint(every['CartWheelR'], KEEP)
	crates = np.zeros_like(kept)
	for name, shape in every.items():
		if 'Crates' in name:
			crates |= footprint(shape, 0)
	taken = kept.copy()
	#the tall free runs are scarce, long pieces claim them first, widest of each length first
	stacks.sort(key=lambda stack: (-round(stack[0]['h'] / 10), -(stack[0]['w'] * stack[0]['h'])))
	columns = np.arange(SIZE)
	for stack in stacks:
		first = stack[0]
		spot = None
		for turned in ((False, True) if first['h'] < TURN * first['w'] else (False,)):
			across, along = (first['h'], first['w']) if turned else (first['w'], first['h'])
			w = int(np.ceil(across * DENSITY)) + 2 * PAD + 1
			h = int(np.ceil(along * DENSITY)) + 2 * PAD + 1
			if w >= SIZE or h >= SIZE:
				continue
			ok = empty(taken, w, h)
			#room the crates do not draw from is used first, so their look moves least
			clear = empty(taken | crates, w, h)
			if clear.any():
				ok = clear
			#a narrow piece stays inside one board, a wide one starts on a seam
			inner = (columns[:ok.shape[1]] + PAD) % BOARD_WIDTH
			if w - 2 * PAD <= BOARD_WIDTH - 2:
				good = (inner >= 1) & (inner + w - 2 * PAD <= BOARD_WIDTH - 1)
			else:
				good = inner == 0
			spots = np.argwhere(ok & good[None, :])
			if not len(spots):
				spots = np.argwhere(ok)
			if len(spots):
				spot = spots[np.lexsort((spots[:, 0], spots[:, 1]))[0]]
				break
		assert spot is not None, 'the body does not pack at this density'
		y, x = spot
		taken[y:y + h, x:x + w] = True
		for item in stack:
			if turned:
				item['flat'] = np.c_[first['h'] - item['flat'][:, 1], item['flat'][:, 0]]
			item['at'] = (x + PAD + 0.5, y + PAD + 0.5)
		first['box'] = (x, y, w, h)
	new = uv.copy()
	boxes = np.zeros((SIZE, SIZE), np.int32)
	for stack in stacks:
		x, y, w, h = stack[0]['box']
		boxes[y:y + h, x:x + w] += 1
		for item in stack:
			new[item['verts']] = (item['flat'] * DENSITY + item['at']) / SIZE
	assert new.min() >= 0 and new.max() <= 1
	assert boxes.max() == 1 and not (boxes.astype(bool) & kept).any(), 'a box lies on another, the shafts or a wheel'
	return dict(v=v, t=t, uv=uv, new=new, stacks=stacks, shade=shade)


def reproject(plan):
	"""the source shade carried through each face to where the face sits, stacked faces averaged"""
	uv, new, t, shade = plan['uv'], plan['new'], plan['t'], plan['shade']
	total = np.zeros((SIZE, SIZE))
	count = np.zeros((SIZE, SIZE))
	for stack in plan['stacks']:
		for item in stack:
			value = np.zeros((SIZE, SIZE))
			hit = np.zeros((SIZE, SIZE), bool)
			for tri in t[item['tris']]:
				p = new[tri] * SIZE
				x0, y0 = np.maximum(np.floor(p.min(0) - 1).astype(int), 0)
				x1, y1 = np.minimum(np.ceil(p.max(0) + 1).astype(int), SIZE)
				gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
				d = (p[1, 1] - p[2, 1]) * (p[0, 0] - p[2, 0]) + (p[2, 0] - p[1, 0]) * (p[0, 1] - p[2, 1])
				if abs(d) < 1e-9:
					continue
				a = ((p[1, 1] - p[2, 1]) * (gx - p[2, 0]) + (p[2, 0] - p[1, 0]) * (gy - p[2, 1])) / d
				b = ((p[2, 1] - p[0, 1]) * (gx - p[2, 0]) + (p[0, 0] - p[2, 0]) * (gy - p[2, 1])) / d
				c = 1 - a - b
				#slack so thin faces still own their texels
				slack = 0.75 / max(np.sqrt(abs(d)), 1e-6)
				inside = (a >= -slack) & (b >= -slack) & (c >= -slack)
				if not inside.any():
					continue
				weights = np.clip(np.stack([a[inside], b[inside], c[inside]], 1), 0, 1)
				weights /= weights.sum(1, keepdims=True)
				value[y0:y1, x0:x1][inside] = sample(shade, weights @ uv[tri])
				hit[y0:y1, x0:x1][inside] = True
			total += value * hit
			count += hit
	out = shade.copy()
	for stack in plan['stacks']:
		x, y, w, h = stack[0]['box']
		hits = count[y:y + h, x:x + w]
		if not (hits > 0).any():
			continue
		mean = np.where(hits > 0, total[y:y + h, x:x + w] / np.maximum(hits, 1), 0)
		#texels of the box no face covers take their nearest neighbour's
		_, (iy, ix) = ndimage.distance_transform_edt(hits == 0, return_indices=True)
		out[y:y + h, x:x + w] = mean[iy, ix]
	return np.clip(out.round(), 0, 255)


def carried_shade():
	"""the baked shading with the body's part moved to the body's layout"""
	return reproject(layout(shapes(load(NIF))))


def stretch(v, uv, t):
	"""per face, how many times further the sheet runs one way than the other"""
	a, c = v[t[:, 1]] - v[t[:, 0]], v[t[:, 2]] - v[t[:, 0]]
	ua, uc = (uv[t[:, 1]] - uv[t[:, 0]]) * SIZE, (uv[t[:, 2]] - uv[t[:, 0]]) * SIZE
	out = []
	for i in range(len(t)):
		normal = np.cross(a[i], c[i])
		if np.linalg.norm(normal) < 1e-9 or abs(ua[i, 0] * uc[i, 1] - ua[i, 1] * uc[i, 0]) < 1e-12:
			continue
		e1 = a[i] / np.linalg.norm(a[i])
		e2 = np.cross(normal, e1)
		e2 /= np.linalg.norm(e2)
		plane = np.array([[a[i] @ e1, c[i] @ e1], [a[i] @ e2, c[i] @ e2]])
		high, low = np.linalg.svd(np.stack([ua[i], uc[i]], 1) @ np.linalg.inv(plane), compute_uv=False)
		out.append(high / low)
	return np.array(out)


def span(blob, values, width):
	"""where an array of the body's sits in the file"""
	packed = struct.pack('<%df' % (len(values) * width), *[x for value in values for x in value])
	at = blob.find(packed)
	assert at > 0 and blob.find(packed, at + 1) < 0
	return at, at + len(packed)


def record():
	"""keep the body's mapping as build_cart.py made it"""
	v, uv, _ = arrays(shapes(load(NIF))['CartBody'])
	np.save(SOURCE, np.hstack((v, uv)).astype('<f4'))


def main():
	before = NIF.read_bytes()
	data = load(NIF)
	every = shapes(data)
	body = every['CartBody'].data
	plan = layout(every)
	spans = [span(before, [(c.u, c.v) for c in body.uv_sets[0]], 2)]
	spans += [span(before, [(p.x, p.y, p.z) for p in field], 3) for field in (body.tangents, body.bitangents)]
	for slot, (u, v) in zip(body.uv_sets[0], plan['new']):
		slot.u, slot.v = float(u), float(v)
	every['CartBody'].update_tangent_space()
	stream = io.BytesIO()
	data.write(stream)
	after = stream.getvalue()
	assert len(after) == len(before)
	changed = np.flatnonzero(np.frombuffer(before, np.uint8) != np.frombuffer(after, np.uint8))
	assert all(any(low <= at < high for low, high in spans) for at in changed), 'bytes changed outside the body mapping'
	was, now = stretch(plan['v'], plan['uv'], plan['t']), stretch(plan['v'], plan['new'], plan['t'])
	assert now.max() <= EVEN, now.max()
	NIF.write_bytes(after)
	print('body stretch median %.2f worst %.2f from median %.2f worst %.2f, %d faces in %d boxes, %d bytes changed' % (
		np.median(now), now.max(), np.median(was), was.max(), sum(len(s) for s in plan['stacks']), len(plan['stacks']), len(changed)))


if __name__ == '__main__':
	#pyffi orders the file's blocks by hash
	if os.environ.get('PYTHONHASHSEED') != '0':
		os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))
	main()
