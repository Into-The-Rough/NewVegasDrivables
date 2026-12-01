#!/usr/bin/env python3
"""Generate a bicycle journey from an installed world's roads and navigation data."""
import argparse
import hashlib
import json
import pickle
from collections import defaultdict
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

from road_network.corridor import Support, generate, smooth
from road_network.geometry import collision_triangles, placed, surface_triangles
from road_network.ground import read_ground
from road_network.sources import Assets, kCache, kData, kProfile, read_profile
from road_network.statics import footprints, placed_statics
from road_network.stops import StopPlanner

ROOT = Path(__file__).resolve().parents[1]


def canonical(value):
    plugin, number = value.rsplit(':', 1)
    return f'{plugin.lower()}:{int(number, 16):06X}'


def surfaces(db, assets, world, low, high, cache, terms):
    models = defaultdict(list)
    for key, ref in db['refs'].items():
        base = db['bases'].get(ref['base'])
        if ref['world'] == world and base and not base['flags'] & 0x20 and not ref['flags'] & (0x20 | 0x800) and not ref['conditional']:
            models[base['model']].append(ref)
    parts, solids, sources, unresolved = [], [], [], []
    term_hash = hashlib.sha256(','.join(terms).encode()).hexdigest()[:8]
    for index, (model, refs) in enumerate(sorted(models.items())):
        blob, origin, error = assets.mesh(model)
        if error:
            unresolved.append(dict(model=model, reason=error))
            continue
        if not any(term.encode() in blob.lower() for term in terms):
            assets.cache.clear()
            continue
        digest = hashlib.sha256(blob).hexdigest()
        path = cache / f'mesh-v3-{digest}-{term_hash}.npz'
        if path.exists():
            with np.load(path) as data:
                triangles, collision = data['triangles'], data['collision']
        else:
            triangles, textures = surface_triangles(blob, terms)
            collision = collision_triangles(blob) if len(triangles) else np.empty((0, 3, 3))
            np.savez_compressed(path, triangles=triangles, collision=collision, textures=textures)
        found = False
        for ref in refs:
            t = placed(triangles, ref['pose'], ref['scale'])
            t = t[np.all((t[:, :, :2].max(1) >= low) & (t[:, :, :2].min(1) <= high), axis=1)]
            if len(t):
                parts.append(t)
                found = True
                c = placed(collision, ref['pose'], ref['scale'])
                solids.append(c[np.all((c[:, :, :2].max(1) >= low) & (c[:, :, :2].min(1) <= high), axis=1)])
        if found:
            sources.append(dict(model=model, source=origin, sha256=digest))
        assets.cache.clear()
        if index % 100 == 0 or found:
            print(f'roads: {index+1}/{len(models)} models, {len(sources)} used', flush=True)
    #the render mesh says where the road is painted, the collision says where a wheel stands
    return (np.concatenate(parts) if parts else np.empty((0, 3, 3))), (np.concatenate(solids) if solids else np.empty((0, 3, 3))), sources, unresolved


def rows(route, corridor, pace=4.):
    tree = cKDTree(corridor['points'])
    widths = np.full(len(route), 180.)
    passing = np.ones(len(route), dtype=bool)
    for i, (a, b) in enumerate(zip(route[:-1], route[1:])):
        length = np.linalg.norm(b[:2]-a[:2])
        if not 10 <= length <= 500:
            raise ValueError(f'invalid journey point spacing: {length}')
        line = a+(b-a)*np.linspace(0, 1, int(np.ceil(length/16))+1)[:, None]
        distance, nearest = tree.query(line)
        if distance.max() > 25 or abs(line[:, 2]-corridor['points'][nearest, 2]).max() > 24:
            raise ValueError(f'unsupported journey segment {i}')
        room = float(corridor['room'][nearest].min()-32)
        widths[i:i+2] = np.minimum(widths[i:i+2], room)
        passing[i:i+2] &= bool(room >= 160 and corridor['distance'][nearest].max() <= 64)
    if widths.min() < 40 or len(route) > 4096:
        raise ValueError('journey exceeds controller limits')
    progress = np.r_[0, np.cumsum(np.linalg.norm(np.diff(route[:, :2], axis=0), axis=1))]
    speed = np.where(progress[-1]-progress < 1800, 1.5, pace)
    return np.column_stack((route, widths, np.full(len(route), 80.), speed, passing))


def run(args):
    args.cache.mkdir(parents=True, exist_ok=True)
    cached = args.cache / 'profile.pickle'
    current = hashlib.sha256((args.profile/'plugins.txt').read_bytes()+(args.profile/'modlist.txt').read_bytes()).hexdigest()
    db = pickle.load(cached.open('rb')) if args.reuse_profile and cached.exists() else None
    if db and current == db['profile_hash'] and all(hashlib.sha256(Path(s['path']).read_bytes()).hexdigest() == s['sha256'] for s in db['inputs']):
        assets = Assets(args.data, args.profile)
        assets.index_archives([s['name'] for s in db['inputs']], args.profile)
    else:
        db, assets = read_profile(args.data, args.profile, args.espfmt, args.cache)
        db['profile_hash'] = current
        pickle.dump(db, cached.open('wb'))
    world = canonical(args.world)
    if world not in db['worlds'] or db['worlds'][world]['flags'] & 0x20:
        raise ValueError('requested world is absent or deleted')
    hints = []
    for key in (args.start, args.end):
        ref = db['refs'].get(canonical(key))
        if not ref or ref['world'] != world or ref['flags'] & (0x20 | 0x800) or ref['conditional']:
            raise ValueError(f'destination is unavailable in this world: {key}')
        hints.append(np.asarray(ref['pose'][:3]))
    low, high = np.minimum(*hints)[:2]-12000, np.maximum(*hints)[:2]+12000
    triangles, collision, models, unresolved = surfaces(db, assets, world, low, high, args.cache, ['road', 'street', 'highway'])
    ground = read_ground(db['inputs'], world, args.espfmt, args.cache)
    obstacles = footprints(db, assets, placed_statics(db, assets, world, args.espfmt, args.cache), Support(ground, collision).height, low, high,
                           ground=ground, cache=args.cache)
    corridor = generate(ground, triangles, collision, *hints, obstacles=obstacles, areas=tuple((*h[:2], 1500.) for h in hints))
    centreline, _, _ = smooth(corridor)
    routes, activities, main = StopPlanner(corridor, Support(ground, collision, corridor['nav'])).routes(centreline)
    data = [rows(route, corridor) for route in routes]
    args.output.mkdir(parents=True, exist_ok=True)
    files = []
    for direction, road in enumerate(data):
        path = args.output / f'{args.name}-{direction}.txt'
        with path.open('w', newline='\n') as out:
            np.savetxt(out, road, fmt='%.3f %.3f %.3f %.2f %.1f %.2f %d', header='generated from installed road surfaces and native navigation; gameplay acceptance pending')
        files.append(dict(name=path.name, sha256=hashlib.sha256(path.read_bytes()).hexdigest(), nodes=len(road),
                          length=float(np.linalg.norm(np.diff(road[:, :3], axis=0), axis=1).sum())))
    report = dict(world=world, hints=[canonical(args.start), canonical(args.end)], inputs=db['inputs'], models=models,
                  profile_hash=db['profile_hash'], navigation=corridor['evidence'], files=files, unresolved_assets=unresolved,
                  parking=[route[0].tolist() for route in routes], activity=[p.tolist() for p in activities],
                  routes=[route.tolist() for route in routes], status='generated; in-game riding acceptance pending')
    (args.output / f'{args.name}.json').write_text(json.dumps(report, indent=2)+'\n', newline='\n')
    np.savez_compressed(args.cache / f'{args.name}-corridor.npz', **{k:v for k,v in corridor.items() if k != 'evidence'})
    print(json.dumps(dict(files=files, parking=report['parking'], activity=report['activity']), indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--data', type=Path, default=kData)
    parser.add_argument('--profile', type=Path, default=kProfile)
    parser.add_argument('--espfmt', type=Path, default=ROOT.parent/'esp-mcp-server')
    parser.add_argument('--cache', type=Path, default=kCache)
    parser.add_argument('--reuse-profile', action='store_true')
    parser.add_argument('--world', required=True)
    parser.add_argument('--start', required=True)
    parser.add_argument('--end', required=True)
    parser.add_argument('--name', required=True)
    parser.add_argument('--output', type=Path, required=True)
    arguments = parser.parse_args()
    if not arguments.name.replace('_', '').replace('-', '').isalnum():
        parser.error('name must contain only letters, numbers, hyphens or underscores')
    run(arguments)
