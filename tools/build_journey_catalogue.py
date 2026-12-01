#!/usr/bin/env python3
"""Generate bicycle journeys between every pair of settlement map markers within reach, per world.

Writes <output>/<world tag>/trip-NNN-{0,1}.txt road files and a catalogue.ini the journey controller reads.
A pair with no continuous road corridor is skipped and listed in the report; nothing is guessed."""
import argparse
import hashlib
import json
import pickle
import traceback
from pathlib import Path

import numpy as np

from build_road_journey import canonical, read_profile, surfaces, rows, ROOT
from road_network.corridor import Support, generate, smooth
from road_network.ground import read_ground
from road_network.sources import Assets
from road_network.statics import footprints, placed_statics
from road_network.stops import StopPlanner

#map marker types a cyclist has business at: city, settlement, encampment, town ruins
DESTINATION_TYPES = {1, 2, 3, 10}
ROAD_TERMS = ['road', 'street', 'highway']
STOP_REACH = 1500.


def load_profile(args):
    cached = args.cache / 'profile.pickle'
    current = hashlib.sha256((args.profile/'plugins.txt').read_bytes()+(args.profile/'modlist.txt').read_bytes()).hexdigest()
    if args.reuse_profile and cached.exists():
        db = pickle.load(cached.open('rb'))
        #an older profile without marker data has to be read again
        if db.get('profile_hash') == current and any('marker' in r for r in db['refs'].values()):
            assets = Assets(args.data, args.profile)
            assets.index_archives([s['name'] for s in db['inputs']], args.profile)
            return db, assets
    args.cache.mkdir(parents=True, exist_ok=True)
    db, assets = read_profile(args.data, args.profile, args.espfmt, args.cache)
    db['profile_hash'] = current
    pickle.dump(db, cached.open('wb'))
    return db, assets


def destinations(db, world, types):
    found = []
    for key, ref in db['refs'].items():
        marker = ref.get('marker')
        if not marker or ref.get('world') != world or ref['flags'] & (0x20 | 0x800) or ref['conditional']:
            continue
        if marker['type'] in types and marker['name']:
            found.append(dict(ref=key, name=marker['name'], type=marker['type'], pose=np.asarray(ref['pose'][:3])))
    return sorted(found, key=lambda d: d['name'])


def pairs(stops, minimum, maximum, neighbours):
    #each destination links to its nearest few neighbours within reach; the road network does the rest
    seen = set()
    for i, a in enumerate(stops):
        ranked = sorted(((float(np.linalg.norm(a['pose'][:2]-b['pose'][:2])), j) for j, b in enumerate(stops) if j != i))
        taken = 0
        for distance, j in ranked:
            if taken >= neighbours:
                break
            if not minimum <= distance <= maximum:
                continue
            taken += 1
            key = (min(i, j), max(i, j))
            if key in seen:
                continue
            seen.add(key)
            yield a, stops[j], distance


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--data', type=Path, default=Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data'))
    parser.add_argument('--profile', type=Path, default=Path('/mnt/d/Modding/VNV/profiles/Viva New Vegas Extended'))
    parser.add_argument('--espfmt', type=Path, default=ROOT.parent/'esp-mcp-server')
    parser.add_argument('--cache', type=Path, default=Path('/tmp/drivables-road-network'))
    parser.add_argument('--reuse-profile', action='store_true')
    parser.add_argument('--world', required=True, help='plugin:formid, for example FalloutNV.esm:0DA726')
    parser.add_argument('--types', default=','.join(str(t) for t in sorted(DESTINATION_TYPES)))
    parser.add_argument('--minimum', type=float, default=5000, help='shortest trip between markers in units')
    parser.add_argument('--maximum', type=float, default=45000, help='longest trip between markers in units')
    parser.add_argument('--limit', type=int, default=0, help='stop after this many successful trips (0 = all)')
    parser.add_argument('--neighbours', type=int, default=3, help='nearest destinations each marker links to')
    parser.add_argument('--pairs', default='', help='explicit trips, start>end marker refs separated by commas, in place of nearest neighbours')
    parser.add_argument('--line', default='', help='catalogue directory name for a separate line, defaults to the world tag')
    parser.add_argument('--quest', default='', help='plugin:formid of the encounter quest that rides this catalogue')
    parser.add_argument('--stop-seconds', type=int, default=90, help='seconds a rider spends at each stop')
    parser.add_argument('--factions', type=Path, help='json of marker ref to the census kind whose place it is, a trip between two of one kind is ridden by that kind alone')
    parser.add_argument('--stays', type=Path, help='json of marker ref to seconds a rider spends there, in place of --stop-seconds for those markers')
    parser.add_argument('--cruise', type=float, default=0, help='riding pace for this catalogue, 0 keeps the bicycle pace')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    db, assets = load_profile(args)
    world = canonical(args.world)
    if world not in db['worlds']:
        raise ValueError('world is absent from the installed profile')
    types = {int(t) for t in args.types.split(',') if t.strip()}
    stops = destinations(db, world, types)
    print(f'{len(stops)} destination markers in {db["worlds"][world].get("name") or world}', flush=True)
    tag = args.line or world.replace(':', '-').replace('.', '_')
    out = args.output / tag
    if args.pairs:
        by_ref = {s['ref']: s for s in stops}
        wanted = [tuple(canonical(r.strip()) for r in pair.split('>')) for pair in args.pairs.split(',') if pair.strip()]
        missing = sorted({r for pair in wanted for r in pair if r not in by_ref})
        if missing:
            raise ValueError(f'pair markers are not destinations in this world: {missing}')
        stops = sorted({r for pair in wanted for r in pair}, key=lambda r: by_ref[r]['name'])
        stops = [by_ref[r] for r in stops]
        chosen = [(by_ref[a], by_ref[b], float(np.linalg.norm(by_ref[a]['pose'][:2]-by_ref[b]['pose'][:2]))) for a, b in wanted]
    else:
        chosen = list(pairs(stops, args.minimum, args.maximum, args.neighbours))
    out.mkdir(parents=True, exist_ok=True)
    low = np.min([s['pose'][:2] for s in stops], axis=0)-12000
    high = np.max([s['pose'][:2] for s in stops], axis=0)+12000
    triangles, collision, models, unresolved = surfaces(db, assets, world, low, high, args.cache, ROAD_TERMS)
    ground = read_ground(db['inputs'], world, args.espfmt, args.cache)
    #a wreck, a sign or a rock standing on the navmesh is no road, the course and its width keep clear of each
    obstacles = footprints(db, assets, placed_statics(db, assets, world, args.espfmt, args.cache), Support(ground, collision).height, low, high,
                           ground=ground, cache=args.cache)
    print(f'{len(obstacles)} placed static outlines and {len(obstacles.walls)} wall faces stand in the way of a ride', flush=True)
    trips, skipped = [], []
    stays = {canonical(k): int(v) for k, v in json.loads(args.stays.read_text()).items()} if args.stays else {}
    factions = {canonical(k): v for k, v in json.loads(args.factions.read_text()).items()} if args.factions else {}

    def write():
        lines = ['; generated journey catalogue; gameplay acceptance per trip pending',
                 '[Catalogue]', f'sWorld={args.world}', f'iTrips={len(trips)}', 'bApproved=0']
        if args.cruise > 0:
            lines.append(f'fCruise={args.cruise:g}')
        lines += [
                 f'iRevision={int(hashlib.sha256(json.dumps([t["files"] for t in trips]).encode()).hexdigest()[:7], 16) % 1000000 + 1}']
        for t in trips:
            lines += [f'[Trip{t["number"]}]', f'sName={t["label"]}', f'sStart={t["start"]}', f'sEnd={t["end"]}',
                      f'sOutward={t["files"][0]["name"]}', f'sReturn={t["files"][1]["name"]}',
                      'fParkingStart=%.1f,%.1f,%.1f' % tuple(t['parking'][0]), 'fParkingEnd=%.1f,%.1f,%.1f' % tuple(t['parking'][1]),
                      'fActivityStart=%.1f,%.1f,%.1f' % tuple(t['activity'][0]), 'fActivityEnd=%.1f,%.1f,%.1f' % tuple(t['activity'][1]),
                      f'iStopSeconds={args.stop_seconds}']
            if factions.get(t['start']) and factions.get(t['start']) == factions.get(t['end']):
                lines.append(f'sFaction={factions[t["start"]]}')
            lines += ['fBoundsLow=%.1f,%.1f,%.1f' % tuple(t['bounds'][0]), 'fBoundsHigh=%.1f,%.1f,%.1f' % tuple(t['bounds'][1])]
            if stays:
                lines += [f'iStopSecondsStart={stays.get(t["start"], args.stop_seconds)}', f'iStopSecondsEnd={stays.get(t["end"], args.stop_seconds)}']
        (out / 'catalogue.ini').write_text('\n'.join(lines)+'\n')
        report = dict(world=world, inputs=db['inputs'], profile_hash=db['profile_hash'], models=models, unresolved_assets=unresolved,
                      destinations=[dict(ref=s['ref'], name=s['name'], type=s['type']) for s in stops], trips=trips, skipped=skipped,
                      status='generated; in-game riding acceptance pending per trip')
        (out / 'catalogue.json').write_text(json.dumps(report, indent=2)+'\n')
        index = args.output / 'catalogues.ini'
        entries = {}
        if index.exists():
            section = None
            for line in index.read_text().splitlines():
                if line.startswith('[') and line.endswith(']'):
                    section = line[1:-1]
                elif section and '=' in line:
                    entries.setdefault(section, {})[line.split('=', 1)[0]] = line.split('=', 1)[1]
        entries = {k: v for k, v in entries.items() if v.get('sDirectory', '') != tag}
        entry = dict(sWorld=args.world, sDirectory=tag)
        if args.quest:
            entry['sQuest'] = args.quest
        entries[f'Catalogue{len(entries)}'] = entry
        text = ['; worlds with a generated journey catalogue; the directory holds catalogue.ini and its road files']
        for n, (k, v) in enumerate(sorted(entries.items())):
            text += [f'[Catalogue{n}]'] + [f'{kk}={vv}' for kk, vv in v.items()]
        index.write_text('\n'.join(text)+'\n')

    for index, (a, b, distance) in enumerate(chosen):
        if args.limit and len(trips) >= args.limit:
            break
        label = f'{a["name"]} to {b["name"]}'
        try:
            #a wreck across the way in leaves the marker itself out of reach, the road ends at the nearest clear ground by it
            corridor = generate(ground, triangles, collision, a['pose'], b['pose'], obstacles=obstacles,
                                areas=tuple((*s['pose'][:2], STOP_REACH) for s in (a, b)))
            centreline, _, _ = smooth(corridor)
            routes, activities, _ = StopPlanner(corridor, Support(ground, collision, corridor['nav'])).routes(centreline)
            data = [rows(route, corridor, args.cruise or 4.) for route in routes]
        except Exception as exc:
            skipped.append(dict(trip=label, start=a['ref'], end=b['ref'], reason=str(exc)))
            print(f'skip {label}: {exc}', flush=True)
            continue
        number = len(trips)
        files = []
        for direction, road in enumerate(data):
            path = out / f'trip-{number:03d}-{direction}.txt'
            np.savetxt(path, road, fmt='%.3f %.3f %.3f %.2f %.1f %.2f %d',
                       header=f'{label}; generated from installed road surfaces and native navigation')
            files.append(dict(name=path.name, sha256=hashlib.sha256(path.read_bytes()).hexdigest(), nodes=len(road),
                              length=float(np.linalg.norm(np.diff(road[:, :3], axis=0), axis=1).sum())))
        trips.append(dict(number=number, label=label, start=a['ref'], end=b['ref'], distance=distance, files=files,
                          parking=[r[0][:3].tolist() for r in routes], activity=[p.tolist() for p in activities],
                          approach=[r[-1][:3].tolist() for r in routes],
                          bounds=[np.min([np.min(r[:, :3], axis=0) for r in data], axis=0).tolist(), np.max([np.max(r[:, :3], axis=0) for r in data], axis=0).tolist()]))
        print(f'trip {number:03d} {label}: {files[0]["length"]:.0f} units', flush=True)
        write()
    write()
    print(json.dumps(dict(trips=len(trips), skipped=len(skipped), output=str(out)), indent=2))


if __name__ == '__main__':
    main()
