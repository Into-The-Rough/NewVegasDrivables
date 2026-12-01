#!/usr/bin/env python3
"""Generate the patrol roads passive populations ride between their destinations, per world.

A patrol road is a chain of legs between waypoint references, each leg a corridor the journey generator cuts from the
installed road surfaces and native navigation, joined where the two corridors meet so no waypoint spur is ridden.
Writes <output>/<world tag>/<name>.txt road files and <output>/patrols.ini the patrol controller reads. A leg with no
continuous corridor fails its road and the rest are still written; nothing is guessed."""
import argparse
import configparser
import hashlib
import json
import os
import pickle
import subprocess
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

from build_road_journey import canonical, rows, surfaces
from road_network.centreline import (Support, despike_shared, kRayReach, kRowReach, kinks, node_room, normals, offsets, places, progress, recentre, straightened,
	smooth_bends, subdivide, surface_sides, thin)
from road_network import lanes
from road_network.corridor import boundaries, generate, smooth, surface_samples, wall_room
from road_network.ground import read_ground
from road_network.sources import Assets, kCache, kData, kProfile, read_profile
from road_network.statics import Obstacles, cut_edges, placed_statics, walls as static_walls

ROOT = Path(__file__).resolve().parents[1]

#(file name, display name, waypoint references from start to end), the first and last are destination markers, a
#junction no population stops at is a waypoint inside a road
PATROLS = [
	("188-boulder", "The 188 to Boulder City", ["falloutnv.esm:0E7795", "falloutnv.esm:0CDF06"]),
	("188-novac", "The 188 to Novac", ["falloutnv.esm:0E7795", "falloutnv.esm:09289B"]),
	("188-sloan", "The 188 to Sloan", ["falloutnv.esm:0E7795", "falloutnv.esm:0E62DF"]),
	("bonnie-westside", "Bonnie Springs to Westside", ["falloutnv.esm:13C6D5", "falloutnv.esm:15EC5A"]),
	("cottonwood-searchlight", "Cottonwood Cove to Searchlight", ["falloutnv.esm:12B3C7", "falloutnv.esm:0CDF02"]),
	("crimson-188", "Crimson Caravan to the 188", ["falloutnv.esm:0EEC30", "falloutnv.esm:0E7795"]),
	("goodsprings-primm", "Goodsprings to Primm", ["falloutnv.esm:0CDF51", "falloutnv.esm:152967", "falloutnv.esm:0CDF46"]),
	("goodsprings-sloan", "Goodsprings to Sloan", ["falloutnv.esm:0CDF51", "falloutnv.esm:152967", "falloutnv.esm:0E62DF"]),
	("primm-outpost", "Primm to Mojave Outpost", ["falloutnv.esm:0CDF46", "falloutnv.esm:0CDF4F"]),
	("searchlight-vipers", "Searchlight to Viper's Encampment", ["falloutnv.esm:0CDF02", "falloutnv.esm:155E0A"]),
	("sloan-primm", "Sloan to Primm", ["falloutnv.esm:0E62DF", "falloutnv.esm:152967", "falloutnv.esm:0CDF46"]),
]

#a vehicle road runs at this pace on the flat, slower into its last stretch, the ride's own cruise and bends cap it
kRoadSpeed = 20.0
kEndSpeed = 6.0
kEndStretch = 1800.0
#legs meet where a straight crossing between them stands on the road, looked for this far apart
kJoinReach = 1000.0
#nodes kept no further apart than this, and wherever the road bends more than the deviation from a straight chord
kMaxLeg = 160.0
#the follower rows refuse a leg shorter than this
kShortestLeg = 10.0
kDeviation = 8.0
#the tightest circle a ride turns, a car's wheelbase at full lock
kTurnRadius = 200.0
kMaxNodes = 4096
#a waypoint marker stands in its compound, the leg starts on the nearest road surface this close to it
kSnap = 4000.0
#how far from a recognised road surface a leg may run. a road keeps to a surface wherever one carries it and crosses
#ground with none only over continuous native navigation with its admitted classes' room, at the journey generator's
#cost of leaving a surface, and a place no road comes within kSnap of is reached from the place itself
kOffRoadReach = 1e9
#half the width of the widest patrol ride's hull collision in each route class. a road keeps the widest class its
#access admits clear, with the follower's lane margin
kClassHalfWidth = {'truck': 122.6, 'car': 87.4, 'horse': 62.5, 'motorcycle': 37.3}
kLaneMargin = 15.0
#the kerb a ride's wheels climb
kStep = 40.0
#a node's half width is its room to the navmesh edge less this, up to the follower's limit
kEdgeMargin = 12.0
kMaxHalfWidth = 1000.0
#a road surface's reach across is walked at this step
kSurfaceStep = 16.0
#corridor samples sit on a 32 unit grid, a point is never further than this from one of a run of them
kSampleReach = 24.0
#a road runs down the middle of its surface, at its edge a link costs twice what it does this deep inside
kCentring = 256.0
#a kerb step onto or off a raised road piece costs this much road, so a route steps only where it has to
kKerb = 2048.0
#the runtime's gap between two rides passing side by side, PatrolRoads kSideBySide
kSideBySide = 20.0
#a road's half width is its surface and this much verge, never under the room two trucks need to pass side by side
kVerge = 128.0
kSurfaceMin = 2 * kClassHalfWidth['truck'] + kSideBySide
#the tightest bend a centre line keeps where its corridor allows, a car at full lock turns 580
kMinRadius = 500.0
#a node nearer a surface edge than half the two truck floor moves toward the surface middle, at most this far
kRecentreMax = 96.0
#a smoothed centre line keeps its nodes within this of the curve across, finer than kDeviation so bends stay round
kBendDeviation = 1.5
#a road file's columns, and how each is written
kColumns = 'x y z left right heightTolerance speed passing pavedLeft pavedRight'
kRowFormat = '%.3f %.3f %.3f %.2f %.2f %.1f %.2f %d %.2f %.2f'
kSource = 'generated from installed road surfaces and native navigation'
#a written road's carriageway is measured a stretch this long at a time, on the samples this far round it, past the
#furthest a surface's reach is walked across
kPaveStretch = 8000.0
kPaveMargin = 1200.0
#a ride's body keeps this from a wall where its lane puts it, the follower's lane margin
kBodyRoom = kLaneMargin
#the clearance rule is measured along a written road at this step
kCheckStep = 16.0
#samples breaking the rule closer than this along are one stretch
kStretchJoin = 400.0
#a stretch is re-baked between the nearest nodes at least this far outside it that keep the rule, the pair moved out by
#the step each time a re-bake fails, no further than the reach
kAnchorLead = 400.0
kAnchorStep = 1000.0
kAnchorReach = 2400.0
#a re-baked course eases from the written line at each anchor to its own over at least this much road
kBlend = kAnchorLead
#a re-baked course keeps within half a standard 512 road surface of the written line, further off it has left that road
kMoveReach = 256.0
#a re-baked stretch is judged with this much road either side, past what the lane's easing carries a change
kJudgeMargin = 1000.0
#the nodes either side of a stretch its columns are measured with, and the walls round the roads read this far past them
kContext = 20
kRepairMargin = 6000.0
#a re-baked stretch's corridor reaches this far round its anchors
kRepairCorridor = 4000.0


def world_tag(world):
	plugin, number = world.rsplit(':', 1)
	return f'{plugin.lower().replace(".", "_")}-{int(number, 16):06X}'


def standing(corridor):
	"""whether a straight line stands on the corridor as the follower rows test it"""
	tree = cKDTree(corridor['points'])

	def stands(a, b):
		length = np.linalg.norm(b[:2] - a[:2])
		line = a + (b - a) * np.linspace(0, 1, int(np.ceil(max(length, 1) / 16)) + 1)[:, None]
		distance, nearest = tree.query(line)
		return distance.max() <= 25 and abs(line[:, 2] - corridor['points'][nearest, 2]).max() <= 24
	return stands


def join(a, b, corridor):
	"""cut a as early and b as late as the road still crosses from one to the other, so the run out to the waypoint
	and back along the same road is dropped from both"""
	tail = max(1, len(a) // 2)
	head = max(1, len(b) // 2)
	tree = cKDTree(b[:head, :2])
	stands = standing(corridor)
	best = None
	for ia in range(len(a) - tail, len(a)):
		for ib in tree.query_ball_point(a[ia, :2], kJoinReach):
			removed = (len(a) - 1 - ia) + ib
			if (best is None or removed > best[0]) and stands(a[ia, :3], b[ib, :3]):
				best = (removed, ia, ib)
	if best is None:
		raise ValueError('consecutive legs never meet')
	#where both legs sampled the same point it is kept once, a crossing is walked at the corridor's step
	start, end = a[best[1]], b[best[2]]
	span = np.linalg.norm(end[:2] - start[:2])
	if span < 1:
		return np.vstack((a[:best[1] + 1], b[best[2] + 1:]))
	steps = int(np.ceil(span / kStep))
	crossing = start + (end - start) * (np.arange(1, steps) / steps)[:, None]
	return np.vstack((a[:best[1] + 1], crossing, b[best[2]:]))


def supported(route, corridor):
	"""each segment's support as the follower rows test it, the line within reach of the corridor in plan and height"""
	tree = cKDTree(corridor['points'])
	flags = []
	for a, b in zip(route[:-1], route[1:]):
		length = np.linalg.norm(b[:2] - a[:2])
		line = a + (b - a) * np.linspace(0, 1, int(np.ceil(max(length, 1) / 16)) + 1)[:, None]
		distance, nearest = tree.query(line)
		flags.append(distance.max() <= 25 and abs(line[:, 2] - corridor['points'][nearest, 2]).max() <= 24)
	return np.asarray(flags)


def trim(route, corridor):
	"""the stub from a snapped waypoint onto the corridor is dropped at either end, an unsupported middle still fails"""
	flags = supported(route, corridor)
	if not flags.any():
		raise ValueError('no supported segment')
	first = int(np.argmax(flags))
	last = len(flags) - int(np.argmax(flags[::-1]))
	return route[first:last + 1]


def simplify(route, corridor, deviation=kDeviation):
	"""drop nodes a straight chord replaces, the chord within the deviation across the road and kDeviation in height and
	standing on the corridor as the follower rows test it"""
	stands = standing(corridor)
	kept = [0]
	for i in range(1, len(route) - 1):
		start = route[kept[-1]]
		chord = route[i + 1] - start
		length = np.linalg.norm(chord[:2])
		span = route[kept[-1] + 1:i + 1]
		direction = chord[:2] / max(length, 1e-6)
		offset = span[:, :2] - start[:2]
		along = np.clip((offset @ direction) / max(length, 1e-6), 0, 1)
		across = np.abs(offset[:, 0] * direction[1] - offset[:, 1] * direction[0])
		height = np.abs(span[:, 2] - (start[2] + along * chord[2]))
		if length > kMaxLeg or across.max() > deviation or height.max() > kDeviation or not stands(start, route[i + 1]):
			kept.append(i)
	kept.append(len(route) - 1)
	return route[kept]


def approachable(route):
	"""an end spur too short to turn into from the bend before it is dropped, a ride turning by an angle needs its
	radius times the tangent of half that angle"""
	def spur(route):
		while len(route) > 2:
			a, b, c = route[-3, :2], route[-2, :2], route[-1, :2]
			turn = abs(np.remainder(np.arctan2(*(c - b)[::-1]) - np.arctan2(*(b - a)[::-1]) + np.pi, 2 * np.pi) - np.pi)
			if np.linalg.norm(c - b) >= kTurnRadius * np.tan(min(turn, 3.1) / 2):
				break
			route = route[:-1]
		return route
	return spur(spur(route)[::-1])[::-1]


def surface_reach(route, road):
	"""how far the recognised road surface reaches to the left and right of each point, both 0 off any surface, and
	the unit vector to the right"""
	tree = cKDTree(road[:, :2])
	reach = np.zeros((len(route), 2))
	right = np.zeros((len(route), 2))
	for i in range(len(route)):
		a, b = route[max(0, i - 1)], route[min(len(route) - 1, i + 1)]
		along = b[:2] - a[:2]
		length = np.linalg.norm(along)
		if length < 1:
			continue
		right[i] = np.array([along[1], -along[0]]) / length
		if not np.isfinite(tree.query(route[i, :2], distance_upper_bound=kSampleReach)[0]):
			continue
		for k, side in enumerate((-1, 1)):
			for t in np.arange(kSurfaceStep, kMaxHalfWidth, kSurfaceStep):
				if not np.isfinite(tree.query(route[i, :2] + right[i] * side * t, distance_upper_bound=kSampleReach)[0]):
					break
				reach[i, k] = t
	return reach, right


def surface_widths(route, corridor):
	"""how far the recognised road surface reaches either side of each node, the nearer side, 0 off any surface"""
	return surface_reach(route, corridor['road'])[0].min(axis=1)


def vehicle_widths(route, corridor):
	"""each node's half width: the road surface it lies on and a verge, never past the navmesh edge less a margin, the
	narrower of its two segments. off any surface the navmesh edge alone bounds it. the follower takes the vehicle's own
	half width off it"""
	tree = cKDTree(corridor['points'])
	widths = np.full(len(route), kMaxHalfWidth)
	for i, (a, b) in enumerate(zip(route[:-1], route[1:])):
		length = np.linalg.norm(b[:2] - a[:2])
		line = a + (b - a) * np.linspace(0, 1, int(np.ceil(max(length, 1) / 16)) + 1)[:, None]
		_, nearest = tree.query(line)
		room = float(corridor['room'][nearest].min() - kEdgeMargin)
		widths[i:i + 2] = np.minimum(widths[i:i + 2], room)
	surface = surface_widths(route, corridor)
	paved = surface > 0
	widths[paved] = np.minimum(widths[paved], np.maximum(surface[paved] + kVerge, kSurfaceMin))
	return widths


def side_widths(route, corridor, walls=None, floors=None):
	"""each node's reach left and right of the centre line facing the forward way: the navmesh room along each side
	and the room to the walls of the statics the runtime does not read, less the edge margin, boundary edges a placed
	static cut not counting since the runtime reads those statics itself, and on a road surface no more than that side's
	surface reach and a verge. a side off any surface whose rays crossed no boundary within their reach is unmeasured, it
	is read between the nearest nodes along the road whose side is known"""
	room = node_room(route, corridor['boundaries'][~corridor['cut']], walls=walls, floors=floors)
	measured = room < kRayReach
	room -= kEdgeMargin
	reach, paved = surface_sides(route, normals(route), corridor['road'])
	sides = room.copy()
	sides[paved] = np.minimum(reach[paved] + kVerge, room[paved])
	along = progress(route)
	for k in range(2):
		known = paved | measured[:, k]
		if known.any() and not known.all():
			sides[~known, k] = np.interp(along[~known], along[known], sides[known, k])
	return np.maximum(sides, 0)


def paved_sides(route, sides, road):
	"""each node's carriageway edge left and right of the centre line: on a road surface that side's surface reach, off
	one the side's reach itself"""
	reach, paved = surface_sides(route, normals(route), road)
	return np.where(paved[:, None], reach, sides)


def merged(corridors):
	return {key: np.concatenate([c[key] for c in corridors]) for key in ('points', 'room', 'distance', 'road', 'boundaries', 'cut')}


def position(db, waypoint):
	"""a reference's position, @x/y for a point on a road no reference marks, or @x/y/z for a spot to end at exactly"""
	if waypoint.startswith('@'):
		values = [float(v) for v in waypoint[1:].split('/')]
		return np.asarray((values + [0.0])[:3])
	return np.asarray(db['refs'][waypoint]['pose'][:3], dtype=float)


#a destination with no town anchor is reached this close, as the runtime arrival does
kUnanchoredArrival = 1500.0
#a parking spot shared by several roads is met within this, inside the reach a next leg is offered at
kSpotArrival = 100.0


def town_anchors():
	"""the plugin's town limits, (x, y, radius) from DrvTownAnchors in the manifest"""
	import struct
	from make_esp import manifest_records, value_bytes
	manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text(encoding='utf-8'))
	anchors = []
	for record in manifest_records(manifest):
		name = record.get('editor_id') or ''
		if not name.startswith('DrvTownAnchor') or name == 'DrvTownAnchors':
			continue
		fields = {}
		for sub in record['subrecords']:
			fields.setdefault(sub['type'], []).append(value_bytes(sub))
		data = struct.unpack('<6f', fields['DATA'][0])
		anchors.append((data[0], data[1], struct.unpack('<f', fields['XRDS'][0])[0]))
	return anchors


def area(point, anchors):
	"""the widest town limits holding a destination, else the unanchored arrival round it"""
	holding = [a for a in anchors if np.hypot(point[0] - a[0], point[1] - a[1]) < a[2]]
	return max(holding, key=lambda a: a[2]) if holding else (point[0], point[1], kUnanchoredArrival)


def classes(value):
	return {c.strip().lower() for c in (value or '').split(',') if c.strip()}


def admitted(output, tag, name):
	"""(class, half width) of each patrol class a road's access admits under the rules the runtime applies, narrowest first"""
	access = configparser.ConfigParser(interpolation=None)
	access.read(output / 'access.ini')
	rules = access[f'{tag}/{name}'] if access.has_section(f'{tag}/{name}') else {}
	allowed = (classes(rules.get('sAllowedClasses')) or set(kClassHalfWidth)) - classes(rules.get('sExcludedClasses'))
	return sorted(((c, kClassHalfWidth[c]) for c in allowed if c in kClassHalfWidth), key=lambda c: c[1])


def clearance(output, tag, name):
	"""the half width a road keeps clear, its widest admitted class's under the access rules the runtime applies"""
	widths = [half for _, half in admitted(output, tag, name)]
	if not widths:
		raise ValueError('its access admits no patrol class')
	return max(widths)


def course_room(half):
	"""the room a course keeps from the navmesh edge and from walls: the class's half width, the follower's lane margin and
	the edge margin. a ride keeps right inside the reach the bake measures each side and hugs its kerb across the centre
	where its half is narrow, so a body this wide fits with both margins however its lane is placed"""
	return half + kLaneMargin + kEdgeMargin


def wall_room_of(room):
	"""the room a corridor sample keeps from walls for its course to keep the room: a course stands up to the follower rows'
	reach off its samples"""
	return room + kRowReach


def leg(db, assets, ground, world, cache, room, a, b, statics=None, reach=None, arrival=None, obstacles=None, static_room=None, margin=None,
		roads=None):
	"""roads, (triangles, collision) of the road surfaces already read round the pair, else they are read here"""
	hints = [position(db, a), position(db, b)]
	anchors = town_anchors()
	#a road meets each waypoint reference anywhere inside its arrival, a coordinate exactly, a spot given with its height within kSpotArrival of it
	#arrival widens a reference's own, for a place whose gate no ride fits through
	areas = [(hints[i][0], hints[i][1], kSpotArrival if (a, b)[i].count('/') == 2 else 0.0) if (a, b)[i].startswith('@') else area(hints[i], anchors) for i in range(2)]
	if arrival:
		areas = [area_ if (a, b)[i].startswith('@') else (area_[0], area_[1], max(area_[2], arrival)) for i, area_ in enumerate(areas)]
	low, high = np.minimum(*hints)[:2] - 12000, np.maximum(*hints)[:2] + 12000
	triangles, collision, models, _ = surfaces(db, assets, world, low, high, cache, ['road', 'street', 'highway']) if roads is None else (*roads, [], [])
	if not len(triangles):
		raise ValueError(f'no road surface between {a} and {b}')
	centres = triangles.mean(axis=1)
	tree = cKDTree(centres[:, :2])
	for i, hint in enumerate(hints):
		#a spot given with its own height is the end itself, not the road nearest it
		if (a, b)[i].startswith('@') and (a, b)[i].count('/') == 2:
			continue
		gap, nearest = tree.query(hint[:2])
		#a place no road leads to is reached over open ground, its course starts at the place itself
		if gap > kSnap:
			if reach is None:
				raise ValueError(f'no road within {kSnap:.0f} of {(a, b)[i]}')
			continue
		hints[i] = centres[nearest]
	try:
		corridor = generate(ground, triangles, collision, *hints, room_min=room, step=kStep, areas=areas, centring=kCentring, kerb=kKerb,
			statics=statics, obstacles=obstacles, **({} if reach is None else dict(reach=reach)), **({} if static_room is None else dict(static_room=static_room)), **({} if margin is None else dict(margin=margin)))
	except ValueError as error:
		raise ValueError(f'leg {a} -> {b}: {error}') from error
	centreline, _, _ = smooth(corridor)
	return centreline, corridor, models


def rounded(route, corridor, radius=kMinRadius):
	"""a centre line with its bends eased where its corridor allows, so a ride steers round them inside the road"""
	tree = cKDTree(corridor['points'])

	def on_corridor(a, b):
		#the test supported() makes of a segment, for the one leg that would bridge a cut
		line = a + (b - a) * np.linspace(0, 1, int(np.ceil(max(np.linalg.norm(b[:2] - a[:2]), 1) / 16)) + 1)[:, None]
		distance, nearest = tree.query(line[:, :3])
		return distance.max() <= 25 and abs(line[:, 2] - corridor['points'][nearest, 2]).max() <= 24

	dense = smooth_bends(subdivide(straightened(route, allowed=on_corridor), Support(corridor)), corridor, radius)
	return approachable(straightened(thin(simplify(dense, corridor, kBendDeviation), Support(corridor), kShortestLeg), allowed=on_corridor))


def course(route, corridor):
	"""joined legs made a course: trimmed onto the corridor, simplified, recentred on its surface and its bends eased, with
	the line before recentring and the shift each point took"""
	original = approachable(simplify(trim(route, corridor), corridor))
	dense, shift = recentre(subdivide(original, Support(corridor)), corridor, kSurfaceMin / 2, kRecentreMax)
	dense = smooth_bends(dense, corridor, kMinRadius)
	return approachable(thin(simplify(dense, corridor, kBendDeviation), Support(corridor), kShortestLeg)), original, shift


def road(db, assets, ground, world, cache, waypoints, half, statics=None, walls=None, floors=None):
	"""walls and floors, from road_network.statics walls, are the statics the runtime does not read: the course keeps
	course_room of the widest admitted class from them as from the navmesh edge and the reach either side stops at them"""
	route, corridors, models = None, [], []
	room = course_room(half)
	for a, b in zip(waypoints[:-1], waypoints[1:]):
		centreline, corridor, used = leg(db, assets, ground, world, cache, room, a, b, statics, reach=kOffRoadReach,
			obstacles=None if walls is None else Obstacles(walls=walls, floors=floors), static_room=wall_room_of(room))
		corridors.append(corridor)
		models += used
		route = centreline if route is None else join(route, centreline, merged(corridors[-2:]))
		print(f'patrol: leg {a} -> {b} {len(centreline)} points', flush=True)
	corridor = merged(corridors)
	route, original, shift = course(route, corridor)
	moved = offsets(route, original)
	report = dict(kinks=[len(kinks(original)), len(kinks(route))], recentred=round(float(np.abs(shift).max()), 1),
		moved=round(float(moved.max()), 1), movedAt=[round(float(v)) for v in route[moved.argmax(), :2]],
		sharp=[{k: round(v) for k, v in p.items()} for p in places(kinks(route), route)])
	if len(route) > kMaxNodes:
		raise ValueError(f'{len(route)} nodes exceed the follower limit')
	data = rows(route, corridor)
	progress = np.r_[0, np.cumsum(np.linalg.norm(np.diff(data[:, :2], axis=0), axis=1))]
	data[:, 5] = np.where(progress[-1] - progress < kEndStretch, kEndSpeed, kRoadSpeed)
	sides = side_widths(route, corridor, walls, floors)
	data = np.column_stack((data[:, :3], sides, data[:, 4:], paved_sides(route, sides, corridor['road'])))
	return data, models, report


def load_profile(args):
	args.cache.mkdir(parents=True, exist_ok=True)
	cached = args.cache / 'profile.pickle'
	current = hashlib.sha256((args.profile/'plugins.txt').read_bytes()+(args.profile/'modlist.txt').read_bytes()).hexdigest()
	if args.reuse_profile and cached.exists():
		db = pickle.load(cached.open('rb'))
		if current == db['profile_hash'] and all(hashlib.sha256(Path(s['path']).read_bytes()).hexdigest() == s['sha256'] for s in db['inputs']):
			assets = Assets(args.data, args.profile)
			assets.index_archives([s['name'] for s in db['inputs']], args.profile)
			return db, assets
		print('profile: installed plugins changed, merging again', flush=True)
	db, assets = read_profile(args.data, args.profile, args.espfmt, args.cache)
	db['profile_hash'] = current
	pickle.dump(db, cached.open('wb'))
	return db, assets


s_shared = {}


def share(args, world, statics, walls, floors):
	"""a worker's own merged load order and ground, read back from the caches its parent just wrote"""
	db = pickle.load((args.cache / 'profile.pickle').open('rb'))
	assets = Assets(args.data, args.profile)
	assets.index_archives([s['name'] for s in db['inputs']], args.profile)
	s_shared.update(db=db, assets=assets, ground=read_ground(db['inputs'], world, args.espfmt, args.cache), world=world,
		cache=args.cache, statics=statics, walls=walls, floors=floors)


def build(job):
	try:
		data, _, report = road(s_shared['db'], s_shared['assets'], s_shared['ground'], s_shared['world'], s_shared['cache'], *job,
			statics=s_shared['statics'], walls=s_shared['walls'], floors=s_shared['floors'])
		return data, report, None
	except ValueError as error:
		return None, None, str(error)


def clean(args):
	"""the written road files despiked in place, their index entries kept current, no bake"""
	tag = world_tag(args.world)
	folder = args.output / tag
	only = set(args.only.split(',')) if args.only else None
	index = args.output / 'patrols.json'
	roads = json.loads(index.read_text()) if index.exists() else []
	#every road is read so shared tarmac is decided once, only those asked for are written
	paths = sorted(folder.glob('*.txt'))
	datasets = [np.loadtxt(path, comments='#', ndmin=2) for path in paths]
	for path, data, cleaned in zip(paths, datasets, despike_shared(datasets)):
		if only and path.stem not in only:
			continue
		header = path.read_text().split('\n', 1)[0].lstrip('# ').strip()
		with path.open('w', newline='\n') as out:
			np.savetxt(out, cleaned, fmt=' '.join(kRowFormat.split()[:cleaned.shape[1]]), header=header)
		length = float(np.linalg.norm(np.diff(cleaned[:, :3], axis=0), axis=1).sum())
		for entry in roads:
			if entry['name'] == path.stem:
				entry.update(nodes=len(cleaned), length=length, sha256=hashlib.sha256(path.read_bytes()).hexdigest())
		print(f'patrol: {path.stem} {len(data)} nodes to {len(cleaned)}, {length:.0f} units', flush=True)
	if roads:
		index.write_text(json.dumps(roads, indent=2) + '\n', newline='\n')


def pave(args):
	"""the carriageway columns of the written road files measured at their nodes as a fresh bake measures them, set in
	place: every other column is kept byte for byte, the route is not made again. the road surface samples a fresh bake
	reads off its legs' corridors are read off the stretch of road round each node instead"""
	db, assets = load_profile(args)
	world = canonical(args.world)
	ground = read_ground(db['inputs'], world, args.espfmt, args.cache)
	tag = world_tag(args.world)
	only = set(args.only.split(',')) if args.only else None
	paths = [p for p in sorted((args.output / tag).glob('*.txt')) if not only or p.stem in only]
	datasets = [np.loadtxt(path, comments='#', ndmin=2) for path in paths]
	every = np.concatenate([d[:, :2] for d in datasets])
	triangles, collision, _, _ = surfaces(db, assets, world, every.min(0) - kPaveMargin, every.max(0) + kPaveMargin, args.cache,
		['road', 'street', 'highway'])

	def within(t, low, high):
		return t[np.all((t[:, :, :2].max(1) >= low) & (t[:, :, :2].min(1) <= high), axis=1)] if len(t) else t

	index = args.output / 'patrols.json'
	roads = json.loads(index.read_text()) if index.exists() else []
	for path, data in zip(paths, datasets):
		route = data[:, :3]
		right = normals(route)
		along = progress(route)
		reach, paved = np.zeros((len(route), 2)), np.zeros(len(route), dtype=bool)
		for start in np.arange(0, along[-1] + 1, kPaveStretch):
			stretch = (along >= start) & (along < start + kPaveStretch)
			if not stretch.any():
				continue
			low, high = route[stretch, :2].min(0) - kPaveMargin, route[stretch, :2].max(0) + kPaveMargin
			road = surface_samples(ground, within(triangles, low, high), within(collision, low, high), low, high)[4]
			reach[stretch], paved[stretch] = surface_sides(route[stretch], right[stretch], road)
		sides = np.where(paved[:, None], reach, data[:, 3:5])
		lines = path.read_bytes().decode('ascii').split('\n')
		rows = [i for i, line in enumerate(lines) if line.strip() and not line.lstrip().startswith('#')]
		if len(rows) != len(data) or any(len(lines[i].split()) not in (8, 10) for i in rows):
			raise ValueError(f'{path.name}: rows do not match its nodes')
		for i, (left, right_) in zip(rows, sides):
			kept = lines[i] if len(lines[i].split()) == 8 else lines[i].rsplit(' ', 2)[0]
			lines[i] = f'{kept} {left:.2f} {right_:.2f}'
		if lines[0].startswith('#'):
			lines[0] = f'# {lines[0].lstrip("# ").split(";")[0]}; {kSource}; {kColumns}'
		path.write_bytes('\n'.join(lines).encode('ascii'))
		for entry in roads:
			if entry['name'] == path.stem:
				entry['sha256'] = hashlib.sha256(path.read_bytes()).hexdigest()
		narrow = (sides < 64).sum(0)
		print(f'patrol: {path.stem} paved at {len(data)} nodes, {int(paved.sum())} on a surface, median carriageway '
			f'{np.median(sides[:, 0]):.0f} left {np.median(sides[:, 1]):.0f} right, {int(narrow[0])} left and {int(narrow[1])} right under 64', flush=True)
	if roads:
		index.write_text(json.dumps(roads, indent=2) + '\n', newline='\n')


def judged(text, route, classes, walls, floors, cache, low=-np.inf, high=np.inf):
	"""how a written road keeps the clearance rule between two forward alongs: per check sample its along, the centre line's
	room to the walls, and per admitted class and way the least room its body keeps to them where the runtime lane puts it"""
	along = progress(route)
	at = np.arange(0, along[-1] + 1e-6, kCheckStep)
	at = at[(at >= low) & (at <= high)]
	points = np.column_stack([np.interp(at, along, route[:, k]) for k in range(3)])
	body = {}
	for (c, way), lane in lanes.placed(text, classes[-1][1], classes, cache, kCheckStep).items():
		lane = lane[(lane[:, 0] >= at[0] - kCheckStep) & (lane[:, 0] <= at[-1] + kCheckStep)] if len(at) else lane[:0]
		index = np.rint((lane[:, 0] - (at[0] if len(at) else 0)) / kCheckStep).astype(int)
		keep = (index >= 0) & (index < len(at))
		least = np.full(len(at), np.inf)
		np.minimum.at(least, index[keep], lanes.body_room(lane[keep], dict(classes)[c], walls, floors))
		body[c, way] = least
	return dict(along=at, centre=wall_room(points, walls, floors=floors), body=body)


def failing(judgement, classes, level):
	"""the check samples breaking the rule for the admitted classes up to the level: the centre line nearer a wall than the
	level class's course_room, or one of those classes' bodies nearer one than kBodyRoom either way"""
	bad = judgement['centre'] < course_room(classes[level][1])
	for (c, _), room in judgement['body'].items():
		if dict(classes)[c] <= classes[level][1]:
			bad |= room < kBodyRoom
	return bad


def stretches(along, bad):
	"""the along spans of the samples breaking the rule, those closer than kStretchJoin made one"""
	spans = []
	for at in along[bad]:
		if spans and at - spans[-1][1] <= kStretchJoin:
			spans[-1][1] = at
		else:
			spans.append([at, at])
	return spans


def anchors(along, at, bad, begin, end, lead):
	"""the nearest nodes at least the lead outside a span with no check sample breaking the rule within two check steps of
	them, None where the road ends first. along is the nodes', at and bad the check samples' alongs and verdicts"""
	near = at[bad]

	def clear(i):
		return not len(near) or np.abs(near - along[i]).min() > 2 * kCheckStep
	before = [i for i in range(len(along) - 1, -1, -1) if along[i] <= begin - lead and clear(i)]
	after = [i for i in range(len(along)) if along[i] >= end + lead and clear(i)]
	return (before[0], after[0]) if before and after else None


def summary(judgement, low, high):
	"""the least centre and body rooms between two alongs, per class and way"""
	take = (judgement['along'] >= low) & (judgement['along'] <= high)
	result = dict(centre=round(float(judgement['centre'][take].min()), 1) if take.any() else None)
	for (c, way), room in judgement['body'].items():
		result[f'{c}/{way}'] = round(float(min(room[take].min(), 999.0)), 1) if take.any() else None
	return result


class Repair:
	"""what re-baking a written road's stretch needs: the merged load order, its ground, statics, the walls and floors round
	the roads and their road surfaces"""

	def __init__(self, args, paths):
		self.args = args
		self.db, self.assets = load_profile(args)
		self.world = canonical(args.world)
		self.ground = read_ground(self.db['inputs'], self.world, args.espfmt, args.cache)
		self.statics = placed_statics(self.db, self.assets, self.world, args.espfmt, args.cache)
		every = np.concatenate([np.loadtxt(p, comments='#', ndmin=2)[:, :2] for p in paths])
		low, high = every.min(0) - kRepairMargin, every.max(0) + kRepairMargin
		self.walls, self.floors = static_walls(self.db, self.assets, self.statics, self.ground, low, high, cache=args.cache)
		self.triangles, self.collision, _, _ = surfaces(self.db, self.assets, self.world, low, high, args.cache, ['road', 'street', 'highway'])
		print(f'patrol: repair reads {len(self.walls)} wall faces and {len(self.floors)} floor faces', flush=True)

	def local(self, window):
		"""the navmesh boundary, the edges placed statics cut and the road surface samples round a run of nodes"""
		low, high = window[:, :2].min(0) - kPaveMargin, window[:, :2].max(0) + kPaveMargin

		def within(t):
			return t[np.all((t[:, :, :2].max(1) >= low) & (t[:, :, :2].min(1) <= high), axis=1)] if len(t) else t
		edges, _ = boundaries(self.ground, low - 512, high + 512)
		return dict(boundaries=edges, cut=cut_edges(edges, self.statics),
			road=surface_samples(self.ground, within(self.triangles), within(self.collision), low, high)[4])

	def columns(self, data, lines, rows, first, last):
		"""the lines of the nodes between two anchors with their reach and carriageway measured again as a fresh bake
		measures them, every other column kept as written"""
		lo, hi = max(0, first - kContext), min(len(data), last + kContext + 1)
		window = data[lo:hi, :3]
		corridor = self.local(window)
		sides = side_widths(window, corridor, self.walls, self.floors)
		paved = paved_sides(window, sides, corridor['road'])
		result = []
		for i in range(first + 1, last):
			values = lines[rows[i]].split(' ')
			values[3], values[4] = f'{sides[i - lo, 0]:.2f}', f'{sides[i - lo, 1]:.2f}'
			values[8], values[9] = f'{paved[i - lo, 0]:.2f}', f'{paved[i - lo, 1]:.2f}'
			result.append(' '.join(values))
		return result

	def course(self, data, first, last, half):
		"""the nodes between two anchors baked again as a course keeping half's course_room, eased into the written line
		at the anchors, their columns measured as a fresh bake measures them: (points, passing, sides, paved) or None where
		the corridor gives no such course"""
		a, b = data[first, :3], data[last, :3]
		room = course_room(half)
		spot = '@{:.3f}/{:.3f}/{:.3f}'.format
		try:
			centreline, corridor, _ = leg(self.db, self.assets, self.ground, self.world, self.args.cache, room, spot(*a), spot(*b), self.statics,
				reach=kOffRoadReach, obstacles=Obstacles(walls=self.walls, floors=self.floors), static_room=wall_room_of(room), margin=kRepairCorridor,
				roads=(self.triangles, self.collision))
			route, _, _ = course(centreline, corridor)
		except ValueError as error:
			print(f'patrol: repair course refused: {error}', flush=True)
			return None
		interior = route[(np.linalg.norm(route[:, :2] - a[:2], axis=1) >= kShortestLeg) & (np.linalg.norm(route[:, :2] - b[:2], axis=1) >= kShortestLeg)]
		if not len(interior):
			return None
		interior = eased(data[first:last + 1, :3], np.vstack((a, interior, b)), Support(corridor))[1:-1]
		if offsets(interior, data[first:last + 1, :3]).max() > kMoveReach:
			print(f'patrol: repair course refused: it leaves the written line by {offsets(interior, data[first:last + 1, :3]).max():.0f}', flush=True)
			return None
		lo, hi = max(0, first - kContext), min(len(data), last + kContext + 1)
		window = np.vstack((data[lo:first + 1, :3], interior, data[last:hi, :3]))
		held = np.ones(len(window), dtype=bool)
		held[first + 1 - lo:first + 1 - lo + len(interior)] = False
		chain = np.vstack((a, interior, b))
		legs = np.linalg.norm(np.diff(chain[:, :2], axis=0), axis=1)
		if legs.min() < kShortestLeg or legs.max() > 500:
			return None
		passing = passable(chain, corridor)
		sides = side_widths(window, corridor, self.walls, self.floors)
		paved = paved_sides(window, sides, corridor['road'])
		return interior, passing, sides[~held], paved[~held]


def eased(old, new, support):
	"""a re-baked course between two anchors eased from the written line at each anchor to its own, each point at the same
	share of either line's length, standing on the corridor where it has a sample near. a smoothstep easing a sideways
	offset d over a run L bends at most 6 d / L squared, so each end eases over the run that keeps the offset it eases out
	no tighter than kMinRadius, at least kBlend, at most half the stretch"""
	at_new = progress(new)
	at_old = progress(old)
	share = at_new / at_new[-1]
	written_ = np.column_stack([np.interp(share * at_old[-1], at_old, old[:, k]) for k in range(3)])
	apart = np.hypot(*(new[:, :2] - written_[:, :2]).T)
	third = at_new <= at_new[-1] / 3
	runs = [np.clip(np.sqrt(6 * apart[side].max() * kMinRadius), kBlend, at_new[-1] / 2) for side in (third, at_new >= at_new[-1] * 2 / 3)]
	weight = np.clip(np.minimum(at_new / runs[0], (at_new[-1] - at_new) / runs[1]), 0, 1)
	weight = weight * weight * (3 - 2 * weight)
	mixed = written_ * (1 - weight)[:, None] + new * weight[:, None]
	snapped, ok = support.snap(mixed)
	mixed[ok, 2] = snapped[ok, 2]
	return mixed


def passable(chain, corridor):
	"""each node's passing flag as the follower rows set it, a segment off the corridor's samples not passing"""
	tree = cKDTree(corridor['points'])
	passing = np.ones(len(chain), dtype=bool)
	for i, (a, b) in enumerate(zip(chain[:-1], chain[1:])):
		line = a + (b - a) * np.linspace(0, 1, int(np.ceil(np.linalg.norm(b[:2] - a[:2]) / 16)) + 1)[:, None]
		distance, nearest = tree.query(line)
		passing[i:i + 2] &= bool(distance.max() <= kRowReach and corridor['room'][nearest].min() - 32 >= 160 and corridor['distance'][nearest].max() <= 64)
	return passing[1:-1].astype(int)


def lines_of(lines):
	"""the indices of a road file's node lines"""
	return [i for i, line in enumerate(lines) if line.strip() and not line.lstrip().startswith('#')]


def written(lines):
	"""a road file's text from its lines and its nodes"""
	text = '\n'.join(lines).encode('ascii')
	return text, np.loadtxt(text.decode('ascii').splitlines(), comments='#', ndmin=2)


def verdict(lines, judgement, along, first, last, classes, level, work, cache):
	"""a spliced file's least rooms over its re-baked stretch and None, or None and why it is refused: the follower would
	refuse it, the stretch still breaks the level's rule, near it any class's rule breaks at more samples than before, or
	the runtime reads a kink near it the file did not have"""
	text, data = written(lines)
	route = data[:, :3]
	legs = np.linalg.norm(np.diff(route[:, :2], axis=0), axis=1)
	if len(route) > kMaxNodes or legs.min() < kShortestLeg or legs.max() > 500:
		return None, f'{len(route)} nodes, legs {legs.min():.1f}..{legs.max():.1f}'
	shift = progress(route)[-1] - along[-1]
	a, b = along[first], along[last]
	try:
		new = judged(text, route, classes, work.walls, work.floors, cache, a - kJudgeMargin, b + shift + kJudgeMargin)
	except subprocess.CalledProcessError as error:
		return None, f'the lanes refuse it: {error.stderr.strip()}'
	inside = (new['along'] >= a) & (new['along'] <= b + shift)
	if failing(new, classes, level)[inside].any():
		return None, f'its stretch still breaks the rule: {json.dumps(summary(new, a, b + shift))}'
	near = ((judgement['along'] >= a - kJudgeMargin) & (judgement['along'] < a)) | ((judgement['along'] > b) & (judgement['along'] <= b + kJudgeMargin))
	for k in range(len(classes)):
		count, before = failing(new, classes, k)[~inside].sum(), failing(judgement, classes, k)[near].sum()
		if count > before:
			return None, f'{classes[k][0]} breaks the rule at {count} samples beside it, {before} before'
	old_kinks, new_kinks = kinks(judgement['route']), kinks(route)
	count, before = ((new_kinks >= a - kJudgeMargin) & (new_kinks <= b + shift + kJudgeMargin)).sum(), ((old_kinks >= a - kJudgeMargin) & (old_kinks <= b + kJudgeMargin)).sum()
	if count > before:
		return None, f'{count} kinks near it, {before} before'
	return summary(new, a, b + shift), None


def repair(args):
	"""the written road files' stretches breaking the clearance rule re-baked in place between anchor nodes that keep it,
	every other line kept byte for byte: where only a body's room fails and the centre line keeps its room the stretch's
	reach and carriageway are measured again, else its course is baked again between the anchors. a stretch the widest
	admitted class's rule cannot be had over is left where the narrower classes are served and reported with its gap"""
	tag = world_tag(args.world)
	only = set(args.only.split(',')) if args.only else None
	paths = [p for p in sorted((args.output / tag).glob('*.txt')) if not only or p.stem in only]
	work = Repair(args, paths)
	index = args.output / 'patrols.json'
	roads = json.loads(index.read_text()) if index.exists() else []
	report = []
	for path in paths:
		classes = admitted(args.output, tag, path.stem)
		lines = path.read_bytes().decode('ascii').split('\n')
		text, data = written(lines)
		if not classes or len(lines_of(lines)) != len(data) or any(len(lines[i].split()) != 10 for i in lines_of(lines)):
			raise ValueError(f'{path.name}: no admitted patrol class or not a 10 column road file')
		top = len(classes) - 1

		def judge(text, data):
			result = judged(text, data[:, :3], classes, work.walls, work.floors, args.cache)
			result['route'] = data[:, :3]
			return result
		judgement = judge(text, data)
		spans = stretches(judgement['along'], failing(judgement, classes, top))
		print(f'patrol: {path.stem} {len(spans)} stretches break the rule for {classes[top][0]}', flush=True)
		changed = False
		#from the road's end back, so a splice leaves the alongs of the stretches before it as they were
		for begin, end in spans[::-1]:
			entry = dict(road=path.stem, along=[round(begin), round(end)], before=summary(judgement, begin, end))
			done = None
			for level in range(top, -1, -1):
				bad = failing(judgement, classes, level)
				inside = (judgement['along'] >= begin) & (judgement['along'] <= end)
				if not bad[inside].any():
					done = dict(kind='kept', level=classes[level][0], after=entry['before'])
					break
				along = progress(data[:, :3])
				tries = (['columns'] if (judgement['centre'][inside] >= course_room(classes[level][1])).all() else []) + ['course']
				for lead in np.arange(kAnchorLead, kAnchorReach + 1, kAnchorStep):
					pair = anchors(along, judgement['along'], bad, begin, end, lead)
					if pair is None:
						break
					first, last = pair
					rows_ = lines_of(lines)
					for kind in tries:
						if kind == 'columns':
							fresh, points = work.columns(data, lines, rows_, first, last), data[first + 1:last, :3]
						else:
							made = work.course(data, first, last, classes[level][1])
							if made is None:
								continue
							points, passing, sides, paved = made
							fresh_progress = progress(np.vstack((data[:first + 1, :3], points, data[last:, :3])))
							speed = np.where(fresh_progress[-1] - fresh_progress < kEndStretch, kEndSpeed, kRoadSpeed)[first + 1:first + 1 + len(points)]
							fresh = [kRowFormat % (p[0], p[1], p[2], s[0], s[1], 80.0, v, f, q[0], q[1]) for p, s, v, f, q in zip(points, sides, speed, passing, paved)]
						candidate = lines[:rows_[first] + 1] + fresh + lines[rows_[last]:]
						after, why = verdict(candidate, judgement, along, first, last, classes, level, work, args.cache)
						print(f'patrol: {path.stem} {begin:.0f}-{end:.0f} {kind} for {classes[level][0]} between {along[first]:.0f} and {along[last]:.0f} '
							f'{"taken" if after else "refused, " + why}', flush=True)
						if after is None:
							continue
						done = dict(kind=kind, level=classes[level][0], anchors=[round(float(along[first])), round(float(along[last]))],
							at=[[round(float(v)) for v in data[first, :2]], [round(float(v)) for v in data[last, :2]]],
							moved=round(float(offsets(points, data[first:last + 1, :3]).max()), 1), nodes=[last - first - 1, len(points)],
							passing=[int(data[first + 1:last, 7].sum()), sum(int(line.split()[7]) for line in fresh)], after=after)
						lines = candidate
						text, data = written(lines)
						judgement = judge(text, data)
						changed = True
						break
					if done:
						break
				if done:
					break
			if done is None:
				done = dict(kind='left', level=None, after=entry['before'])
			if done['level'] != classes[top][0]:
				done['gap'] = dict(centre=round(max(0.0, course_room(classes[top][1]) - done['after']['centre']), 1),
					bodies={k: round(kBodyRoom - v, 1) for k, v in done['after'].items() if k != 'centre' and v < kBodyRoom})
			entry.update(done)
			report.append(entry)
			print('patrol: repair ' + json.dumps(entry), flush=True)
		if not changed:
			continue
		path.write_bytes('\n'.join(lines).encode('ascii'))
		length = float(np.linalg.norm(np.diff(data[:, :3], axis=0), axis=1).sum())
		for road_ in roads:
			if road_['name'] == path.stem:
				road_.update(nodes=len(data), length=length, sha256=hashlib.sha256(path.read_bytes()).hexdigest())
		print(f'patrol: {path.stem} repaired, {len(data)} nodes {length:.0f} units', flush=True)
	if roads:
		index.write_text(json.dumps(roads, indent=2) + '\n', newline='\n')
	if args.report:
		Path(args.report).write_text(json.dumps(report, indent=1) + '\n')


def run(args):
	if args.clean:
		return clean(args)
	if args.pave:
		return pave(args)
	if args.repair:
		return repair(args)
	db, assets = load_profile(args)
	world = canonical(args.world)
	if world not in db['worlds'] or db['worlds'][world]['flags'] & 0x20:
		raise ValueError('requested world is absent or deleted')
	ground = read_ground(db['inputs'], world, args.espfmt, args.cache)
	statics = placed_statics(db, assets, world, args.espfmt, args.cache)
	cells = np.array(list(ground['tiles']), dtype=float).reshape(-1, 2) * 4096
	walls, floors = static_walls(db, assets, statics, ground, cells.min(0), cells.max(0) + 4096, cache=args.cache)
	print(f'patrol: {len(walls)} wall faces of the statics the runtime does not read', flush=True)
	tag = world_tag(args.world)
	folder = args.output / tag
	folder.mkdir(parents=True, exist_ok=True)
	only = set(args.only.split(',')) if args.only else None
	patrols = [(spec.split('=')[0], spec.split('=')[0], spec.split('=')[1].split(',')) for spec in args.road] or PATROLS
	queued = []
	for name, title, waypoints in patrols:
		if only and name not in only:
			continue
		waypoints = [w if w.startswith('@') else canonical(w) for w in waypoints]
		missing = [w for w in waypoints if not w.startswith('@') and (w not in db['refs'] or db['refs'][w]['world'] != world)]
		if waypoints[0].startswith('@') or waypoints[-1].startswith('@'):
			missing.append('a road starts and ends at destination references')
		reason = f'waypoints absent from this world: {missing}' if missing else None
		try:
			half = clearance(args.output, tag, name)
		except ValueError as error:
			half, reason = None, reason or str(error)
		queued.append((name, title, (waypoints, half), reason))
	building = [q[2] for q in queued if not q[3]]
	jobs = min(args.jobs, len(building))
	if jobs > 1:
		pool = ProcessPoolExecutor(jobs, initializer=share, initargs=(args, world, statics, walls, floors))
		results = iter(pool.map(build, building))
	else:
		s_shared.update(db=db, assets=assets, ground=ground, world=world, cache=args.cache, statics=statics, walls=walls, floors=floors)
		results = map(build, building)
	written, failed, built = [], [], []
	for name, title, (waypoints, _), missing in queued:
		if missing:
			failed.append(dict(name=name, reason=missing))
			continue
		data, report, error = next(results)
		if error:
			failed.append(dict(name=name, reason=error))
			print(f'patrol: {name} failed: {error}', flush=True)
			continue
		built.append((name, title, waypoints, data, report))
	#jitter is cleaned across the roads together, so tarmac two roads share keeps one geometry
	for (name, title, waypoints, _, report), data in zip(built, despike_shared([b[3] for b in built])):
		path = folder / f'{name}.txt'
		with path.open('w', newline='\n') as out:
			np.savetxt(out, data, fmt=kRowFormat, header=f'{title}; {kSource}; {kColumns}')
		length = float(np.linalg.norm(np.diff(data[:, :3], axis=0), axis=1).sum())
		written.append(dict(name=name, title=title, file=f'{tag}\\{name}.txt', start=waypoints[0], end=waypoints[-1],
			waypoints=waypoints, nodes=len(data), length=length, sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
		print(f'patrol: {name} {len(data)} nodes {length:.0f} units ' + json.dumps(report), flush=True)
	if jobs > 1:
		pool.shutdown()
	index = args.output / 'patrols.ini'
	previous = json.loads((args.output / 'patrols.json').read_text()) if (args.output / 'patrols.json').exists() else []
	keep = [p for p in previous if not any(w['name'] == p['name'] for w in written)]
	roads = sorted(keep + written, key=lambda p: p['name'])
	lines = ['; patrol roads passive populations ride between their destinations, generated',
		'[Patrols]', f'iRoads={len(roads)}']
	for i, p in enumerate(roads):
		lines += [f'[Road{i}]', f'sName={p["title"]}', f'sWorld={args.world}', f'sFile={p["file"]}',
			f'sStart={p["start"]}', f'sEnd={p["end"]}']
	index.write_text('\n'.join(lines) + '\n', newline='\n')
	(args.output / 'patrols.json').write_text(json.dumps(roads, indent=2) + '\n', newline='\n')
	print(json.dumps(dict(written=[w['name'] for w in written], failed=failed), indent=2))


if __name__ == '__main__':
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('--data', type=Path, default=kData)
	parser.add_argument('--profile', type=Path, default=kProfile)
	parser.add_argument('--espfmt', type=Path, default=ROOT.parent/'esp-mcp-server')
	parser.add_argument('--cache', type=Path, default=kCache)
	parser.add_argument('--reuse-profile', action='store_true')
	parser.add_argument('--world', default='FalloutNV.esm:0DA726')
	parser.add_argument('--only', default='', help='comma separated road names')
	parser.add_argument('--jobs', type=int, default=os.cpu_count() or 1, help='roads built at once')
	parser.add_argument('--road', action='append', default=[], help='name=ref,ref,... tried instead of the table')
	parser.add_argument('--output', type=Path, default=ROOT/'config/drivables/patrols')
	parser.add_argument('--clean', action='store_true', help='despike the written road files in place instead of baking')
	parser.add_argument('--pave', action='store_true', help='measure the written road files\' carriageway columns in place instead of baking')
	parser.add_argument('--repair', action='store_true', help='re-bake in place the written road files\' stretches that break the clearance rule')
	parser.add_argument('--report', type=Path, help='with --repair, where its stretches are reported as json')
	run(parser.parse_args())
