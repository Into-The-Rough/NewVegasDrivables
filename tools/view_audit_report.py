"""Measure first-person view audit shots against each vehicle's NIF.

Reads the `view audit: shot` lines from a DrivablesNVSE log, loads each logged model, and for
every shot reports the nearest surface to the eye, the first surface along the view direction and
the first surface straight up, all in the vehicle model's own space. Writes report.json and
thumbnails next to the shots.
"""
import argparse
import json
import math
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from pyffi.formats.nif import NifFormat

sys.path.insert(0, str(Path(__file__).resolve().parent))
from build_alien_craft import local_matrix  # noqa: E402
from build_vehicle_onebody import load  # noqa: E402

SHOT = re.compile(r'view audit: shot (\d+) veh (\w+) base (\w+) section (\S+) view (\w+) file (\S+) model (\S+) '
	r'anchor (\d) eye ([-\d.]+)/([-\d.]+)/([-\d.]+) camera (\d) ([-\d.]+)/([-\d.]+)/([-\d.]+) scale ([-\d.]+) pov (\d)')
SEAT = re.compile(r'driver body (?:car interaction pack )?active base (\w+) (?:seat|standing) ([-\d.]+)/([-\d.]+)/([-\d.]+)')
SKIP = re.compile(r'view audit: skipped (\S+) \((.*)\)')
#yaw turns right from the heading, pitch is positive down, the model has x forward and y left
VIEWS = {'front': (0.0, 0.0), 'dash': (0.0, 0.35), 'left': (-1.22, 0.0), 'right': (1.22, 0.0), 'back': (math.pi, 0.0)}


def parse(log):
	shots, seats, skipped = [], {}, []
	for line in log.read_text(encoding='utf-8', errors='replace').splitlines():
		if (m := SHOT.search(line)):
			g = m.groups()
			shot = {'shot': int(g[0]), 'base': g[2], 'section': g[3], 'view': g[4], 'file': g[5],
				'model': g[6], 'anchor': g[7] == '1', 'eye': [float(v) for v in g[8:11]],
				'camera': [float(v) for v in g[12:15]], 'scale': float(g[15]), 'pov': int(g[16])}
			gap = math.dist(shot['eye'], shot['camera']) if g[11] == '1' else None
			#a shot only measures the head eye when first person rendered from that eye
			shot['invalid'] = ('third person' if shot['pov'] != 1 else 'no head eye' if not shot['anchor']
				else 'no camera' if gap is None else f'camera {gap:.0f} u from the eye' if gap > 2 else '')
			shots.append(shot)
		elif (m := SEAT.search(line)):
			seats[m.group(1).upper()] = [float(v) for v in m.groups()[1:]]
		elif (m := SKIP.search(line)):
			skipped.append({'section': m.group(1), 'reason': m.group(2)})
	return shots, seats, skipped


def triangles(path):
	data = load(path)
	root = data.roots[0]
	out = []

	def visit(node, matrix):
		if node.flags & 1:
			return
		#glass is alpha blended and the driver sees through it
		blended = any(isinstance(prop, NifFormat.NiAlphaProperty) and prop.flags & 1
			for prop in getattr(node, 'properties', []) if prop is not None)
		if isinstance(node, NifFormat.NiTriBasedGeom) and node.data is not None and not blended:
			verts = np.array([[v.x, v.y, v.z, 1.0] for v in node.data.vertices])
			tris = np.array(list(node.data.get_triangles()), dtype=int) if len(verts) else np.zeros((0, 3), int)
			if len(tris):
				world = (matrix @ verts.T).T[:, :3]
				out.append(world[tris])
		for child in getattr(node, 'children', []) or []:
			if child is not None:
				visit(child, matrix @ local_matrix(child))

	#the engine replaces the root transform with the reference's placement
	for child in root.children:
		if child is not None:
			visit(child, local_matrix(child))
	return np.concatenate(out) if out else np.zeros((0, 3, 3))


def nearest(point, tris):
	a, b, c = tris[:, 0], tris[:, 1], tris[:, 2]
	ab, ac, ap = b - a, c - a, point - a
	d1, d2 = np.einsum('ij,ij->i', ab, ap), np.einsum('ij,ij->i', ac, ap)
	n = np.cross(ab, ac)
	nn = np.einsum('ij,ij->i', n, n)
	ok = nn > 1e-12
	aa, bb, cc = np.einsum('ij,ij->i', ab, ab), np.einsum('ij,ij->i', ab, ac), np.einsum('ij,ij->i', ac, ac)
	den = aa * cc - bb * bb
	den = np.where(np.abs(den) < 1e-12, 1e-12, den)
	u = (cc * d1 - bb * d2) / den
	v = (aa * d2 - bb * d1) / den
	inside = ok & (u >= 0) & (v >= 0) & (u + v <= 1)
	plane = np.abs(np.einsum('ij,ij->i', n, ap)) / np.sqrt(np.where(ok, nn, 1))
	best = np.where(inside, plane, np.inf)
	for p, q in ((a, b), (b, c), (c, a)):
		e = q - p
		t = np.clip(np.einsum('ij,ij->i', point - p, e) / np.maximum(np.einsum('ij,ij->i', e, e), 1e-12), 0, 1)
		closest = p + e * t[:, None]
		best = np.minimum(best, np.linalg.norm(point - closest, axis=1))
	return float(best.min()) if len(best) else None


def first_hit(origin, direction, tris):
	a, b, c = tris[:, 0], tris[:, 1], tris[:, 2]
	e1, e2 = b - a, c - a
	p = np.cross(direction, e2)
	det = np.einsum('ij,ij->i', e1, p)
	ok = np.abs(det) > 1e-9
	inv = np.where(ok, 1.0 / np.where(ok, det, 1), 0)
	s = origin - a
	u = np.einsum('ij,ij->i', s, p) * inv
	q = np.cross(s, e1)
	v = np.einsum('j,ij->i', direction, q) * inv
	t = np.einsum('ij,ij->i', e2, q) * inv
	hit = ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0.01)
	return float(t[hit].min()) if hit.any() else None


def direction(view):
	yaw, pitch = VIEWS[view]
	return np.array([math.cos(yaw) * math.cos(pitch), -math.sin(yaw) * math.cos(pitch), -math.sin(pitch)])


NEAR_PLANE, CLOSE, REACH = 10.0, 60.0, 400.0
GRID_X, GRID_Y, HFOV, ASPECT = 48, 27, 90.0, 9 / 16


def view_grid(view):
	#rays through the rendered frame, left to right and bottom to top
	yaw, _ = VIEWS[view]
	forward = direction(view)
	right = np.array([-math.sin(yaw), -math.cos(yaw), 0.0])
	up = np.cross(right, forward)
	half = math.tan(math.radians(HFOV / 2))
	sx, sy = np.meshgrid(np.linspace(-1, 1, GRID_X), np.linspace(-1, 1, GRID_Y))
	rays = forward + (sx * half)[..., None] * right + (sy * half * ASPECT)[..., None] * up
	rays /= np.linalg.norm(rays, axis=-1, keepdims=True)
	return rays.reshape(-1, 3), sx.ravel(), sy.ravel()


def frame_depths(origin, rays, tris):
	centre = tris.mean(axis=1)
	radius = np.linalg.norm(tris - centre[:, None], axis=2).max(axis=1)
	tris = tris[np.linalg.norm(centre - origin, axis=1) - radius < REACH]
	depth = np.full(len(rays), np.inf)
	if not len(tris):
		return depth
	a, e1, e2 = tris[:, 0], tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]
	s = origin - a
	q = np.cross(s, e1)
	t_num = np.einsum('ij,ij->i', e2, q)
	for start in range(0, len(rays), 64):
		d = rays[start:start + 64]
		p = np.cross(d[:, None, :], e2[None])
		det = np.einsum('ij,rij->ri', e1, p)
		ok = np.abs(det) > 1e-9
		inv = np.where(ok, 1.0 / np.where(ok, det, 1), 0)
		u = np.einsum('ij,rij->ri', s, p) * inv
		v = np.einsum('rj,ij->ri', d, q) * inv
		t = t_num[None] * inv
		hit = ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 0.01)
		depth[start:start + 64] = np.where(hit, t, np.inf).min(axis=1)
	return depth


def frame_metrics(eye, view, tris, preview):
	rays, sx, sy = view_grid(view)
	depth = frame_depths(eye, rays, tris)
	centre = (np.abs(sx) <= 0.5) & (np.abs(sy) <= 0.5)
	if preview is not None:
		shade = np.clip(np.where(np.isfinite(depth), depth, REACH) / REACH, 0, 1)
		image = (shade.reshape(GRID_Y, GRID_X)[::-1] * 255).astype(np.uint8)
		Image.fromarray(image).resize((GRID_X * 8, GRID_Y * 8), Image.NEAREST).save(preview)
	body = np.isfinite(depth)
	lower, middle = sy < 0, np.abs(sy) <= 1 / 3
	return {'clipped': float((depth < NEAR_PLANE).mean()), 'blocked': float((depth[centre] < CLOSE).mean()),
		'dash': float(body[lower].mean()), 'middle': float(body[middle].mean()), 'cover': float(body.mean()),
		'ahead': float(depth[len(depth) // 2]) if np.isfinite(depth[len(depth) // 2]) else None}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument('--log', type=Path, required=True)
	parser.add_argument('--shots', type=Path, required=True)
	parser.add_argument('--meshes', type=Path, action='append', required=True)
	parser.add_argument('--out', type=Path, required=True)
	parser.add_argument('--thumb', type=int, default=800)
	parser.add_argument('--depth', action='store_true', help='write a depth preview per shot')
	args = parser.parse_args()
	shots, seats, skipped = parse(args.log)
	args.out.mkdir(parents=True, exist_ok=True)
	(args.out / 'thumbs').mkdir(exist_ok=True)
	if args.depth:
		(args.out / 'depth').mkdir(exist_ok=True)
	meshes = {}
	vehicles = {}
	for shot in shots:
		model = shot['model']
		if model not in meshes:
			path = next((root / model.replace('\\', '/') for root in args.meshes
				if (root / model.replace('\\', '/')).exists()), None)
			meshes[model] = triangles(path) if path else None
			print(f'{model}: {"missing" if path is None else len(meshes[model])} triangles')
		tris = meshes[model]
		eye = np.array(shot['eye']) / (shot['scale'] or 1)
		metrics = {'clipped': None, 'blocked': None, 'ahead': None, 'roof': None}
		if tris is not None and len(tris) and not shot['invalid']:
			preview = args.out / 'depth' / Path(shot['file']).with_suffix('.png').name if args.depth else None
			metrics = frame_metrics(eye, shot['view'], tris, preview)
			metrics['roof'] = first_hit(eye, np.array([0.0, 0.0, 1.0]), tris)
		shot.update(metrics)
		image = args.shots / shot['file']
		if image.exists():
			with Image.open(image) as picture:
				picture.thumbnail((args.thumb, args.thumb))
				thumb = Path(shot['file']).with_suffix('.jpg').name
				picture.convert('RGB').save(args.out / 'thumbs' / thumb, quality=82)
				shot['thumb'] = 'thumbs/' + thumb
		low = shot['base'][-6:].upper()
		entry = vehicles.setdefault(shot['base'], {'base': shot['base'], 'section': shot['section'],
			'model': model, 'seat': seats.get(low), 'shots': []})
		entry['shots'].append(shot)
	report = {'vehicles': list(vehicles.values()), 'skipped': skipped}
	(args.out / 'report.json').write_text(json.dumps(report, indent=1))
	print(f'{len(vehicles)} vehicles, {len(shots)} shots, {len(skipped)} skipped -> {args.out}')


if __name__ == '__main__':
	main()
