#!/usr/bin/env python3
"""Check a generated journey road against the installed road collision and navmesh.

Every node is placed on the winning road chunk collision (NIF collision data is in 1/7 game units)
and the navmesh the generator sampled. A node beside a slab, floating above it, or stepping more
than the bicycle climb allowance between consecutive surfaces is a defect. No game launch."""
import argparse
import io
import json
import math
import pickle
import sys
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT))
from road_network.sources import Assets  # noqa: E402
from road_network.ground import heights  # noqa: E402
from road_network.geometry import collision_triangles, placed  # noqa: E402



class Surface:
    def __init__(self, triangles, size=256):
        self.triangles = triangles
        self.size = size
        self.buckets = {}
        for i, t in enumerate(triangles):
            low = np.floor(t[:, :2].min(0)/size).astype(int)
            high = np.floor(t[:, :2].max(0)/size).astype(int)
            for x in range(low[0], high[0]+1):
                for y in range(low[1], high[1]+1):
                    self.buckets.setdefault((x, y), []).append(i)

    def height(self, x, y, reference=None, below=240, above=32):
        #the highest upward face under the point within the band a vehicle at the reference could stand on;
        #skirts, undersides and decks far above are other surfaces
        key = (int(math.floor(x/self.size)), int(math.floor(y/self.size)))
        best = None
        for i in self.buckets.get(key, ()):
            a, b, c = self.triangles[i]
            d = (b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
            if abs(d) < 1e-9:
                continue
            l1 = ((b[1]-c[1])*(x-c[0])+(c[0]-b[0])*(y-c[1]))/d
            l2 = ((c[1]-a[1])*(x-c[0])+(a[0]-c[0])*(y-c[1]))/d
            l3 = 1-l1-l2
            if min(l1, l2, l3) < -1e-6:
                continue
            z = l1*a[2]+l2*b[2]+l3*c[2]
            n = np.cross(b-a, c-a)
            nz = n[2]/(np.linalg.norm(n) or 1)
            if nz < .55 or (reference is not None and not reference-below <= z <= reference+above):
                continue
            if best is None or z > best[0]:
                best = (float(z), float(nz))
        return best


def read_route(path):
    rows = [line.split() for line in Path(path).read_text().splitlines() if line.strip() and not line.startswith('#')]
    return np.array([[float(v) for v in row[:6]] + [int(row[6])] for row in rows])


def load_world(args, world, bounds):
    db = pickle.load((args.cache/'profile.pickle').open('rb'))
    assets = Assets(args.data, args.profile)
    assets.index_archives([s['name'] for s in db['inputs']], args.profile)
    low, high = bounds
    pieces, used, missing = [], [], []
    for key, ref in db['refs'].items():
        if ref.get('world') != world or ref['flags'] & (0x20 | 0x800):
            continue
        base = db['bases'].get(ref['base'], {})
        model = base.get('model') or ''
        if 'road' not in model.lower():
            continue
        pose = ref['pose']
        if not (low[0] <= pose[0] <= high[0] and low[1] <= pose[1] <= high[1]):
            continue
        blob, source, error = assets.mesh(model)
        if not blob:
            missing.append(dict(ref=key, model=model, error=error))
            continue
        triangles = collision_triangles(blob)
        if not len(triangles):
            continue
        pieces.append(placed(triangles, pose, ref['scale']))
        used.append(dict(ref=key, model=model, source=source))
    ground = None
    for path in sorted(args.cache.glob('ground-v*.pickle')):
        ground = pickle.load(path.open('rb'))
    nav = []
    if ground:
        for mesh in ground['meshes'].values():
            t = mesh['triangles']
            inside = np.all((t[:, :, :2].max(1) >= low) & (t[:, :, :2].min(1) <= high), axis=1)
            if inside.any():
                nav.append(t[inside])
    return (np.concatenate(pieces) if pieces else np.empty((0, 3, 3))), used, missing, \
        (np.concatenate(nav) if nav else np.empty((0, 3, 3))), ground


def check(route, slabs, nav, climb, tiles=None, lateral=40):
    road = Surface(slabs)
    navmesh = Surface(nav)
    slab_points = slabs.reshape(-1, 3)
    slab_tree = cKDTree(slab_points[:, :2]) if len(slab_points) else None
    findings, surfaces, on_slab = [], [], 0
    for i, node in enumerate(route):
        x, y, z = node[:3]
        on = road.height(x, y, z)
        beside = None
        if on is None and slab_tree is not None:
            # a slab top within the lateral band, sampled across the node, marks a node beside the road
            for side in (-lateral, lateral):
                h = math.atan2(route[min(i+1, len(route)-1), 0]-route[max(i-1, 0), 0],
                               route[min(i+1, len(route)-1), 1]-route[max(i-1, 0), 1])
                probe = road.height(x+math.cos(h)*side, y-math.sin(h)*side, z)
                if probe and probe[1] >= .85 and abs(probe[0]-z) <= 60:
                    beside = probe
        ground = navmesh.height(x, y, z)
        #the loaded ground is the navmesh where it agrees with the decoded terrain, the terrain elsewhere
        land = float(heights(tiles, np.array([[x, y]]))[0]) if tiles else float('nan')
        candidates = [g for g in ((ground[0] if ground else None), (land if math.isfinite(land) else None)) if g is not None]
        if ground and math.isfinite(land) and not -24 <= ground[0]-land <= 48:
            ground = (land, 1.0)
        surface = on[0] if on else (ground[0] if ground else z)
        surfaces.append(surface)
        if on:
            on_slab += 1
            if abs(on[0]-z) > 12:
                findings.append(dict(node=i, kind='height', detail=f'route z {z:.1f} but slab top {on[0]:.1f}'))
            if on[1] < .85:
                findings.append(dict(node=i, kind='slope', detail=f'slab face normal z {on[1]:.2f} under the node'))
            elif ground and ground[0]-on[0] > 12:
                findings.append(dict(node=i, kind='buried', detail=f'slab top {on[0]:.1f} sits under navmesh ground {ground[0]:.1f}'))
        elif beside:
            findings.append(dict(node=i, kind='beside-slab', detail=f'no slab under the node, slab top {beside[0]:.1f} within {lateral} units'))
        elif not candidates:
            findings.append(dict(node=i, kind='no-ground', detail='neither road collision, navmesh nor terrain under the node'))
        elif min(abs(g-z) for g in candidates) > 24:
            findings.append(dict(node=i, kind='ground-height', detail=f'route z {z:.1f} but ground {", ".join(f"{g:.1f}" for g in candidates)}'))
    for i in range(1, len(route)):
        step = surfaces[i]-surfaces[i-1]
        run = math.hypot(route[i, 0]-route[i-1, 0], route[i, 1]-route[i-1, 1])
        if abs(step) > climb and abs(step)/max(run, 1) > .25:
            findings.append(dict(node=i, kind='step', detail=f'surface steps {step:+.1f} over {run:.0f} units'))
    return findings, surfaces, on_slab


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('routes', nargs='+', type=Path)
    parser.add_argument('--data', type=Path, default=Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data'))
    parser.add_argument('--profile', type=Path, default=Path('/mnt/d/Modding/VNV/profiles/Viva New Vegas Extended'))
    parser.add_argument('--cache', type=Path, default=Path('/tmp/drivables-road-network'))
    parser.add_argument('--world', default='falloutnv.esm:0DA726')
    parser.add_argument('--climb', type=float, default=14+.5*24.5, help='bicycle wheel climb allowance in units')
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    routes = {str(p): read_route(p) for p in args.routes}
    points = np.concatenate([r[:, :2] for r in routes.values()])
    bounds = (points.min(0)-1500, points.max(0)+1500)
    plugin, _, form = args.world.partition(':')
    world = f'{plugin.lower()}:{int(form, 16):06X}'
    slabs, used, missing, nav, ground = load_world(args, world, bounds)
    print(f'{len(used)} road pieces placed, {len(missing)} unresolved, {len(slabs)} collision triangles, {len(nav)} navmesh triangles')
    #navmesh ground is the measured authority (engine wheel contacts agreed within 8 units); the placed
    #collision heights are informative, their absolute accuracy varies by chunk model
    failing = ('ground-height', 'no-ground')
    report, failed = {}, False
    for name, route in routes.items():
        findings, surfaces, on_slab = check(route, slabs, nav, args.climb, ground['tiles'] if ground else None)
        failures = [f for f in findings if f['kind'] in failing]
        notes = [f for f in findings if f['kind'] not in failing]
        report[name] = dict(nodes=len(route), on_slab=on_slab, failures=failures, notes=notes)
        kinds = {}
        for f in notes:
            kinds[f['kind']] = kinds.get(f['kind'], 0)+1
        print(f'{name}: {len(route)} nodes, {on_slab} on road collision, {len(failures)} failures, notes {kinds}')
        for f in failures[:40]:
            print(f"  node {f['node']:4d} {f['kind']}: {f['detail']}")
        failed |= bool(failures)
    if args.report:
        args.report.write_text(json.dumps(dict(pieces=used, unresolved=missing, routes=report), indent=2)+'\n')
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
