#!/usr/bin/env python3
"""Generate the Mojave Express courier line: journey trips between the courier towns, each a chain of road legs through
junctions no courier stops at. Writes <output>/mojave_express/catalogue.ini with its road files and lists the line in
catalogues.ini under the courier quest."""
import argparse
import hashlib
import json
from pathlib import Path

import numpy as np

import build_patrol_roads as patrol
from build_road_journey import canonical, rows, surfaces
from road_network.corridor import Support
from road_network.ground import read_ground
from road_network.sources import kCache, kData, kProfile
from road_network.statics import footprints, placed_statics

ROOT = Path(__file__).resolve().parents[1]
LINE = 'mojave_express'
QUEST_EDID = 'DrvMojaveExpressJourney'
#each courier town: its map marker and the spot the courier walks to, the town's drop box or the outside of the door
#to the room holding it. Freeside's box stands inside Freeside, the courier calls at its gate
TOWNS = {
	'goodsprings': ('falloutnv.esm:0CDF51', (-69594.8, 3438.5, 8386.9)),
	'primm': ('falloutnv.esm:0CDF46', (-54016.3, -53609.0, 5808.0)),
	'novac': ('falloutnv.esm:09289B', (22851.8, -31262.1, 7235.4)),
	'freeside': ('falloutnv.esm:15E8AC', (-9662.5, 102897.5, 4352.0)),
}
#trips by town and the junctions between them: the I-15 junction, Sloan, the 188 and the Crimson Caravan
TRIPS = [
	('Goodsprings to Primm', ['goodsprings', 'falloutnv.esm:152967', 'primm']),
	('Primm to Novac', ['primm', 'falloutnv.esm:152967', 'falloutnv.esm:0E62DF', 'falloutnv.esm:0E7795', 'novac']),
	('Novac to Freeside', ['novac', 'falloutnv.esm:0E7795', 'falloutnv.esm:0EEC30', 'freeside']),
]
#the widest courier mount, a horse, keeps the road clear
kHalfWidth = patrol.kClassHalfWidth['horse']


def course(db, assets, ground, world, cache, waypoints, obstacles=None):
	route, corridors = None, []
	room = kHalfWidth + patrol.kLaneMargin + patrol.kEdgeMargin
	for a, b in zip(waypoints[:-1], waypoints[1:]):
		centreline, corridor, _ = patrol.leg(db, assets, ground, world, cache, room, a, b, obstacles=obstacles)
		corridors.append(corridor)
		route = centreline if route is None else patrol.join(route, centreline, patrol.merged(corridors[-2:]))
		print(f'courier: leg {a} -> {b} {len(centreline)} points', flush=True)
	corridor = patrol.merged(corridors)
	route = patrol.rounded(patrol.approachable(patrol.simplify(patrol.trim(route, corridor), corridor)), corridor)
	if len(route) > patrol.kMaxNodes:
		raise ValueError(f'{len(route)} nodes exceed the follower limit')
	return route, corridor


def road(route, corridor, pace):
	data = rows(route, corridor, pace)
	data[:, 3] = patrol.vehicle_widths(route, corridor)
	progress = np.r_[0, np.cumsum(np.linalg.norm(np.diff(data[:, :2], axis=0), axis=1))]
	data[:, 5] = np.where(progress[-1] - progress < patrol.kEndStretch, patrol.kEndSpeed, pace)
	return data


def quest_id():
	from make_esp import manifest_records
	manifest = json.loads((ROOT / 'tools/esp_manifest.json').read_text(encoding='utf-8'))
	for record in manifest_records(manifest):
		if record.get('editor_id') == QUEST_EDID:
			return f'New Vegas Drivables.esm:{int(record["form_id"], 16) & 0xFFFFFF:06X}'
	raise ValueError(f'{QUEST_EDID} is not in the plugin manifest, run tools/add_mojave_express_records.py')


def index(output, world, quest):
	path = output / 'catalogues.ini'
	entries, section = {}, None
	if path.exists():
		for line in path.read_text().splitlines():
			if line.startswith('[') and line.endswith(']'):
				section = line[1:-1]
			elif section and '=' in line:
				entries.setdefault(section, {})[line.split('=', 1)[0]] = line.split('=', 1)[1]
	kept = [v for _, v in sorted(entries.items(), key=lambda e: int(e[0][9:]) if e[0][9:].isdigit() else 999) if v.get('sDirectory') != LINE]
	kept.append(dict(sWorld=world, sDirectory=LINE, sQuest=quest))
	text = ['; worlds with a generated journey catalogue; the directory holds catalogue.ini and its road files']
	for n, entry in enumerate(kept):
		text += [f'[Catalogue{n}]'] + [f'{k}={v}' for k, v in entry.items()]
	path.write_text('\n'.join(text) + '\n', newline='\n')


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('--data', type=Path, default=kData)
	parser.add_argument('--profile', type=Path, default=kProfile)
	parser.add_argument('--espfmt', type=Path, default=ROOT.parent / 'esp-mcp-server')
	parser.add_argument('--cache', type=Path, default=kCache)
	parser.add_argument('--reuse-profile', action='store_true')
	parser.add_argument('--world', default='FalloutNV.esm:0DA726')
	parser.add_argument('--cruise', type=float, default=7.0, help='the pace couriers ride at')
	parser.add_argument('--stop-seconds', type=int, default=45, help='seconds a courier spends at each town')
	parser.add_argument('--output', type=Path, default=ROOT / 'config/drivables/journeys')
	args = parser.parse_args()
	quest = quest_id()
	db, assets = patrol.load_profile(args)
	world = canonical(args.world)
	ground = read_ground(db['inputs'], world, args.espfmt, args.cache)
	out = args.output / LINE
	out.mkdir(parents=True, exist_ok=True)
	#the placed statics standing on the road surfaces, a courier's road keeps clear of them as the travellers' links do
	stops = np.array([patrol.position(db, canonical(TOWNS[s][0] if s in TOWNS else s))[:2] for _, names in TRIPS for s in names])
	low, high = stops.min(0) - 14000, stops.max(0) + 14000
	_, collision, _, _ = surfaces(db, assets, world, low, high, args.cache, ['road', 'street', 'highway'])
	obstacles = footprints(db, assets, placed_statics(db, assets, world, args.espfmt, args.cache), Support(ground, collision).height, low, high,
		ground=ground, cache=args.cache)
	print(f'courier: {len(obstacles)} placed static outlines, {len(obstacles.walls)} wall faces', flush=True)
	trips, failed = [], []
	for label, stops in TRIPS:
		towns = [TOWNS[stops[0]], TOWNS[stops[-1]]]
		waypoints = [canonical(TOWNS[s][0] if s in TOWNS else s) for s in stops]
		try:
			route, corridor = course(db, assets, ground, world, args.cache, waypoints, obstacles)
			data = [road(route, corridor, args.cruise), road(route[::-1], corridor, args.cruise)]
		except ValueError as error:
			failed.append(dict(trip=label, reason=str(error)))
			print(f'courier: {label} failed: {error}', flush=True)
			continue
		number = len(trips)
		files = []
		for direction, rows_ in enumerate(data):
			path = out / f'trip-{number:03d}-{direction}.txt'
			with path.open('w', newline='\n') as handle:
				np.savetxt(handle, rows_, fmt='%.3f %.3f %.3f %.2f %.1f %.2f %d',
					header=f'{label}; Mojave Express courier line from installed road surfaces and native navigation')
			files.append(dict(name=path.name, sha256=hashlib.sha256(path.read_bytes()).hexdigest(), nodes=len(rows_),
				length=float(np.linalg.norm(np.diff(rows_[:, :3], axis=0), axis=1).sum())))
		trips.append(dict(number=number, label=label, start=canonical(towns[0][0]), end=canonical(towns[1][0]), files=files,
			parking=[route[0, :3].tolist(), route[-1, :3].tolist()], activity=[list(towns[0][1]), list(towns[1][1])],
			waypoints=waypoints, bounds=[np.min(route[:, :3], axis=0).tolist(), np.max(route[:, :3], axis=0).tolist()]))
		print(f'courier: trip {number:03d} {label} {files[0]["length"]:.0f} units', flush=True)
	if not trips:
		raise SystemExit(json.dumps(dict(trips=0, failed=failed), indent=2))
	revision = int(hashlib.sha256(json.dumps([t['files'] for t in trips]).encode()).hexdigest()[:7], 16) % 1000000 + 1
	lines = ['; Mojave Express courier line, generated', '[Catalogue]', f'sWorld={args.world}',
		f'iTrips={len(trips)}', 'bApproved=1', f'iRevision={revision}', f'fCruise={args.cruise:g}']
	for t in trips:
		lines += [f'[Trip{t["number"]}]', f'sName={t["label"]}', f'sStart={t["start"]}', f'sEnd={t["end"]}',
			f'sOutward={t["files"][0]["name"]}', f'sReturn={t["files"][1]["name"]}',
			'fParkingStart=%.1f,%.1f,%.1f' % tuple(t['parking'][0]), 'fParkingEnd=%.1f,%.1f,%.1f' % tuple(t['parking'][1]),
			'fActivityStart=%.1f,%.1f,%.1f' % tuple(t['activity'][0]), 'fActivityEnd=%.1f,%.1f,%.1f' % tuple(t['activity'][1]),
			f'iStopSeconds={args.stop_seconds}',
			'fBoundsLow=%.1f,%.1f,%.1f' % tuple(t['bounds'][0]), 'fBoundsHigh=%.1f,%.1f,%.1f' % tuple(t['bounds'][1])]
	(out / 'catalogue.ini').write_text('\n'.join(lines) + '\n', newline='\n')
	(out / 'catalogue.json').write_text(json.dumps(dict(world=world, quest=quest, trips=trips, failed=failed), indent=2) + '\n',
		newline='\n')
	index(args.output, args.world, quest)
	print(json.dumps(dict(trips=[t['label'] for t in trips], failed=failed, output=str(out)), indent=2))


if __name__ == '__main__':
	main()
