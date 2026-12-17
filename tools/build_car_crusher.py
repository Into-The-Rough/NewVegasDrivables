#!/usr/bin/env python3
"""Builds the Gibson scrapyard car crusher: the press frame with its bed, the travelling head and
the crushed car left on the bed. Textures and the flattened car come from vanilla meshes."""
import io
import struct
import sys
from collections import namedtuple
from pathlib import Path

import numpy as np
from PIL import Image
from pyffi.formats.nif import NifFormat as N

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsa_archive import BSAReader
from build_alien_craft import own_property
from build_phys_proxy import convex_shape
from build_vehicle_onebody import set_bound

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'mod/meshes/drivables/crusher'
MESHES = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa')
#the press's local +y runs along the bed, a car drives in from -y
BED_HALF = (200.0, 300.0)
BED_TOP = 6.0
HEAD_HALF = (190.0, 285.0)
TILE = 256.0
REST = 506.0
WALL = (200.0, 214.0, 300.0)
BARREL = (268.0, 200.0, 28.0)
TEXTURES = ROOT / 'mod/textures/drivables/crusher'
ARCHIVES = [Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data') / n
            for n in ('Fallout - Textures.bsa', 'Fallout - Textures2.bsa')]
STATIC_LAYER = 1
GLOW_DONOR = ROOT / 'mod/meshes/drivables/patrol_car/patrol_car_onebody.nif'
Material = namedtuple('Material', 'props tile')


def vanilla(path):
    data = N.Data()
    data.read(io.BytesIO(BSAReader(str(MESHES)).extract(path)))
    return data


def shapes(data):
    return [b for b in data.roots[0].tree() if isinstance(b, (N.NiTriShape, N.NiTriStrips))]


def textured(source, texture):
    shape = next(s for s in shapes(source) if any(isinstance(p, N.BSShaderPPLightingProperty)
                 and texture in p.texture_set.textures[0].lower() for p in s.properties))
    return [p for p in shape.properties]


def fade_node(name, bsx):
    root = N.BSFadeNode()
    root.name = name.encode()
    root.flags = 0xE
    if bsx is not None:
        flags = N.BSXFlags()
        flags.name = b'BSX'
        flags.integer_data = bsx
        root.add_extra_data(flags)
    return root


def emit(name, parent, vs, ns, uvs, tris, material):
    data = N.NiTriShapeData()
    data.num_vertices = len(vs)
    data.has_vertices = data.has_normals = True
    data.vertices.update_size()
    data.normals.update_size()
    data.num_uv_sets = 1
    data.has_uv = True
    data.uv_sets.update_size()
    for i, (p, n, uv) in enumerate(zip(vs, ns, uvs)):
        data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = map(float, p)
        data.normals[i].x, data.normals[i].y, data.normals[i].z = map(float, n)
        data.uv_sets[0][i].u, data.uv_sets[0][i].v = map(float, uv)
    data.num_triangles = len(tris)
    data.num_triangle_points = 3 * len(tris)
    data.has_triangles = True
    data.triangles.update_size()
    for t, values in zip(data.triangles, tris):
        t.v_1, t.v_2, t.v_3 = values
    set_bound(data)
    shape = N.NiTriShape()
    shape.name = name.encode()
    shape.flags = 0xE
    shape.data = data
    for prop in material.props:
        shape.add_property(own_property(prop))
    parent.add_child(shape)
    return shape


def mesh(name, parent, faces, material):
    vs, ns, uvs, tris = [], [], [], []
    for points in faces:
        points = np.asarray(points, dtype=float)
        normal = np.cross(points[1] - points[0], points[2] - points[0])
        normal /= np.linalg.norm(normal)
        u = (points[1] - points[0]) / np.linalg.norm(points[1] - points[0])
        v = np.cross(normal, u)
        start = len(vs)
        for p in points:
            vs.append(p)
            ns.append(normal)
            uvs.append((np.dot(p - points[0], u) / material.tile[0], np.dot(p - points[0], v) / material.tile[1]))
        tris.extend((start, start + i, start + i + 1) for i in range(1, len(points) - 1))
    return emit(name, parent, vs, ns, uvs, tris, material)


def tube(name, parent, centre, z0, z1, radius, material, patch=None, sides=16):
    """an upright cylinder with smooth sides, patch = (u0, v0, u1, v1) keeps it inside one clean part of an atlas"""
    return emit(name, parent, *tube_arrays(centre, z0, z1, radius, material.tile, patch, sides), material)


def tube_arrays(centre, z0, z1, radius, tile, patch, sides):
    def wave(t):
        t = t % 2.0
        return t if t <= 1.0 else 2.0 - t

    def uv(along, up):
        if patch is None:
            return along / tile[0], up / tile[1]
        return (patch[0] + (patch[2] - patch[0]) * wave(along / (np.pi * radius)),
                patch[1] + (patch[3] - patch[1]) * wave(up / 128.0))

    vs, ns, uvs, tris = [], [], [], []
    cx, cy = centre
    for i in range(sides + 1):
        angle = 2 * np.pi * i / sides
        nx, ny = np.cos(angle), np.sin(angle)
        for z in (z0, z1):
            vs.append((cx + radius * nx, cy + radius * ny, z))
            ns.append((nx, ny, 0.0))
            uvs.append(uv(radius * angle, z - z0))
    for i in range(sides):
        a = 2 * i
        tris.extend(((a, a + 2, a + 3), (a, a + 3, a + 1)))
    for z, normal in ((z1, 1.0), (z0, -1.0)):
        start = len(vs)
        vs.append((cx, cy, z))
        ns.append((0.0, 0.0, normal))
        uvs.append(uv(radius, radius))
        for i in range(sides):
            angle = 2 * np.pi * i / sides
            vs.append((cx + radius * np.cos(angle), cy + radius * np.sin(angle), z))
            ns.append((0.0, 0.0, normal))
            uvs.append(uv(radius * (1 + np.cos(angle)), radius * (1 + np.sin(angle))))
        for i in range(sides):
            a, b = start + 1 + i, start + 1 + (i + 1) % sides
            tris.append((start, a, b) if normal > 0 else (start, b, a))
    return vs, ns, uvs, tris


def glow(name, parent, centre, z0, z1, radius):
    """a hidden amber shell and halo over a beacon lens, on the patrol car's lamp glow chain"""
    donor = N.Data()
    with GLOW_DONOR.open('rb') as stream:
        donor.read(stream)
    lamp = next(b for b in donor.roots[0].tree() if isinstance(b, N.NiTriShape) and b.name == b'RearLampBrakeGlowL')
    amber = N.NiMaterialProperty()
    amber.name = b'crusher_beacon_glow'
    for channel in (amber.ambient_color, amber.diffuse_color, amber.specular_color):
        channel.r = channel.g = channel.b = 0.0
    amber.emissive_color.r, amber.emissive_color.g, amber.emissive_color.b = 1.0, 0.5, 0.04
    amber.emit_multi = 1.0
    amber.glossiness = 10.0
    amber.alpha = 1.0
    middle = (z0 + z1) / 2
    vs, ns, alphas, tris = [], [], [], []
    for grow, alpha in ((1.0, 1.0), (1.8, 0.3)):
        shell = tube_arrays((0.0, 0.0), (z0 - middle) * grow, (z1 - middle) * grow, radius * grow, (1.0, 1.0), None, 12)
        tris.extend(tuple(i + len(vs) for i in t) for t in shell[3])
        vs.extend(shell[0])
        ns.extend(shell[1])
        alphas.extend([alpha] * len(shell[0]))
    data = N.NiTriShapeData()
    data.num_vertices = len(vs)
    data.has_vertices = data.has_normals = data.has_vertex_colors = True
    data.vertices.update_size()
    data.normals.update_size()
    data.vertex_colors.update_size()
    data.num_uv_sets = 1
    data.has_uv = True
    data.uv_sets.update_size()
    for i, (p, n, alpha) in enumerate(zip(vs, ns, alphas)):
        data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = map(float, p)
        data.normals[i].x, data.normals[i].y, data.normals[i].z = map(float, n)
        colour = data.vertex_colors[i]
        colour.r = colour.g = colour.b = 1.0
        colour.a = alpha
        data.uv_sets[0][i].u = data.uv_sets[0][i].v = 0.5
    data.num_triangles = len(tris)
    data.num_triangle_points = 3 * len(tris)
    data.has_triangles = True
    data.triangles.update_size()
    for t, values in zip(data.triangles, tris):
        t.v_1, t.v_2, t.v_3 = values
    data.consistency_flags = 16384
    set_bound(data)
    shape = N.NiTriShape()
    shape.name = name.encode()
    shape.flags = 15
    shape.translation.x, shape.translation.y, shape.translation.z = centre[0], centre[1], middle
    shape.data = data
    for prop in lamp.properties:
        shape.add_property(amber if isinstance(prop, N.NiMaterialProperty) else prop)
    parent.add_child(shape)
    return shape


def prism(ring, z0, z1):
    """faces and corner points of an upright prism over a flat ring of points"""
    ring = [tuple(map(float, p)) for p in ring]
    area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(ring, ring[1:] + ring[:1]))
    if area < 0:
        ring = ring[::-1]
    low = [(x, y, z0) for x, y in ring]
    top = [(x, y, z1) for x, y in ring]
    faces = [top, low[::-1]]
    for i in range(len(ring)):
        j = (i + 1) % len(ring)
        faces.append([low[i], low[j], top[j], top[i]])
    return faces, np.array(low + top)


def box_faces(lo, hi):
    (x0, y0, z0), (x1, y1, z1) = lo, hi
    return [
        [(x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)],
        [(x0, y1, z0), (x1, y1, z0), (x1, y0, z0), (x0, y0, z0)],
        [(x0, y0, z0), (x1, y0, z0), (x1, y0, z1), (x0, y0, z1)],
        [(x1, y1, z0), (x0, y1, z0), (x0, y1, z1), (x1, y1, z1)],
        [(x0, y1, z0), (x0, y0, z0), (x0, y0, z1), (x0, y1, z1)],
        [(x1, y0, z0), (x1, y1, z0), (x1, y1, z1), (x1, y0, z1)],
    ]


def box_points(lo, hi):
    return np.array([[x, y, z] for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])])


def ramp(end):
    #the wedge a wheel climbs onto the bed, the closed end stands against Gibson's yard gate
    x, y, z = BED_HALF[0], BED_HALF[1] * end, BED_TOP
    far = y + 80 * end
    top = [(-x, y, z), (x, y, z), (x, far, -24), (-x, far, -24)]
    if end < 0:
        top = [top[1], top[0], top[3], top[2]]
    base = [(px, py, -40) for px, py, _ in top]
    faces = [top, base[::-1]]
    for a, b in ((0, 1), (1, 2), (2, 3), (3, 0)):
        faces.append([base[a], base[b], top[b], top[a]])
    return faces, np.array(top + base)


def fixed_collision(target, pieces):
    shape = N.bhkListShape()
    shape.material.material = 5
    for points in pieces:
        child, _, _ = convex_shape(np.asarray(points, dtype=float), 5)
        shape.add_shape(child)
    body = N.bhkRigidBodyT()
    body.shape = shape
    body.havok_col_filter.layer = STATIC_LAYER
    body.havok_col_filter_copy.layer = STATIC_LAYER
    body.motion_system = 7
    body.quality_type = 1
    body.mass = 0.0
    body.deactivator_type = 2
    body.solver_deactivation = 1
    body.friction = 0.8
    body.restitution = 0.2
    body.max_linear_velocity = 104.4
    body.max_angular_velocity = 31.57
    body.penetration_depth = 0.15
    collision = N.bhkCollisionObject()
    collision.flags = 41
    collision.target = target
    collision.body = body
    target.collision_object = collision


def save(data, root, name):
    data.roots = [root]
    with (OUT / name).open('wb') as stream:
        data.write(stream)


def texture(path):
    for archive in ARCHIVES:
        reader = BSAReader(str(archive))
        if path in reader.files:
            return Image.open(io.BytesIO(reader.extract(path))).convert('RGBA')
    raise FileNotFoundError(path)


def write_dds(path, image):
    """uncompressed a8r8g8b8 with a full mip chain, the layout the default loader takes without converting"""
    levels = []
    while True:
        r, g, b, a = image.split()
        levels.append(Image.merge('RGBA', (b, g, r, a)).tobytes())
        if image.size == (1, 1):
            break
        image = image.resize((max(1, image.width // 2), max(1, image.height // 2)), Image.BOX)
    size = int(np.sqrt(len(levels[0]) // 4))
    header = struct.pack('<4s7I44x', b'DDS ', 124, 0x2100F, size, size, size * 4, 0, len(levels))
    header += struct.pack('<8I', 32, 0x41, 0, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
    header += struct.pack('<5I', 0x401008, 0, 0, 0, 0)
    path.write_bytes(header + b''.join(levels))


def build_hazard():
    """warning stripes painted over the vanilla peeling paint, so the rust shows through both colours"""
    box = (0, 256, 256, 512)
    base = np.asarray(texture('textures\\dungeons\\industrial\\metalsupportbase01.dds').crop(box), dtype=float)
    rgb = base[..., :3]
    painted = (rgb[..., 0] - rgb[..., 2]) > 18
    light = rgb.mean(axis=2, keepdims=True) / 255.0 * 2.3
    yy, xx = np.mgrid[0:256, 0:256]
    dark = ((xx + yy) % 64) < 32
    stripe = np.where(dark[..., None], rgb * 0.28, light * np.array([215.0, 165.0, 30.0]))
    out = base.copy()
    out[..., :3] = np.clip(np.where(painted[..., None], stripe, rgb * 0.85), 0, 255)
    TEXTURES.mkdir(parents=True, exist_ok=True)
    write_dds(TEXTURES / 'hazard.dds', Image.fromarray(out.astype(np.uint8), 'RGBA'))
    write_dds(TEXTURES / 'hazard_n.dds', texture('textures\\dungeons\\industrial\\metalsupportbase01_n.dds').crop(box))


def material(base, name, tile):
    props = [own_property(p) for p in base]
    for prop in props:
        if isinstance(prop, N.BSShaderPPLightingProperty):
            prop.texture_set.textures[0] = (name + '.dds').encode()
            prop.texture_set.textures[1] = (name.removesuffix('_d') + '_n.dds').encode()
    return Material(props, tile)


def span(side, a, b):
    return min(side * a, side * b), max(side * a, side * b)


def build_frame(data, m):
    root = fade_node('DrvCrusherFrame', 2)
    pieces = []

    def part(name, lo, hi, kind, solid=False):
        mesh(name, root, box_faces(lo, hi), kind)
        if solid:
            pieces.append(box_points(lo, hi))

    bx, by = BED_HALF
    inner, outer, top = WALL
    back = by + outer - inner
    px, py, radius = BARREL
    part('Bed', (-bx, -by, -40), (bx, by, BED_TOP), m.panel, True)
    faces, points = ramp(-1)
    mesh('Ramp', root, faces, m.panel)
    pieces.append(points)
    ribs = (-260.0, -148.0, -36.0, 76.0, 188.0, 300.0)
    gaps = list(zip((-by,) + tuple(y + 7 for y in ribs), tuple(y - 7 for y in ribs) + (back,)))
    for s in (-1, 1):
        tag = 'L' if s < 0 else 'R'
        x0, x1 = span(s, inner, outer)
        part(f'Wall{tag}', (x0, -by, -40), (x1, back, top), m.paint)
        c0, c1 = span(s, inner, outer + 21)
        pieces.append(box_points((c0, -by, -40), (c1, back, top + 22)))
        x0, x1 = span(s, inner - 6, outer + 8)
        part(f'Cap{tag}', (x0, -by - 4, top), (x1, back + 4, top + 22), m.hazard)
        x0, x1 = span(s, outer, outer + 21)
        for y in ribs:
            part(f'Rib{tag}{y:+.0f}', (x0, y - 7, -60), (x1, y + 7, top), m.beam)
        x0, x1 = span(s, outer, outer + 13)
        for a, b in gaps:
            part(f'Stringer{tag}{a:+.0f}', (x0, a, 150), (x1, b, 166), m.beam)
        start, end = np.array((s * (inner + 7), -by - 4.0)), np.array((s * 290.0, -by - 100.0))
        along = (end - start) / np.linalg.norm(end - start)
        across = np.array((-along[1], along[0])) * 5.0
        faces, points = prism([start + across, start - across, end - across, end + across], -40, 175)
        mesh(f'Flare{tag}', root, faces, m.paint)
        pieces.append(points)
        for e in (-1, 1):
            at = (s * px, e * py)
            name = f'{tag}{"F" if e < 0 else "B"}'
            tube(f'Barrel{name}', root, at, -60, top + 6, radius, m.red)
            tube(f'Collar{name}', root, at, top + 6, top + 26, radius + 6, m.beam)
            x0, x1 = span(s, outer, px - radius + 1)
            for z in (40, 250):
                tube(f'Clamp{name}{z}', root, at, z, z + 20, radius + 5, m.beam)
                part(f'Strut{name}{z}', (x0, e * py - 3, z + 4), (x1, e * py + 3, z + 16), m.beam)
            c0, c1 = span(s, px - radius, px + radius)
            pieces.append(box_points((c0, e * py - radius, -60), (c1, e * py + radius, top + 26)))
        #a lamp on each wall cap by the ramp, the press shows and hides its glow by name
        at = (s * (inner + 7), -by + 12)
        tube(f'BeaconPole{tag}', root, at, top + 22, top + 80, 4, m.beam, sides=8)
        tube(f'BeaconBase{tag}', root, at, top + 80, top + 86, 11, m.beam, sides=12)
        tube(f'BeaconLens{tag}', root, at, top + 86, top + 106, 8, m.red, sides=12)
        tube(f'BeaconCap{tag}', root, at, top + 106, top + 109, 10, m.beam, sides=12)
        glow(f'CrusherBeaconGlow{tag}', root, at, top + 86.5, top + 105.5, 9.5)
        #the plate faces outward, its right edge is +y on the +x wall
        x, y0, y1 = s * (outer + 1.5), -92 - s * 29, -92 + s * 29
        u0, v0, u1, v1 = 0.72, 0.61, 0.99, 0.95
        emit(f'Sign{tag}', root, [(x, y0, 186), (x, y1, 186), (x, y1, 258), (x, y0, 258)], [(s, 0, 0)] * 4,
             [(u0, v1), (u1, v1), (u1, v0), (u0, v0)], [(0, 1, 2), (0, 2, 3)], m.sign)
    part('WallBack', (-inner, by, -40), (inner, back, top), m.paint)
    pieces.append(box_points((-inner, by, -40), (inner, back + 20, top + 22)))
    part('CapBack', (-inner + 6, by - 6, top), (inner - 6, back + 4, top + 22), m.hazard)
    for x in (-120.0, 0.0, 120.0):
        part(f'RibBack{x:+.0f}', (x - 7, back, -60), (x + 7, back + 20, top), m.beam)
    part('PumpSkid', (300, -75, -60), (420, 75, -12), m.beam)
    part('PumpEngine', (308, -67, -12), (412, 9, 84), m.red)
    part('PumpTank', (308, 17, -12), (412, 69, 56), m.paint)
    tube('PumpStack', root, (392, -47), 84, 190, 7, m.beam, sides=10)
    tube('PumpStackCap', root, (392, -47), 190, 198, 11, m.beam, sides=10)
    pieces.append(box_points((300, -75, -60), (420, 75, 84)))
    fixed_collision(root, pieces)
    save(data, root, 'frame.nif')


def build_head(data, m):
    root = fade_node('DrvCrusherHead', None)
    hx, hy = HEAD_HALF
    px, py, radius = BARREL
    top = WALL[2]

    def part(name, lo, hi, kind):
        mesh(name, root, box_faces(lo, hi), kind)

    part('Platen', (-hx + 6, -hy + 6, 0), (hx - 6, hy - 6, 34), m.panel)
    for s in (-1, 1):
        x0, x1 = span(s, hx - 6, hx)
        part(f'SkirtX{s:+d}', (x0, -hy, 0), (x1, hy, 18), m.hazard)
        y0, y1 = span(s, hy - 6, hy)
        part(f'SkirtY{s:+d}', (-hx + 6, y0, 0), (hx - 6, y1, 18), m.hazard)
    part('Plunger', (-150, -240, 34), (150, 240, 318), m.paint)
    for s in (-1, 1):
        x0, x1 = span(s, 150, 160)
        for y in (-200.0, -100.0, 0.0, 100.0, 200.0):
            part(f'Rib{s:+d}{y:+.0f}', (x0, y - 6, 34), (x1, y + 6, 318), m.beam)
    part('Top', (-162, -250, 318), (162, 250, 330), m.beam)
    #the carriage rides 330 above the platen so it stays over the wall caps with the head on the bed
    for e in (-1, 1):
        part(f'Carriage{e:+d}', (-300, e * py - 26, 330), (300, e * py + 26, 386), m.beam)
        for s in (-1, 1):
            at = (s * px, e * py)
            tube(f'Boss{s:+d}{e:+d}', root, at, 386, 400, 22, m.beam)
            tube(f'Rod{s:+d}{e:+d}', root, at, top + 6 - 20 - REST, 330, 13, m.steel, patch=(0.03, 0.08, 0.6, 0.3))
    save(data, root, 'head.nif')


def build_crushed():
    source = vanilla('meshes\\vehicles\\wreckage\\carstack04.nif')
    body = next(s for s in shapes(source) if b'carhulk03' in s.properties[-1].texture_set.textures[0].lower()
                or any(isinstance(p, N.BSShaderPPLightingProperty) and b'carhulk03' in p.texture_set.textures[0].lower()
                       for p in s.properties))
    low = min(v.z for v in body.data.vertices)
    root = fade_node('DrvCrushedCar', None)
    body.translation.z = body.translation.z - low
    for b in list(source.roots[0].children):
        if b is not body:
            source.roots[0].remove_child(b)
    source.roots[0].remove_child(body)
    root.add_child(body)
    save(source, root, 'crushed_car.nif')
    return float(max(v.z for v in body.data.vertices) - low)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    build_hazard()
    bed = vanilla('meshes\\architecture\\quarryjunction\\crusher-bed-512x512.nif')
    base = textured(bed, b'metalpanelbase03')
    kinds = namedtuple('Kinds', 'panel paint beam red steel sign hazard')
    m = kinds(
        Material(base, (TILE, TILE)),
        material(base, 'textures\\dungeons\\industrial\\metalsupportbase01', (TILE, TILE)),
        material(base, 'textures\\clutter\\ibeam', (TILE, TILE / 2)),
        material(base, 'textures\\architecture\\quarryjunction\\dragline_chassis_d', (TILE, TILE)),
        material(base, 'textures\\traps\\trapswingingibeam', (TILE, TILE)),
        material(base, 'textures\\clutter\\signs\\warningsigns', (TILE, TILE)),
        material(base, 'textures\\drivables\\crusher\\hazard', (192.0, 192.0)))
    build_frame(bed, m)
    build_head(bed, m)
    height = build_crushed()
    print(f'built frame, head and crushed car ({height:.1f} high) in {OUT}')


if __name__ == '__main__':
    main()
