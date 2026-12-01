from collections import defaultdict

import numpy as np
from numba import njit
from scipy.sparse.csgraph import dijkstra
from scipy.spatial import cKDTree

from road_network.geometry import deduplicate, raster
from road_network.ground import heights, road_paint
from road_network.network import connect, kClimbGrade
from road_network.statics import cut_edges, kHeadroom, kProbeAbove, kStep


class SpatialBins:
    def __init__(self, shapes, padding=0, size=512):
        self.size = size
        buckets = defaultdict(list)
        for i, shape in enumerate(shapes):
            low = np.floor((shape[:, :2].min(0)-padding)/size).astype(int)
            high = np.floor((shape[:, :2].max(0)+padding)/size).astype(int)
            for x in range(low[0], high[0]+1):
                for y in range(low[1], high[1]+1):
                    buckets[x, y].append(i)
        self.keys = sorted(buckets)
        self.lookup = {key: i for i, key in enumerate(self.keys)}
        self.offsets = np.r_[0, np.cumsum([len(buckets[k]) for k in self.keys])]
        self.indices = np.asarray([i for k in self.keys for i in buckets[k]], dtype=np.int64)

    def rows(self, points):
        cells, inverse = np.unique(np.floor(points[:, :2]/self.size).astype(int), axis=0, return_inverse=True)
        return np.asarray([self.lookup.get(tuple(cell), -1) for cell in cells])[inverse]


@njit(cache=True)
def _surface(points, terrain, triangles, rows, offsets, indices):
    result = terrain.copy()
    slab = np.zeros(len(points), dtype=np.bool_)
    for i, point in enumerate(points):
        if not np.isfinite(result[i]) or not -240 <= result[i]-point[2] <= 32:
            result[i] = -np.inf
        if rows[i] < 0:
            continue
        for index in indices[offsets[rows[i]]:offsets[rows[i]+1]]:
            a, b, c = triangles[index]
            divisor = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1])
            if abs(divisor) < .001:
                continue
            u = ((b[1]-c[1])*(point[0]-c[0]) + (c[0]-b[0])*(point[1]-c[1]))/divisor
            v = ((c[1]-a[1])*(point[0]-c[0]) + (a[0]-c[0])*(point[1]-c[1]))/divisor
            w = 1-u-v
            z = u*a[2]+v*b[2]+w*c[2]
            if min(u, v, w) >= -.00001 and -240 <= z-point[2] <= 32 and z > result[i]:
                result[i] = z
                slab[i] = True
    return result, slab


class Support:
    def __init__(self, ground, triangles, nav=None):
        normals = np.cross(triangles[:, 1]-triangles[:, 0], triangles[:, 2]-triangles[:, 0])
        upward = normals[:, 2] >= .85*np.linalg.norm(normals, axis=1)
        self.ground, self.triangles = ground, triangles[upward]
        self.bins = SpatialBins(self.triangles)
        self.nav = nav if nav is not None and len(nav) else None
        self.tree = cKDTree(self.nav[:, :2]) if self.nav is not None else None

    def height(self, points):
        return self.surface(points)[0]

    def surface(self, points):
        """heights and whether each stands on a road piece rather than the ground"""
        terrain = heights(self.ground['tiles'], points[:, :2])
        if self.tree is not None:
            #navmesh near the decoded terrain is the loaded ground (LAND measured 18 to 38 units low on the
            #Novac road); a navmesh piece far above it is a floating piece or another deck, not this ground
            distance, nearest = self.tree.query(points[:, :2])
            navz = self.nav[nearest, 2]
            agree = (distance <= 48) & np.isfinite(terrain) & (navz-terrain <= 48) & (navz-terrain >= -24)
            terrain = np.where(agree, navz, terrain)
        return _surface(points, terrain, self.triangles,
                        self.bins.rows(points), self.bins.offsets, self.bins.indices)


#a navmesh link across a cell border holds where the shared edges coincide in plan, their heights may disagree by a
#step without the link leading to another floor
kLinkPlan = 16.0
kLinkRise = 64.0


def boundaries(ground, low, high):
    result = []
    linked, rejected = 0, 0
    for key, mesh in ground['meshes'].items():
        triangles = mesh['triangles']
        take = np.flatnonzero(np.all((triangles[:, :, :2].max(1) >= low) &
                                    (triangles[:, :, :2].min(1) <= high), axis=1))
        for i in take:
            for slot, side in enumerate(mesh['sides'][i]):
                edge = mesh['portals'][i, slot]
                valid = False
                if side >= 0:
                    external = bool(mesh['flags'][i] & (1 << slot))
                    target, j = (mesh['external'][side] if side < len(mesh['external']) else ('', -1)) if external else (key, int(side))
                    other = ground['meshes'].get(target)
                    if other is not None and 0 <= j < len(other['triangles']):
                        for oslot, oside in enumerate(other['sides'][j]):
                            if oside < 0:
                                continue
                            oext = bool(other['flags'][j] & (1 << oslot))
                            back = (other['external'][oside] if oside < len(other['external']) else ('', -1)) if oext else (target, int(oside))
                            if back != (key, i):
                                continue
                            match = other['portals'][j, oslot]
                            valid = any(np.linalg.norm(edge[:, :2]-m[:, :2], axis=1).max() <= kLinkPlan
                                        and np.abs(edge[:, 2]-m[:, 2]).max() <= kLinkRise for m in (match, match[::-1]))
                            if valid:
                                break
                    linked += valid
                    rejected += not valid
                if not valid:
                    result.append(edge)
    return np.asarray(result).reshape(-1, 2, 3), dict(linked_sides=int(linked), rejected_links=int(rejected))


@njit(cache=True)
def _clearance(points, edges, rows, offsets, indices, maximum):
    result = np.full(len(points), maximum)
    for i, point in enumerate(points):
        if rows[i] < 0:
            continue
        for index in indices[offsets[rows[i]]:offsets[rows[i]+1]]:
            a, b = edges[index]
            delta = b-a
            length = delta[0]**2+delta[1]**2
            t = min(1., max(0., ((point[0]-a[0])*delta[0]+(point[1]-a[1])*delta[1])/length)) if length > .001 else 0.
            nearest = a+delta*t
            if abs(nearest[2]-point[2]) <= 240:
                result[i] = min(result[i], np.linalg.norm(nearest[:2]-point[:2]))
    return result


class Clearance:
    def __init__(self, edges, maximum=512):
        self.edges, self.maximum = edges, maximum
        self.bins = SpatialBins(edges, maximum)

    def distance(self, points):
        return _clearance(points, self.edges, self.bins.rows(points), self.bins.offsets,
                          self.bins.indices, float(self.maximum))


#grade at which a link costs its length again, so a route climbs only where no gentler way exists
kGradeCost = .3

#bicycle wheel travel 14 plus half the 24.5 wheel radius, the kerb height the ride controller accepts
kBicycleStep = 26.25


def within(points, labels, start, end, areas):
    """the largest piece reaching into both ends' areas, from its point nearest the start to its point nearest the end"""
    inside = [np.hypot(points[:, 0] - x, points[:, 1] - y) <= r for x, y, r in areas]
    both = np.intersect1d(labels[inside[0]], labels[inside[1]])
    if not len(both):
        return None
    sizes = np.bincount(labels)
    piece = both[np.argmax(sizes[both])]
    ends = []
    for target, mask in ((start, inside[0]), (end, inside[1])):
        ids = np.flatnonzero((labels == piece) & mask)
        ends.append(int(ids[np.argmin(np.hypot(points[ids, 0] - target[0], points[ids, 1] - target[1]))]))
    return tuple(ends)


def split(points, labels, keep_mask, all_points, room, distance, start, end, room_min, reach):
    """where the start's and the end's pieces come closest, and why the samples between them were dropped"""
    tree = cKDTree(points)
    la, lb = labels[tree.query(start)[1]], labels[tree.query(end)[1]]
    a, b = points[labels == la], points[labels == lb]
    gap, j = cKDTree(b[:, :2]).query(a[:, :2])
    i = int(np.argmin(gap))
    mid = (a[i] + b[j[i]]) / 2
    near = cKDTree(all_points[:, :2]).query_ball_point(mid[:2], max(96.0, float(gap[i]) / 2 + 64))
    dropped = [k for k in near if not keep_mask[k]]
    narrow = sum(room[k] < room_min for k in dropped)
    offroad = sum(distance[k] > reach for k in dropped)
    why = 'narrow' if narrow >= offroad and narrow else 'off road' if offroad else 'height step or seam'
    return (f'pieces split {gap[i]:.0f} units apart at {mid[0]:.0f}/{mid[1]:.0f} ({why}: {len(dropped)} dropped samples, '
        f'{narrow} under {room_min:.0f} room, {offroad} beyond road reach)')


#a ride's middle keeps this far from the outline of a placed static where the caller names no ride class of its own, the
#narrowest strip the controller takes and its edge margin
kStaticRoom = 80.0
#units from a recognised road surface a course keeps within unless it is given open ground to cross
kRoadReach = 1024.0


@njit(cache=True)
def _band(triangle, low, high, out, scratch):
    """a triangle cut to the slab between two heights, its polygon's corners into out, their count"""
    count = 3
    for k in range(3):
        out[k] = triangle[k]
    for side in range(2):
        level = low if side == 0 else high
        kept = 0
        for k in range(count):
            p, q = out[k], out[(k + 1) % count]
            pin = p[2] >= level if side == 0 else p[2] <= level
            qin = q[2] >= level if side == 0 else q[2] <= level
            if pin:
                scratch[kept] = p
                kept += 1
            if pin != qin:
                scratch[kept] = p + (q - p) * (level - p[2]) / (q[2] - p[2])
                kept += 1
        for k in range(kept):
            out[k] = scratch[k]
        count = kept
        if count == 0:
            break
    return count


@njit(cache=True)
def _wall_room(points, stand, walls, boxes, candidates, maximum, step, headroom):
    result = np.full(len(points), maximum)
    polygon, scratch = np.empty((8, 3)), np.empty((8, 3))
    for i in range(len(points)):
        x, y, low, high = points[i, 0], points[i, 1], stand[i] + step, stand[i] + headroom
        best = maximum
        for index in candidates:
            box = boxes[index]
            if box[4] < low or box[5] > high:
                continue
            if max(box[0] - x, x - box[2], 0.) ** 2 + max(box[1] - y, y - box[3], 0.) ** 2 >= best * best:
                continue
            count = _band(walls[index], low, high, polygon, scratch)
            if count == 0:
                continue
            positive, negative = True, True
            for k in range(count):
                a, b = polygon[k], polygon[(k + 1) % count]
                dx, dy = b[0] - a[0], b[1] - a[1]
                turn = dx * (y - a[1]) - dy * (x - a[0])
                positive &= turn >= 0
                negative &= turn <= 0
                length = dx * dx + dy * dy
                t = min(1., max(0., ((x - a[0]) * dx + (y - a[1]) * dy) / length)) if length > 1e-6 else 0.
                best = min(best, np.hypot(a[0] + dx * t - x, a[1] + dy * t - y))
            if count >= 3 and (positive or negative):
                best = 0.
            if best == 0.:
                break
        result[i] = best
    return result


@njit(cache=True)
def _wall_rays(points, rights, walls, boxes, candidates, reach, step, headroom):
    result = np.full((len(points), 2), reach)
    owner = np.full((len(points), 2), -1)
    polygon, scratch = np.empty((8, 3)), np.empty((8, 3))
    for i in range(len(points)):
        x, y, low, high = points[i, 0], points[i, 1], points[i, 2] + step, points[i, 2] + headroom
        for index in candidates:
            box = boxes[index]
            if box[4] < low or box[5] > high:
                continue
            if max(box[0] - x, x - box[2], 0.) ** 2 + max(box[1] - y, y - box[3], 0.) ** 2 >= max(result[i, 0], result[i, 1]) ** 2:
                continue
            count = _band(walls[index], low, high, polygon, scratch)
            if count == 0:
                continue
            positive, negative = True, True
            for k in range(count):
                a, b = polygon[k], polygon[(k + 1) % count]
                ex, ey = b[0] - a[0], b[1] - a[1]
                turn = ex * (y - a[1]) - ey * (x - a[0])
                positive &= turn >= 0
                negative &= turn <= 0
                wx, wy = a[0] - x, a[1] - y
                for side in range(2):
                    rx, ry = rights[i, 0] * (2 * side - 1), rights[i, 1] * (2 * side - 1)
                    cross = rx * ey - ry * ex
                    if abs(cross) < 1e-9:
                        continue
                    t = (wx * ey - wy * ex) / cross
                    u = (wx * ry - wy * rx) / cross
                    if t >= 0 and 0 <= u <= 1 and t < result[i, side]:
                        result[i, side] = t
                        owner[i, side] = index
            if count >= 3 and (positive or negative):
                result[i, 0], result[i, 1] = 0., 0.
                owner[i, 0], owner[i, 1] = index, index
                break
    return result, owner


#points are measured against the walls a tile this wide at a time
kWallTile = 1024.0


def _wall_tiles(points, walls, reach):
    """the walls near the points as contiguous triangles and their plan and height boxes, and per tile of points the
    points in it and the walls within reach of it"""
    lo, hi = points[:, :2].min(0)-reach, points[:, :2].max(0)+reach
    near = np.flatnonzero(np.all((walls[:, :, :2].max(1) >= lo) & (walls[:, :, :2].min(1) <= hi), axis=1))
    walls = np.ascontiguousarray(walls[near], dtype=float)
    boxes = np.column_stack((walls[:, :, :2].min(1), walls[:, :, :2].max(1), walls[:, :, 2].max(1), walls[:, :, 2].min(1)))
    tiles, inverse = np.unique(np.floor(points[:, :2]/kWallTile).astype(np.int64), axis=0, return_inverse=True)
    inverse = inverse.reshape(-1)
    order = np.argsort(inverse, kind='stable')
    bounds = np.r_[0, np.cumsum(np.bincount(inverse, minlength=len(tiles)))]
    groups = []
    for k, tile in enumerate(tiles):
        low, high = tile*kWallTile-reach, (tile+1)*kWallTile+reach
        candidates = np.flatnonzero((boxes[:, 2] >= low[0]) & (boxes[:, 0] <= high[0]) & (boxes[:, 3] >= low[1]) & (boxes[:, 1] <= high[1]))
        groups.append((order[bounds[k]:bounds[k+1]], candidates))
    return near, walls, boxes, groups


@njit(cache=True)
def _floor_under(points, stand, floors, candidates, rise):
    result = stand.copy()
    for i in range(len(points)):
        x, y = points[i, 0], points[i, 1]
        for index in candidates:
            a, b, c = floors[index]
            divisor = (b[1]-c[1])*(a[0]-c[0]) + (c[0]-b[0])*(a[1]-c[1])
            if abs(divisor) < .001:
                continue
            u = ((b[1]-c[1])*(x-c[0]) + (c[0]-b[0])*(y-c[1]))/divisor
            v = ((c[1]-a[1])*(x-c[0]) + (a[0]-c[0])*(y-c[1]))/divisor
            w = 1-u-v
            z = u*a[2]+v*b[2]+w*c[2]
            if min(u, v, w) >= -.00001 and result[i] < z <= stand[i]+rise:
                result[i] = z
    return result


def stand_on(points, floors, stand=None):
    """the height a ride stands at over each point: the highest of the floors within the ground probe's reach above the
    height it stands at otherwise, its own z unless stand gives one"""
    stand = np.asarray(points[:, 2] if stand is None else stand, dtype=float)
    if floors is None or not len(floors) or not len(points):
        return stand.copy()
    _, floors, _, groups = _wall_tiles(points, floors, 0.)
    result = stand.copy()
    points = np.ascontiguousarray(points[:, :3], dtype=float)
    for take, candidates in groups:
        if len(candidates):
            result[take] = _floor_under(points[take], np.ascontiguousarray(stand[take]), floors, candidates, kProbeAbove)
    return result


def wall_room(points, walls, stand=None, maximum=512., floors=None):
    """each point's plan distance to the part of the walls in the band a ride needs clear over the height it stands at,
    its own z unless stand gives one, raised to the floors it stands on, nothing inside one"""
    room = np.full(len(points), maximum)
    if walls is None or not len(walls) or not len(points):
        return room
    stand = stand_on(points, floors, stand)
    _, walls, boxes, groups = _wall_tiles(points, walls, maximum)
    points = np.ascontiguousarray(points[:, :3], dtype=float)
    for take, candidates in groups:
        if len(candidates):
            room[take] = _wall_room(points[take], stand[take], walls, boxes, candidates, float(maximum), kStep, kHeadroom)
    return room


def wall_rays(points, rights, walls, reach=1000., floors=None):
    """from each point along -right (left) and +right, the distance to the first wall in the band a ride needs clear over
    the floor it stands on there, the reach where none is met, 0 both ways inside one, and the wall's index, -1 where none"""
    result, owner = np.full((len(points), 2), reach), np.full((len(points), 2), -1)
    if walls is None or not len(walls) or not len(points):
        return result, owner
    points = np.column_stack((points[:, :2], stand_on(points, floors)))
    near, walls, boxes, groups = _wall_tiles(points, walls, reach)
    points, rights = np.ascontiguousarray(points, dtype=float), np.ascontiguousarray(rights, dtype=float)
    for take, candidates in groups:
        if len(candidates):
            result[take], found = _wall_rays(points[take], rights[take], walls, boxes, candidates, float(reach), kStep, kHeadroom)
            owner[take] = np.where(found >= 0, near[np.maximum(found, 0)], -1)
    return result, owner


def obstructed(points, obstacles, maximum=512., stand=None):
    """each point's plan distance to the nearest placed static outline standing at its height and to the walls the
    obstacles carry over the floor it stands on (stand, else its own z, raised to their floors), nothing inside one"""
    room = wall_room(points, getattr(obstacles, 'walls', None), stand, maximum, getattr(obstacles, 'floors', None))
    if not obstacles:
        return room
    edges = np.concatenate([np.stack((o, np.roll(o, -1, axis=0)), axis=1) for o in obstacles])
    room = np.minimum(room, Clearance(edges, int(maximum)).distance(points))
    tree = cKDTree(points[:, :2])
    for outline in obstacles:
        middle = outline[:, :2].mean(0)
        for i in tree.query_ball_point(middle, float(np.linalg.norm(outline[:, :2]-middle, axis=1).max())):
            if abs(points[i, 2]-outline[0, 2]) > 240:
                continue
            a, b = outline[:, :2], np.roll(outline[:, :2], -1, axis=0)
            turn = (b[:, 0]-a[:, 0])*(points[i, 1]-a[:, 1])-(b[:, 1]-a[:, 1])*(points[i, 0]-a[:, 0])
            if np.all(turn >= 0) or np.all(turn <= 0):
                room[i] = 0
    return room


def surface_samples(ground, triangles, collision, low, high, spacing=32):
    """the navmesh samples between low and high, each at its floor, at the height a body stands on it and whether that is a
    slab, and the recognised road surface samples: the road pieces' own and the navmesh painted as road"""
    chunks = []
    for mesh in ground['meshes'].values():
        t = mesh['triangles']
        t = t[np.all((t[:, :, :2].max(1) >= low) & (t[:, :, :2].min(1) <= high), axis=1)]
        if len(t):
            chunks.append(t)
    if not chunks:
        raise ValueError('no navigation or recognised road surfaces in this area')
    nav = deduplicate(raster(np.concatenate(chunks), spacing, .1), spacing)
    nav = nav[np.all((nav[:, :2] >= low) & (nav[:, :2] <= high), axis=1)]
    #a wheel stands on collision, the painted fringe of a dirt road piece reaches beyond it over bare ground
    support = Support(ground, collision)
    floor = support.height(nav)
    nav = nav[np.isfinite(floor)]
    floor = floor[np.isfinite(floor)]
    points = nav.copy()
    points[:, 2] = floor
    #road distance is measured at navmesh height: decoded terrain sits well below the slabs and
    #would read every slab-top sample as off-road
    corrected, slab = Support(ground, collision, nav).surface(nav)
    slab &= np.isfinite(corrected)
    standing = nav.copy()
    standing[:, 2] = np.where(np.isfinite(corrected), corrected, floor)
    road = deduplicate(raster(triangles, spacing), spacing)
    paint = road_paint(ground, points[:, :2])
    road = np.concatenate((road, standing[paint >= .5]))
    return nav, points, standing, slab, road


def generate(ground, triangles, collision, start, end, margin=12000, spacing=32, room_min=128, step=None, areas=None,
             centring=0, kerb=0, statics=None, obstacles=None, reach=kRoadReach, static_room=kStaticRoom):
    """room_min and step are the vehicle's clearance from the navmesh edge and the kerb its wheels climb. areas, as
    ((x, y, radius), (x, y, radius)), lets a corridor end anywhere inside each end's town limits when walls inside them
    cut the way to the point itself. centring, when set, is the depth inside the road surface from which a link costs
    only its length, twice that at the surface edge or off it, so the course keeps to the middle of its surface. kerb is the road length a link
    steeper than any climb, a kerb step, costs on top of its own. statics, from road_network.statics placed_statics, marks
    the navmesh boundary edges a placed static cut. obstacles, from road_network.statics footprints, are the placed
    statics standing on the navmesh and the walls of the rest over the height each sample stands at, no course passes
    within static_room of one and the room beside one is measured to it.
    reach is how far from a recognised road surface the course may run, a place no road leads to is reached over open navmesh"""
    step = kBicycleStep if step is None else step
    low, high = np.minimum(start, end)[:2]-margin, np.maximum(start, end)[:2]+margin
    #road surfaces beyond the pair's margin cannot carry this corridor; a whole-world set is pruned once
    if len(triangles):
        triangles = triangles[np.all((triangles[:, :, :2].max(1) >= low) & (triangles[:, :, :2].min(1) <= high), axis=1)]
    if len(collision):
        collision = collision[np.all((collision[:, :, :2].max(1) >= low) & (collision[:, :, :2].min(1) <= high), axis=1)]
    if not len(triangles):
        raise ValueError('no navigation or recognised road surfaces in this area')
    nav, points, standing, slab, road = surface_samples(ground, triangles, collision, low, high, spacing)
    standing[:, 2] = stand_on(standing, getattr(obstacles, 'floors', None))
    road_tree = cKDTree(road)
    distance = road_tree.query(standing)[0]
    edges, evidence = boundaries(ground, low-512, high+512)
    cut = cut_edges(edges, statics)
    clearance = Clearance(edges)
    room = clearance.distance(nav)
    solid = obstructed(nav, obstacles, stand=standing[:, 2])
    keep = (distance <= reach) & (room >= room_min) & (solid >= static_room)
    room = np.minimum(room, solid)
    every, every_room, every_distance = points.copy(), room.copy(), distance.copy()
    #how far inside the road surface a sample stands, from the nearest navigable sample off it
    off = every[every_distance > 24, :2]
    depth = cKDTree(off).query(every[:, :2])[0] if len(off) else np.full(len(every), np.inf)
    points, nav, distance, room, standing, slab, depth = (points[keep], nav[keep], distance[keep], room[keep], standing[keep],
                                                        slab[keep], depth[keep])
    points, unique = np.unique(points, axis=0, return_index=True)
    nav, distance, room, standing, slab, depth = nav[unique], distance[unique], room[unique], standing[unique], slab[unique], depth[unique]
    print(f'corridor: {len(points)} supported samples, {len(edges)} boundary edges', flush=True)
    #decoded terrain only admits samples; neighbours link at the navmesh and slab heights the engine stands on
    points[:, 2] = standing[:, 2]
    graph, labels, _ = connect(points, spacing, step, slab)
    stops = None
    tree = cKDTree(points)
    candidates = [tree.query(np.asarray(h), k=min(16, len(points)))[1] for h in (start, end)]
    for a in np.atleast_1d(candidates[0]):
        for b in np.atleast_1d(candidates[1]):
            if labels[a] == labels[b]:
                stops = (int(a), int(b))
                break
        if stops:
            break
    if not stops and areas:
        stops = within(points, labels, start, end, areas)
    if not stops:
        raise ValueError('no continuous road corridor: ' + split(points, labels, keep, every, every_room, every_distance, start, end, room_min, reach))
    rows = np.repeat(np.arange(len(points)), np.diff(graph.indptr))
    #a recognised road surface is the course wherever one exists; ground beside it only bridges gaps
    #open ground costs what the far side of the road's own reach does however far the road is
    offroad = np.minimum(np.maximum(0, distance-24), kRoadReach)
    rise = np.abs(points[rows, 2]-points[graph.indices, 2])/np.maximum(np.linalg.norm(points[rows, :2]-points[graph.indices, :2], axis=1), 1)
    graph.data *= 1+((offroad[rows]+offroad[graph.indices])/48)**2+256/np.minimum(room[rows], room[graph.indices])+(rise/kGradeCost)**2
    if centring:
        graph.data *= 2-np.minimum(np.minimum(depth[rows], depth[graph.indices]), centring)/centring
    graph.data += kerb*(rise > kClimbGrade)
    _, previous = dijkstra(graph, indices=int(stops[0]), return_predecessors=True)
    ids = [int(stops[1])]
    while ids[-1] != stops[0]:
        ids.append(int(previous[ids[-1]]))
    route = points[ids[::-1]]
    return dict(points=points, nav=nav, road=road, route=route, boundaries=edges, cut=cut,
                distance=distance, room=room, evidence=evidence)


def smooth(result, spacing=32):
    points, raw = result['points'], result['route']
    tree, trail = cKDTree(points), cKDTree(raw)
    onroad = result['distance'] <= 24
    raw_onroad = onroad[tree.query(raw)[1]]

    def samples(a, b):
        return a+(b-a)*np.linspace(0, 1, max(2, int(np.ceil(np.linalg.norm(b[:2]-a[:2])/16))+1))[:, None]

    def clear(a, b):
        line = samples(a, b)
        distance, nearest = tree.query(line)
        trail_distance, trail_nearest = trail.query(line)
        #a chord may shortcut a bend on the shoulder only where the raw course was off the road too
        return (distance.max() <= spacing*.76 and
                np.abs(line[:, 2]-points[nearest, 2]).max() <= 24 and
                trail_distance.max() <= 56 and
                bool(np.all(onroad[nearest] | ~raw_onroad[trail_nearest])))

    selected = [raw[0]]
    i = 0
    while i < len(raw)-1:
        end = min(len(raw)-1, i+16)
        while end > i+1 and (np.linalg.norm(raw[end, :2]-raw[i, :2]) > 400 or not clear(raw[i], raw[end])):
            end -= 1
        selected.append(raw[end])
        i = end
    selected = np.asarray(selected)
    rounded = [selected[0]]
    for i in range(1, len(selected)-1):
        a, b, c = selected[i-1:i+2]
        length1, length2 = np.linalg.norm(b-a), np.linalg.norm(c-b)
        radius = min(80, length1*.25, length2*.25)
        before, after = b+(a-b)*radius/length1, b+(c-b)*radius/length2
        arc = np.array([(1-t)**2*before+2*(1-t)*t*b+t*t*after for t in np.linspace(0, 1, 5)])
        chain = np.vstack((rounded[-1], arc, c))
        if all(clear(x, y) for x, y in zip(chain[:-1], chain[1:])):
            rounded.extend(arc)
        else:
            rounded.append(b)
    rounded.append(selected[-1])
    route = [rounded[0]]
    for i, point in enumerate(rounded[1:], 1):
        #close points merge only in a way that keeps every segment inside the corridor rules
        if np.linalg.norm(point[:2]-route[-1][:2]) < 12 and i < len(rounded)-1:
            following = rounded[i+1]
            if clear(route[-1], following):
                continue
            if len(route) > 1 and clear(route[-2], point) and clear(point, following):
                route[-1] = point
                continue
            middle = (route[-1]+point)/2
            if len(route) > 1 and clear(route[-2], middle) and clear(middle, following):
                route[-1] = middle
                continue
        route.append(point)
    if np.linalg.norm(route[-1][:2]-route[-2][:2]) < 10 and len(route) > 2 and clear(route[-3], route[-1]):
        route.pop(-2)
    route = np.asarray(route)
    widths = np.full(len(route), 180.)
    passing = np.ones(len(route), dtype=bool)
    for i, (a, b) in enumerate(zip(route[:-1], route[1:])):
        if not clear(a, b):
            raise ValueError(f'smoothing left the supported corridor at segment {i}')
        _, nearest = tree.query(samples(a, b))
        room = float(np.min(result['room'][nearest])-32)
        widths[i:i+2] = np.minimum(widths[i:i+2], room)
        passing[i:i+2] &= bool(room >= 160 and result['distance'][nearest].max() <= 64)
    length = np.linalg.norm(np.diff(route[:, :2], axis=0), axis=1)
    if length.min() < 10 or length.max() > 500 or widths.min() < 40 or len(route) > 4096:
        raise ValueError(f'generated route does not fit the journey controller: {len(route)} points, '
                         f'legs {length.min():.1f}..{length.max():.1f} at {int(length.argmin())}/{int(length.argmax())}, '
                         f'width {widths.min():.0f} at {int(widths.argmin())} {route[int(widths.argmin())]}')
    return route, widths, passing
