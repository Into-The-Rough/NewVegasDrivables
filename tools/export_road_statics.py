#!/usr/bin/env python3
"""Export the placed statics beside each patrol road for the offline traffic simulator.

For every road file, each enabled STAT and MSTT reference of the load order whose position lies within the road's half
width, the runtime's obstacle reach and its own bounds radius of the centre line, filtered the way the runtime obstacle
reader filters (drivables/RoadObstacles.cpp Read): road surface models, degenerate bounds and bounds longer than the
largest obstacle are skipped. Each carries its OBND box, whether its model has collision on the root or a root child,
whether that collision is fixed, and a slice: plan hulls of the collision between the road height there plus the step
and plus the headroom, so a sign's post is a small hull and its board overhead is left out. Writes
<output>/<road file stem>.json."""
import argparse
import json
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

from build_patrol_roads import load_profile, world_tag
from build_road_journey import canonical
from road_network.sources import kCache, kData, kProfile
from road_network.statics import fixed, placed_statics, read_collision, slice_hulls

ROOT = Path(__file__).resolve().parents[1]

#drivables/RoadObstacles.h kReach, src/LaneRoad.h kStep and kHeadroom
kReach = 700.0
kStep = 25.0
kHeadroom = 200.0


def read_road(path):
	"""centre line points and half widths, 7 column x y z halfWidth ... or 8 column x y z left right ..."""
	data = np.loadtxt(path, comments='#', ndmin=2)
	half = data[:, 3] if data.shape[1] == 7 else np.maximum(data[:, 3], data[:, 4])
	return data[:, :3], half


def centre_distance(points, half, xy):
	"""plan distance from each position to the centre line, the half width of the nearest segment and the road height
	at the nearest point"""
	a, b = points[:-1], points[1:]
	delta = b[:, :2] - a[:, :2]
	length = np.maximum((delta ** 2).sum(1), 1e-9)
	best = np.full(len(xy), np.inf)
	width, height = np.zeros(len(xy)), np.zeros(len(xy))
	for i in range(len(a)):
		t = np.clip(((xy - a[i, :2]) @ delta[i]) / length[i], 0, 1)
		d = np.hypot(*(xy - (a[i, :2] + t[:, None] * delta[i])).T)
		closer = d < best
		best[closer] = d[closer]
		width[closer] = max(half[i], half[i + 1])
		height[closer] = a[i, 2] + t[closer] * (b[i, 2] - a[i, 2])
	return best, width, height


def run(args):
	db, assets = load_profile(args)
	world = canonical(args.world)
	folder = args.roads / world_tag(args.world)
	statics = placed_statics(db, assets, world, args.espfmt, args.cache)
	read = np.flatnonzero(statics['read'])
	statics = {k: [v[i] for i in read] if isinstance(v, list) else v[read] for k, v in statics.items()}
	print(f'statics: {len(statics["keys"])} enabled STAT and MSTT references in {world}', flush=True)
	xy = statics['pose'][:, :2]
	tree = cKDTree(xy)
	widest = float(statics['radius'].max())
	args.output.mkdir(parents=True, exist_ok=True)
	collision = {}
	summary = []
	for path in sorted(folder.glob('*.txt')):
		points, half = read_road(path)
		reach = float(half.max()) + kReach + widest
		near = set()
		for i in range(len(points) - 1):
			span = np.linalg.norm(points[i + 1, :2] - points[i, :2])
			near.update(tree.query_ball_point((points[i, :2] + points[i + 1, :2]) / 2, reach + span / 2))
		near = sorted(near)
		distance, width, height = centre_distance(points, half, xy[near]) if near else (np.zeros(0),) * 3
		out = []
		for j, d, w, z in zip(near, distance, width, height):
			if d >= w + kReach + statics['radius'][j]:
				continue
			base = db['bases'][statics['base'][j]]
			model = base['model']
			if model.lower() not in collision:
				blob, _, _ = assets.mesh(model)
				collision[model.lower()] = read_collision(blob) if blob else None
			read = collision[model.lower()]
			pose = statics['pose'][j]
			scale = float(statics['scale'][j])
			entry = dict(ref=statics['keys'][j], edid=base['edid'], model=model, x=pose[0], y=pose[1], z=pose[2], rx=pose[3], ry=pose[4],
				rz=pose[5], scale=scale, obnd=statics['bounds'][j],
				collision=None if read is None else bool(read[0]), fixed=None, motion=None, layer=None, slice=None,
				sliceLow=round(float(z) + kStep, 1), sliceHigh=round(float(z) + kHeadroom, 1),
				enableParent=bool(statics['conditional'][j]), centreDistance=round(float(d), 1))
			if read is not None and read[0]:
				bodies, pieces = read
				entry.update(fixed=fixed(bodies), motion=[b['motion'] for b in bodies], layer=[b['layer'] for b in bodies],
					slice=slice_hulls(pieces, pose, scale, z + kStep, z + kHeadroom))
			entry['onStrip'] = bool(d < w)
			out.append(entry)
		out.sort(key=lambda s: s['ref'])
		(args.output / f'{path.stem}.json').write_text(json.dumps(dict(road=path.stem, world=args.world, statics=out), indent=1) + '\n',
			newline='\n')
		solid = [s for s in out if s['collision']]
		row = dict(road=path.stem, statics=len(out), solid=len(solid), unread=sum(1 for s in out if s['collision'] is None),
			moving=sum(1 for s in solid if s['fixed'] is False), sliceEmpty=sum(1 for s in solid if s['slice'] == []),
			sliceUnread=sum(1 for s in solid if s['slice'] is None), onStrip=sum(1 for s in out if s['onStrip']),
			solidOnStrip=sum(1 for s in solid if s['onStrip']))
		summary.append(row)
		print('statics: ' + ' '.join(f'{k} {v}' for k, v in row.items()), flush=True)
	print(json.dumps(summary, indent=1))


if __name__ == '__main__':
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('--data', type=Path, default=kData)
	parser.add_argument('--profile', type=Path, default=kProfile)
	parser.add_argument('--espfmt', type=Path, default=ROOT.parent/'esp-mcp-server')
	parser.add_argument('--cache', type=Path, default=kCache)
	parser.add_argument('--reuse-profile', action='store_true')
	parser.add_argument('--world', default='FalloutNV.esm:0DA726')
	parser.add_argument('--roads', type=Path, default=ROOT/'config/drivables/patrols', help='folder holding <world tag>/*.txt')
	parser.add_argument('--output', type=Path, default=ROOT/'build/lanesim/statics')
	run(parser.parse_args())
