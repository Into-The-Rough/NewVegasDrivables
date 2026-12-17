#!/usr/bin/env python3
"""Refit authored glass panes to the measured aperture of their own body shell.

Each island of a pane is refitted on its own. An orthographic depth map of the
frame shapes along the island's normal finds the opening, a swept surface with a
local dent correction through the frame lip around it sets the pane depth, and
the outline follows the opening plus a margin that runs on only where the frame
has an inner face to hide it. Alpha-tested broken-glass fringe on the body counts
as opening.
"""
import argparse
import io
import json
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage
from scipy.interpolate import BSpline
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components
from contourpy import contour_generator
from shapely import constrained_delaunay_triangles
from shapely.geometry import Polygon, box
from pyffi.formats.nif import NifFormat as N

from build_vehicle_onebody import load
from bsa_archive import BSAReader
from make_esp import write_atomic

ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT/'mod/meshes/drivables'
DATA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')

PIXEL = .25
INSET = .5
KNOT = 6.
BEND = 4.
DENT = 4.
CLEARANCE = .1
MARGIN = 1.25
INNER = 6.
OPEN_DEPTH = 3.
REACH = 3.
SPACING = 12.
TOLERANCE = (.2, .3, .4, .5, .6)
OUTLINE_POINTS = 80
PAD = 30.
ATTACHMENT = 40.

CAB = ('Body_CabBed_Body', 'Body_CabBed_DoorFL', 'Body_CabBed_DoorFR')

#pane -> {model carrying it: shapes that form its window frame}
PANES = {
    'PatrolCarGlass': {'patrol_car/patrol_car_onebody.nif': ('PatrolCarBody', 'PatrolBonnetPanel')},
    'DeathCarGlass': {'death_car/death_car_onebody.nif': (
        'DeathCarBody_Body', 'DeathCarTrim_Body', 'DeathCarChrome_Body', 'DeathCarBody_DoorFL', 'DeathCarBody_DoorFR',
        'DeathCarBonnetPanel')},
    'OldRustyGlass': {'old_rusty_car/old_rusty_car_onebody.nif': (
        'OldRustyCarBody', 'OldRustyCarDetail', 'OldRustyCarBody_DoorFL', 'OldRustyCarBody_DoorFR', 'OldRustyBonnetPanel')},
    'FlatbedGlass': {
        'truck_flatbed/truck_flatbed_onebody.nif': CAB+('TruckBonnetPanel',),
        'truck_army/truck_army_onebody.nif': CAB+('TruckArmyBonnetPanel',),
        'truck_fire/truck_fire_onebody.nif': CAB+('TruckFireBonnetPanel',)},
}


def named(root, name):
    return next((s for s in root.tree() if isinstance(s, N.NiAVObject) and s.name == name.encode()), None)


def transform(shape, root):
    return np.array(shape.get_transform(root).as_list()).T


def triangles(shape, root):
    m = transform(shape, root)
    v = np.array([p.as_list() for p in shape.data.vertices])@m[:3, :3].T+m[:3, 3]
    return v[np.array(shape.data.get_triangles())]


class Textures:
    def __init__(self):
        self.archives = None
        self.cache = {}

    def alpha(self, path):
        key = path.lower().replace('/', '\\')
        if key in self.cache:
            return self.cache[key]
        raw = None
        for folder in (ROOT/'mod', DATA):
            candidate = folder/key.replace('\\', '/')
            if candidate.is_file():
                raw = candidate.read_bytes()
                break
        if raw is None:
            if self.archives is None:
                self.archives = [BSAReader(str(DATA/n)) for n in ('Fallout - Textures.bsa', 'Fallout - Textures2.bsa')]
            raw = next((a.extract(key) for a in self.archives if a.has_file(key)), None)
        self.cache[key] = None if raw is None else np.array(Image.open(io.BytesIO(raw)).convert('RGBA'))[:, :, 3]
        return self.cache[key]


def fringe(shape, textures):
    #triangles whose texture holds alpha-tested holes are broken-glass remnants, not frame
    count = shape.data.num_triangles
    alpha = next((p for p in shape.properties if isinstance(p, N.NiAlphaProperty)), None)
    shader = next((p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty)), None)
    if not alpha or not alpha.flags & 0x200 or not shader or not shape.data.num_uv_sets:
        return np.zeros(count, bool)
    image = textures.alpha(shader.texture_set.textures[0].decode())
    if image is None:
        raise FileNotFoundError(shader.texture_set.textures[0])
    uv = np.array([(p.u, p.v) for p in shape.data.uv_sets[0]])[np.array(shape.data.get_triangles())]
    h, w = image.shape
    result = np.zeros(count, bool)
    for i in range(6):
        for j in range(6-i):
            b1, b2 = (i+.5)/6.5, (j+.5)/6.5
            p = uv[:, 0]*(1-b1-b2)+uv[:, 1]*b1+uv[:, 2]*b2
            x = np.clip((p[:, 0] % 1)*w, 0, w-1).astype(int)
            y = np.clip((p[:, 1] % 1)*h, 0, h-1).astype(int)
            result |= image[y, x] < alpha.threshold
    return result


def frame_triangles(root, names, textures):
    parents = {id(c): n for n in root.tree() if isinstance(n, N.NiNode) for c in n.children if c}
    result = []
    for name in names:
        shape = named(root, name)
        assert shape is not None and not shape.skin_instance, name
        node = shape
        while node:
            assert not node.flags & 1, f'{name} is hidden'
            node = parents.get(id(node))
        tris = triangles(shape, root)
        result.append(tris[~fringe(shape, textures) & ~loose(tris)])
    return np.concatenate(result)


def loose(tris):
    #small separate parts such as wiper arms sit on the frame without forming it
    weld, index = np.unique(np.round(tris.reshape(-1, 3), 2), axis=0, return_inverse=True)
    index = index.reshape(-1, 3)
    edges = np.concatenate([index[:, :2], index[:, 1:]])
    graph = coo_matrix((np.ones(len(edges)), (edges[:, 0], edges[:, 1])), shape=(len(weld), len(weld)))
    labels = connected_components(graph, directed=False)[1][index[:, 0]]
    result = np.zeros(len(tris), bool)
    for label in np.unique(labels):
        part = tris[labels == label].reshape(-1, 3)
        result[labels == label] = np.linalg.norm(np.ptp(part, axis=0)) < ATTACHMENT
    return result


def islands(points, faces):
    label = np.arange(len(points))

    def find(i):
        while label[i] != i:
            label[i] = label[label[i]]
            i = label[i]
        return i
    for a, b, c in faces:
        for x, y in ((a, b), (b, c)):
            label[find(x)] = find(y)
    roots = np.array([find(i) for i in range(len(points))])
    return [faces[roots[faces[:, 0]] == r] for r in np.unique(roots[faces[:, 0]])]


class Frame:
    def __init__(self, centre, normal):
        self.c = np.asarray(centre, float)
        self.n = normal/np.linalg.norm(normal)
        up = np.array((0., 0., 1.)) if abs(self.n[2]) < .95 else np.array((1., 0., 0.))
        self.u = np.cross(up, self.n)
        self.u /= np.linalg.norm(self.u)
        self.v = np.cross(self.n, self.u)

    def local(self, p):
        d = np.asarray(p)-self.c
        return np.stack([d@self.u, d@self.v, d@self.n], -1)

    def world(self, s, t, h):
        return self.c+np.multiply.outer(s, self.u)+np.multiply.outer(t, self.v)+np.multiply.outer(h, self.n)


class Grid:
    def __init__(self, lo, hi):
        self.lo = np.floor(np.asarray(lo)/PIXEL)*PIXEL
        self.shape = tuple((np.ceil((np.asarray(hi)-self.lo)/PIXEL)+1).astype(int)[::-1])
        rows, cols = np.indices(self.shape)
        self.s = self.lo[0]+cols*PIXEL
        self.t = self.lo[1]+rows*PIXEL

    def cover(self, tri):
        #pixel window, coverage mask and interpolated h of one triangle in (s, t, h)
        p = (tri[:, :2]-self.lo)/PIXEL
        c0, r0 = np.maximum(np.floor(p.min(0)).astype(int), 0)
        c1, r1 = np.minimum(np.ceil(p.max(0)).astype(int), np.array(self.shape[::-1])-1)
        (x0, y0), (x1, y1), (x2, y2) = p
        area = (x1-x0)*(y2-y0)-(x2-x0)*(y1-y0)
        if c0 > c1 or r0 > r1 or abs(area) < 1e-9:
            return None
        ys, xs = np.mgrid[r0:r1+1, c0:c1+1]
        w1 = ((xs-x0)*(y2-y0)-(x2-x0)*(ys-y0))/area
        w2 = ((x1-x0)*(ys-y0)-(xs-x0)*(y1-y0))/area
        w0 = 1-w1-w2
        inside = (w0 >= -1e-6) & (w1 >= -1e-6) & (w2 >= -1e-6)
        return (slice(r0, r1+1), slice(c0, c1+1)), inside, w0*tri[0, 2]+w1*tri[1, 2]+w2*tri[2, 2]

    def depth(self, tris, below=None):
        #largest h along each pixel's ray, only hits under `below` when given
        out = np.full(self.shape, -np.inf)
        for tri in tris:
            covered = self.cover(tri)
            if covered is None:
                continue
            (rows, cols), inside, h = covered
            r0, r1, c0, c1 = rows.start, rows.stop-1, cols.start, cols.stop-1
            if below is not None:
                inside &= h < below[r0:r1+1, c0:c1+1]-.05
            block = out[r0:r1+1, c0:c1+1]
            np.maximum(block, np.where(inside, h, -np.inf), out=block)
        return out


def evaluate(f, points):
    #the dent correction is points x ring samples, keep the blocks small
    return np.concatenate([f(points[k:k+4096]) for k in range(0, len(points), 4096)])


def enclosed(mask, seed):
    labels, _ = ndimage.label(mask)
    if not mask[seed]:
        rows, cols = np.nonzero(mask)
        k = np.argmin((rows-seed[0])**2+(cols-seed[1])**2)
        seed = rows[k], cols[k]
    region = labels == labels[seed]
    if region[0].any() or region[-1].any() or region[:, 0].any() or region[:, -1].any():
        return None
    return ndimage.binary_fill_holes(region)


def component(mask, seed):
    region = enclosed(mask, seed)
    assert region is not None, 'aperture is not closed by the frame'
    return region


def first_opening(top, seed):
    #shallowest depth behind the old pane at which the frame closes the opening
    for depth in OPEN_DEPTH*np.arange(1, 9):
        region = enclosed(top < -depth, seed)
        if region is not None:
            return np.full(top.shape, -depth), region
    raise AssertionError('aperture is not closed by the frame')


class Swept:
    #glass is a line swept across the car: straight along t, smooth along s, one shared bow
    def __init__(self, pts, h):
        lo, hi = pts[:, 0].min(), pts[:, 0].max()
        inner = np.linspace(lo, hi, max(2, int(np.ceil((hi-lo)/KNOT))+1))
        self.knots = np.concatenate([[lo]*3, inner, [hi]*3])
        self.range = lo, hi
        a = self.design(pts)
        count = len(self.knots)-4
        bend = np.diff(np.eye(count), 2, axis=0)
        penalty = np.zeros((2*(len(bend)), a.shape[1]))
        penalty[:len(bend), :count] = bend
        penalty[len(bend):, count:2*count] = bend*np.std(pts[:, 1])
        self.coef = np.linalg.lstsq(np.vstack([a, BEND*penalty]), np.concatenate([h, np.zeros(len(penalty))]), rcond=None)[0]

    def design(self, pts):
        s = np.clip(pts[:, 0], *self.range)
        basis = BSpline.design_matrix(s, self.knots, 3).toarray()
        t = pts[:, 1:2]
        return np.hstack([basis, basis*t, t**2])

    def __call__(self, pts):
        return self.design(np.asarray(pts, float))@self.coef


class Surface:
    #swept base plus a local correction for dents and twist at the frame, fading out within a few DENT
    def __init__(self, pts, h):
        self.base = Swept(pts, h)
        step = max(1, len(h)//1000)
        self.pts, self.residual = pts[::step], (h-self.base(pts))[::step]

    def __call__(self, pts):
        pts = np.asarray(pts, float)
        weight = np.exp(-np.sum((pts[:, None]-self.pts[None])**2, axis=2)/DENT**2)
        return self.base(pts)+weight@self.residual/(weight.sum(1)+1)


def fit_surface(grid, region, top, floor):
    #surface through the frame lip that rings the opening
    ring = ndimage.binary_dilation(region, iterations=3) & ~region & (top > floor)
    pts = np.stack([grid.s[ring], grid.t[ring]], 1)
    h = top[ring]
    keep = np.ones(len(h), bool)
    for _ in range(3):
        f = Surface(pts[keep], h[keep])
        residual = h-f(pts)
        keep = np.abs(residual) < max(1.5, 2.5*np.std(residual[keep]))
    return f, pts, residual, keep


def carried(grid, local):
    #last pass's surface depth on this grid, spread outward from the nearest known pixel
    depth = np.full(grid.shape, np.nan)
    col = np.round((local[:, 0]-grid.lo[0])/PIXEL).astype(int)
    row = np.round((local[:, 1]-grid.lo[1])/PIXEL).astype(int)
    ok = (col >= 0) & (row >= 0) & (col < grid.shape[1]) & (row < grid.shape[0])
    depth[row[ok], col[ok]] = local[ok, 2]
    known = np.isfinite(depth)
    index = ndimage.distance_transform_edt(~known, return_distances=False, return_indices=True)
    return depth[tuple(index)], ndimage.binary_fill_holes(ndimage.binary_closing(known, iterations=2))


def measure(island, frame_tris):
    pts = island.reshape(-1, 3)
    centre = pts.mean(0)
    normal = np.linalg.svd(pts-centre, full_matrices=False)[2][2]
    if normal@(centre-frame_tris.reshape(-1, 3).mean(0)) < 0:
        normal = -normal
    frame = Frame(centre, normal)
    surface = None
    for _ in range(3):
        if surface is not None:
            centre = surface.mean(0)
            normal = np.linalg.svd(surface-centre, full_matrices=False)[2][2]
            frame = Frame(centre, normal if normal@frame.n > 0 else -normal)
        local = frame.local(frame_tris)
        old = frame.local(island)
        lo = old[:, :, :2].reshape(-1, 2).min(0)-PAD
        hi = old[:, :, :2].reshape(-1, 2).max(0)+PAD
        near = np.all((local[:, :, 0] > lo[0]-5) & (local[:, :, 0] < hi[0]+5)
                      & (local[:, :, 1] > lo[1]-5) & (local[:, :, 1] < hi[1]+5), 1)
        grid = Grid(lo, hi)
        top = grid.depth(local[near])
        seed = tuple(np.round((np.zeros(2)-grid.lo)/PIXEL).astype(int)[::-1])
        #the first pass finds the opening below the old pane, later passes carry the last fit over
        if surface is None:
            floor, region = first_opening(top, seed)
        else:
            reference, region = carried(grid, frame.local(surface))
            floor = reference-OPEN_DEPTH
        allowed = ndimage.binary_dilation(region, iterations=int(REACH/PIXEL))
        region = component((top < floor) & allowed, seed)
        for _ in range(2):
            f, ring_pts, residual, keep = fit_surface(grid, region, top, floor)
            pane = evaluate(f, np.stack([grid.s.ravel(), grid.t.ravel()], 1)).reshape(grid.shape)-INSET
            region = component((top < pane-OPEN_DEPTH) & allowed, seed)
        inside = np.stack([grid.s[region], grid.t[region]], 1)
        surface = frame.world(inside[:, 0], inside[:, 1], evaluate(f, inside)-INSET)
    inner = grid.depth(local[near], below=pane)
    hidden = (top > pane) & (inner > pane-INNER)
    grown = region.copy()
    for _ in range(int(round(MARGIN/PIXEL))):
        grown |= ndimage.binary_dilation(grown) & hidden
    return dict(frame=frame, grid=grid, top=top, pane=pane, region=region, grown=grown, surface=f,
                ring=dict(points=int(keep.sum()), rejected=int((~keep).sum()),
                          rms=float(np.sqrt(np.mean(residual[keep]**2))), max=float(np.abs(residual[keep]).max())),
                local=local[near])


def contour(grid, mask):
    field = ndimage.gaussian_filter(np.pad(mask, 2).astype(float), 1.)
    ring = max(contour_generator(z=field).lines(.5), key=len)
    return Polygon(grid.lo+(ring-2)*PIXEL).buffer(0)


def outline(m):
    cover = contour(m['grid'], m['grown'])
    for tolerance in TOLERANCE:
        poly = cover.simplify(tolerance, preserve_topology=True)
        if len(poly.exterior.coords) <= OUTLINE_POINTS:
            break
    return poly, contour(m['grid'], m['region']), cover


def mesh(poly):
    #clip a square lattice by the outline and triangulate each piece, shared cuts keep it watertight
    x0, y0, x1, y1 = poly.bounds
    points, index, faces = [], {}, []

    def vertex(p):
        key = (round(p[0], 5), round(p[1], 5))
        if key not in index:
            index[key] = len(points)
            points.append(key)
        return index[key]
    for x in np.arange(x0, x1, SPACING):
        for y in np.arange(y0, y1, SPACING):
            piece = poly.intersection(box(x, y, x+SPACING, y+SPACING))
            for part in getattr(piece, 'geoms', [piece]):
                if not isinstance(part, Polygon) or part.area < 1e-6:
                    continue
                for tri in constrained_delaunay_triangles(part).geoms:
                    if tri.area < 1e-6:
                        continue
                    ring = tri.exterior.coords[:3] if tri.exterior.is_ccw else tri.exterior.coords[::-1][:3]
                    faces.append(tuple(vertex(p) for p in ring))
    points = np.array(points)
    covered = sum(Polygon(points[list(f)]).area for f in faces)
    assert abs(covered-poly.area) < 1e-3*poly.area, 'triangulation does not cover the outline'
    return points, np.array(faces)


def settle(m, st, faces, h):
    #flat triangles cut the curved fit, so sink vertices until the run-on stays behind the frame
    grid = m['grid']
    limit = np.where(m['region'] | np.isinf(m['top']), np.inf, m['top']-CLEARANCE)
    for _ in range(20):
        sink = np.zeros(len(h))
        for face in faces:
            covered = grid.cover(np.column_stack([st[face], h[face]]))
            if covered is None:
                continue
            window, inside, depth = covered
            excess = np.max(np.where(inside, depth-limit[window], -np.inf))
            if excess > 0:
                sink[face] = np.maximum(sink[face], excess+.02)
        if not sink.any():
            break
        h = h-sink
    return h


def build(m):
    poly, opening, cover = outline(m)
    st, faces = mesh(poly)
    f = m['surface']
    h = settle(m, st, faces, f(st)-INSET)
    e = .05
    hs = (f(st+(e, 0))-f(st-(e, 0)))/(2*e)
    ht = (f(st+(0, e))-f(st-(0, e)))/(2*e)
    frame = m['frame']
    points = frame.world(st[:, 0], st[:, 1], h)
    normals = frame.n-hs[:, None]*frame.u-ht[:, None]*frame.v
    normals /= np.linalg.norm(normals, axis=1)[:, None]
    size = max(np.ptp(st[:, 0]), np.ptp(st[:, 1]))
    uv = np.stack([(st[:, 0]-st[:, 0].min())/size, (st[:, 1].max()-st[:, 1])/size], 1)
    return points, normals, uv, faces, (poly, opening, cover)


def write_shape(shape, root, parts):
    inverse = np.linalg.inv(transform(shape, root))
    points = np.concatenate([p for p, _, _, _ in parts])@inverse[:3, :3].T+inverse[:3, 3]
    normals = np.concatenate([n for _, n, _, _ in parts])@inverse[:3, :3].T
    normals /= np.linalg.norm(normals, axis=1)[:, None]
    uv = np.concatenate([u for _, _, u, _ in parts])
    faces, base = [], 0
    for p, _, _, f in parts:
        faces.extend((f+base).tolist())
        base += len(p)
    data = shape.data
    tangents = bool(data.extra_vectors_flags & 16)
    data.num_vertices = len(points)
    data.vertices.update_size()
    for v, p in zip(data.vertices, points):
        v.x, v.y, v.z = map(float, p)
    data.normals.update_size()
    for v, p in zip(data.normals, normals):
        v.x, v.y, v.z = map(float, p)
    data.uv_sets.update_size()
    for v, p in zip(data.uv_sets[0], uv):
        v.u, v.v = map(float, p)
    data.set_triangles([tuple(map(int, f)) for f in faces])
    data.update_center_radius()
    if tangents:
        shape.update_tangent_space()


def ray_hit(origins, targets, tris):
    #true where the segment origin->target crosses a triangle
    a = tris[:, 0]
    e1, e2 = tris[:, 1]-a, tris[:, 2]-a
    result = np.zeros(len(origins), bool)
    for k in range(0, len(origins), 32):
        o, t = origins[k:k+32], targets[k:k+32]
        d = t-o
        p = np.cross(d[:, None], e2[None])
        det = np.einsum('tj,rtj->rt', e1, p)
        ok = np.abs(det) > 1e-9
        inv = np.where(ok, 1/np.where(ok, det, 1), 0)
        s = o[:, None]-a[None]
        u = np.einsum('rtj,rtj->rt', s, p)*inv
        q = np.cross(s, e1[None])
        v = np.einsum('rj,rtj->rt', d, q)*inv
        w = np.einsum('rtj,tj->rt', q, e2)*inv
        result[k:k+32] = (ok & (u >= 0) & (v >= 0) & (u+v <= 1) & (w > 1e-4) & (w < 1-1e-4)).any(1)
    return result


def rim(tris, step=.25):
    #points along the pane's open edges, nudged a hair inside
    keys = np.round(tris, 4)
    count = {}
    for tri in keys:
        for i in range(3):
            edge = tuple(sorted((tuple(tri[i]), tuple(tri[(i+1) % 3]))))
            count[edge] = count.get(edge, 0)+1
    out = []
    for tri in tris:
        centre = tri.mean(0)
        for i in range(3):
            a, b = tri[i], tri[(i+1) % 3]
            if count[tuple(sorted((tuple(np.round(a, 4)), tuple(np.round(b, 4)))))] != 1:
                continue
            k = max(1, int(np.ceil(np.linalg.norm(b-a)/step)))
            for j in range(k):
                p = a+(b-a)*j/k
                out.append(p+(centre-p)/np.linalg.norm(centre-p)*.05)
    return np.array(out)


def score(m, pane_tris, frame_tris, cameras):
    """per camera: pane edge seen outside the opening, and share of the visible opening left without glass"""
    frame, grid, region = m['frame'], m['grid'], m['region']
    near = frame_tris[np.linalg.norm(frame_tris.mean(1)-frame.c, axis=1) < 150]
    distance = ndimage.distance_transform_edt(~region)*PIXEL
    edge = rim(pane_tris)
    st = frame.local(edge)
    col = np.clip(np.round((st[:, 0]-grid.lo[0])/PIXEL).astype(int), 0, grid.shape[1]-1)
    row = np.clip(np.round((st[:, 1]-grid.lo[1])/PIXEL).astype(int), 0, grid.shape[0]-1)
    beyond = distance[row, col]
    rows, cols = np.nonzero(region)
    pick = np.arange(len(rows))[::max(1, len(rows)//3000)]
    s, t = grid.s[rows[pick], cols[pick]], grid.t[rows[pick], cols[pick]]
    surface = evaluate(m['surface'], np.stack([s, t], 1))-INSET
    result = {}
    for name, eye in cameras.items():
        eye = np.asarray(eye, float)
        seen = ~ray_hit(edge+(eye-edge)*1e-3, np.broadcast_to(eye, edge.shape), near)
        poke = seen & (beyond > .3)
        #probe points sit well past the glass on the far side from the eye
        side = -1 if (eye-frame.c)@frame.n > 0 else 1
        probe = frame.world(s, t, surface+side*12)
        clear = ~ray_hit(probe, np.broadcast_to(eye, probe.shape), near)
        gap = clear & ~ray_hit(probe, np.broadcast_to(eye, probe.shape), pane_tris)
        result[name] = dict(edge_seen_outside_opening=round(float(poke.mean()), 4),
                            worst_edge_overrun=round(float(beyond[poke].max()), 2) if poke.any() else 0.,
                            uncovered_opening=round(float(gap.sum()/max(1, clear.sum())), 4))
    return result


def cameras(m, eye):
    c, n, u, v = m['frame'].c, m['frame'].n, m['frame'].u, m['frame'].v
    out = {'front34_left': c+190*n+150*u, 'front34_right': c+190*n-150*u, 'ahead': c+240*n, 'high': c+150*n+120*v}
    if eye is not None:
        out['driver'] = eye
        out['passenger'] = np.array((eye[0], -eye[1], eye[2]))
    return out


def refit(path, name, frame_names, eye=None, output=None):
    model = load(path)
    root = model.roots[0]
    shape = named(root, name)
    assert shape is not None and isinstance(shape, N.NiTriShape) and not shape.skin_instance, name
    frame_tris = frame_triangles(root, frame_names, Textures())
    faces = np.array(shape.data.get_triangles())
    mtx = transform(shape, root)
    world_points = np.array([p.as_list() for p in shape.data.vertices])@mtx[:3, :3].T+mtx[:3, 3]
    report = dict(model=str(path.relative_to(ROOT)), shape=name, before=dict(vertices=shape.data.num_vertices,
                  triangles=shape.data.num_triangles), islands=[])
    parts, new_tris = [], []
    for island_faces in islands(world_points, faces):
        island = world_points[island_faces]
        m = measure(island, frame_tris)
        p, nrm, uv, f, (poly, opening, cover) = build(m)
        parts.append((p, nrm, uv, f))
        tris = p[f]
        new_tris.append(tris)
        cams = cameras(m, eye)
        lip = m['top'][ndimage.binary_dilation(m['region'], iterations=3) & ~m['region']]
        old_local = m['frame'].local(island)
        report['islands'].append(dict(
            centre=np.round(m['frame'].c, 2).tolist(), normal=np.round(m['frame'].n, 3).tolist(),
            opening_area=float(opening.area), pane_area=float(poly.area), outline_points=len(poly.exterior.coords)-1,
            outline_uncovers_opening=float(opening.difference(poly).area),
            outline_beyond_hidden_margin=float(poly.difference(cover).area),
            margin_area=float((m['grown'] & ~m['region']).sum()*PIXEL**2), ring_fit=m['ring'],
            old_depth_vs_lip=float(np.median(old_local[:, :, 2])-np.median(lip[np.isfinite(lip)])),
            vertices=len(p), triangles=len(f),
            old=score(m, island, frame_tris, cams), new=score(m, tris, frame_tris, cams)))
    report['after'] = dict(vertices=sum(len(p) for p, *_ in parts), triangles=sum(len(f) for *_, f in parts))
    if output:
        write_shape(shape, root, parts)
        stream = io.BytesIO()
        model.write(stream)
        write_atomic(output, stream.getvalue())
    return report, np.concatenate(new_tris)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('panes', nargs='*', default=sorted(PANES))
    parser.add_argument('--install', action='store_true', help='rewrite the shipped models in place')
    parser.add_argument('--output', type=Path, help='write refitted models under this folder instead')
    parser.add_argument('--report', type=Path)
    parser.add_argument('--eye', action='append', default=[], help='pane=x,y,z driver eye for the inside checks')
    args = parser.parse_args()
    eyes = {k: np.array([float(v) for v in xyz.split(',')]) for k, xyz in (e.split('=') for e in args.eye)}
    reports = []
    for name in args.panes:
        for model, frame_names in PANES[name].items():
            target = MESHES/model if args.install else args.output/model if args.output else None
            report, _ = refit(MESHES/model, name, frame_names, eyes.get(name), target)
            reports.append(report)
            print(json.dumps(report))
    if args.report:
        args.report.write_text(json.dumps(reports, indent=1)+'\n')


if __name__ == '__main__':
    main()
