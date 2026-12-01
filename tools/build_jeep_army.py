"""Build the Long 15 army jeep as a native onebody road vehicle."""
import argparse
import base64
import gzip
import io
import json
import os
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import Mesh, make_shape, load, clone_block, collect, components
from build_phys_proxy import convex_shape, compound_belly_points
from add_tire_fx_nodes import make_node, index_scene, ensure_emitter, ensure_engine_smoke
from build_interceptor_glass import set_glass_material
from build_vehicle_onebody import lamp_properties
from build_vehicle_door_props import box_body
import add_vehicle_headlamp_lenses as lenses
import build_fleet_instruments as instruments

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / 'assets/source/jeep_army/original/meshes'
WORK = ROOT / 'assets/work/jeep_army'
MESHES = ROOT / 'mod/meshes/drivables'
OUT = MESHES / 'jeep_army'
ENGINE_PACK = ROOT / 'assets/source/shared-engine-bays/death_car.json.gz'
BODY_DONOR = ROOT / 'mod/meshes/drivables/desoto/desoto_onebody.nif'
ENCLOSURE_DONOR = ROOT / 'mod/meshes/drivables/truck_army/truck_army_onebody.nif'

#the donor is 1.4 times a Willys MB, the fleet sits near 1.2 times its real cars
SCALE = 0.9
MASS = 1150.0
#donor frame: -x forward, wheel centres at x -128.4 and 77.45, tyre foot at z -62.7
AXLE_MID = -25.475
GROUND = -62.7
#each shell state is its own model folder, the fleet passes address a vehicle by folder
VARIANTS = {'a': 'jeep_army', 'b': 'jeep_army_battered', 'c': 'jeep_army_stripped'}
PROFILE = 0x000DD0
PROPS = {'Hood': ('jeep_army_bonnet.nif', 0x000DD2, 28.0), 'BumperFront': ('jeep_army_bumper_front.nif', 0x000DD3, 22.0),
         'BumperRear': ('jeep_army_bumper_rear.nif', 0x000DD4, 16.0)}
TEXTURES = {
    'postpaintncr.dds': 'jeep_army_paint_d.dds', 'postpaintncr2.dds': 'jeep_army_paint_worn_d.dds',
    'postpaint_n.dds': 'jeep_army_paint_n.dds',
    'postpartscar03ncr.dds': 'jeep_army_parts_d.dds', 'postpartscar03army.dds': 'jeep_army_parts_worn_d.dds',
    'postpartscar03_n.dds': 'jeep_army_parts_n.dds',
    'truckncrdecal.dds': 'jeep_army_decal_d.dds',
}
WORN_TEXTURES = {
    'jeep_army_paint_d.dds': 'jeep_army_paint_worn_d.dds',
    'jeep_army_parts_d.dds': 'jeep_army_parts_worn_d.dds',
}
HULK_TEXTURES = {
    'jeep_army_paint_worn_d.dds': 'jeep_army_paint_hulk_d.dds',
    'jeep_army_parts_worn_d.dds': 'jeep_army_parts_hulk_d.dds',
}
#the cockpit follows the fitted fleet layout: pelvis 6.5 over the cushion, wheel 34 ahead and 25 up, pedals 62 ahead
SEAT_SHIFT = 13.0
WHEEL_LIFT = 13.0
REAR_SEAT_SHIFT = 59.0
REAR_SEAT_Y = 20.5
BEAD = 0.66
ENGINE_SCALE = 0.62
ENGINE_BASE = (30.0, 0.0, 44.0)
#bay floor and firewall, the side walls run under the seam between bonnet and wing tops
BAY = dict(floor=40.0, rear=27.0, front=106.0)
#clutch, brake and throttle pads across the driver's footwell, offset and half width
PEDALS = ((8.0, 3.2), (-1.0, 3.2), (-8.5, 2.4))
#dash dials as (name, y), one row across the flat dash face
DIALS = (('Speed', 46.5), ('Rpm', 36.0), ('Fuel', 25.5))
DIAL_Z = 73.0
DIAL_RADIUS = 3.4
REAR_GLOW = 4.5
HULL = dict(clip=22.0, belly=34.0, bevel=20.0, top=90.0, half_width=66.0)
#a slab along the glazed screen, a round aimed at the pane has to land on the hull for the glass pick to run
SCREEN_HULL = dict(half_depth=2.0, overlap=2.0)


def to_drive(mesh):
    p = mesh.positions
    mesh.positions = np.column_stack((-(p[:, 0] - AXLE_MID) * SCALE, -p[:, 1] * SCALE, (p[:, 2] - GROUND) * SCALE))
    mesh.normals = mesh.normals * (-1, -1, 1)
    return mesh


def groups(mesh):
    label = components(mesh)
    out = []
    for comp in np.unique(label):
        keep = (label[mesh.tris] == comp).all(axis=1)
        part = Mesh(mesh.label, mesh.positions, mesh.normals, mesh.colours, mesh.uvs, mesh.tris, mesh.properties)
        part.keep_triangles(keep)
        out.append(part)
    return out


def bounds(mesh):
    return mesh.positions.min(axis=0), mesh.positions.max(axis=0)


def centre(mesh):
    low, high = bounds(mesh)
    return (low + high) / 2


def join(label, meshes):
    first = meshes[0]
    merged = Mesh(label, first.positions.copy(), first.normals.copy(),
                  None if first.colours is None else first.colours.copy(), first.uvs.copy(), first.tris.copy(),
                  first.properties)
    for mesh in meshes[1:]:
        merged.append(mesh.positions, mesh.normals, mesh.colours, mesh.uvs, mesh.tris)
    return merged


def moved(mesh, offset):
    return Mesh(mesh.label, mesh.positions + np.array(offset), mesh.normals.copy(),
                None if mesh.colours is None else mesh.colours.copy(), mesh.uvs.copy(), mesh.tris.copy(),
                mesh.properties)


def inside(mesh, low, high):
    a, b = bounds(mesh)
    return bool((a >= np.array(low)).all() and (b <= np.array(high)).all())


def retexture(props, wreck, worn=False):
    out = []
    for source in props:
        prop = clone_block(source)
        if isinstance(prop, N.BSShaderPPLightingProperty):
            prop.texture_set = clone_block(source.texture_set)
            for i in range(prop.texture_set.num_textures):
                path = prop.texture_set.textures[i].decode()
                stem = path.replace('/', '\\').split('\\')[-1].lower()
                if stem in TEXTURES:
                    name = TEXTURES[stem]
                    #the intact donor's cockpit and lamps wear the shell's sheets on a worn shell
                    if worn:
                        name = WORN_TEXTURES.get(name, name)
                    if wreck:
                        name = HULK_TEXTURES.get(name, name)
                    prop.texture_set.textures[i] = ('textures\\drivables\\' + name).encode()
            prop.shader_flags.sf_skinned = 0
        out.append(prop)
    return out


def attach(parent, name, mesh, pivot=(0, 0, 0)):
    local = moved(mesh, -np.array(pivot, dtype=float))
    shape = make_shape(name, local)
    parent.add_child(shape)
    return shape


def uv_key(mesh, tri):
    return tuple(sorted(tuple(np.round(mesh.uvs[i], 4)) for i in tri))


def signature(mesh):
    return (len(mesh.tris), tuple(np.round(np.concatenate((mesh.uvs.min(axis=0), mesh.uvs.max(axis=0))), 3)))


def bonnet_surface(tub):
    """the tapered bonnet skin inside the one-piece tub, wing tops and grille stay"""
    p = tub.positions[tub.tris]
    normal = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-9)
    wing_top = 73.8
    return ((p[:, :, 2].mean(axis=1) > wing_top + 0.7) & (p[:, :, 0].min(axis=1) > 28.5)
            & (p[:, :, 0].max(axis=1) < 112.5) & (np.abs(p[:, :, 1]).max(axis=1) < 55)
            & (normal[:, 2] > -0.1) & (normal[:, 0] < 0.95))


def bonnet_fittings(mesh):
    low, high = bounds(mesh)
    return bool(low[0] > 20 and high[0] < 112.5 and max(abs(low[1]), abs(high[1])) < 56
                and low[2] > 77.5 and high[2] < 96 and high[0] > 40)


def classify(variant, reference=None):
    """split one donor file into named part lists in the drive frame"""
    meshes = {m.label: to_drive(m) for m in collect(load(SOURCE / f'ALL15jeeparmy01{variant}.nif').roots[0])}
    parts = {key: [] for key in ('body', 'bonnet', 'bonnet_parts', 'bonnet_decal', 'parts', 'chassis', 'lights',
                                 'decals', 'jerrycan', 'lamp_paint', 'lamp_parts', 'bumper_front',
                                 'bumper_rear_decal',
                                 'spare', 'spare_rim', 'seat_paint', 'seat_pad', 'steer_paint', 'steer_parts',
                                 'column', 'bumper_rear', 'screen', 'screen_trim', 'tyres', 'rims')}
    cab = dict(low=(-45, 15, 68), high=(31, 58, 110))
    for mesh in groups(meshes['Body']):
        tris = len(mesh.tris)
        low, high = bounds(mesh)
        if tris == 56 and abs(low[1] + high[1]) < 2:
            parts['bonnet'].append(mesh)
        elif tris == 390:
            #bent shells keep the donor's uv layout, so the intact shell's cut carries over by uv
            if reference is None:
                skin = bonnet_surface(mesh)
                parts['bonnet_keys'] = {uv_key(mesh, tri) for tri in mesh.tris[skin]}
            else:
                skin = np.array([uv_key(mesh, tri) in reference['bonnet_keys'] for tri in mesh.tris])
            lid = Mesh(mesh.label, mesh.positions, mesh.normals, mesh.colours, mesh.uvs, mesh.tris, mesh.properties)
            lid.keep_triangles(skin)
            mesh.keep_triangles(~skin)
            parts['bonnet'].append(lid)
            parts['body'].append(mesh)
        elif tris in (96, 70) and abs(centre(mesh)[1]) > 20 and high[0] < 10:
            parts['seat_paint'].append(mesh)
        elif tris == 28 and inside(mesh, cab['low'], cab['high']):
            parts['steer_paint'].append(mesh)
        elif tris == 60 and high[0] < -140:
            parts['bumper_rear'].append(mesh)
        elif tris == 73 and low[0] > 70:
            parts['lamp_paint'].append(mesh)
        elif tris in (168, 136) and high[2] > 120:
            parts['screen'].append(mesh)
        else:
            parts['body'].append(mesh)
    for mesh in groups(meshes['Parts']):
        tris = len(mesh.tris)
        low, high = bounds(mesh)
        if tris in (128, 136, 12) and abs(centre(mesh)[1]) > 20 and -75 < low[0] and high[0] < 10 and high[2] < 110:
            parts['seat_pad'].append(mesh)
        elif tris == 6 and high[0] - low[0] > 40 and inside(mesh, (-25, 30, 55), (32, 42, 100)):
            parts['column'].append(mesh)
        elif inside(mesh, cab['low'], cab['high']) and tris in (120, 6):
            parts['steer_parts'].append(mesh)
        elif tris == 252 and high[2] > 120:
            parts['screen_trim'].append(mesh)
        elif (bonnet_fittings(mesh) if reference is None
              else signature(mesh) in reference['bonnet_signatures'] and low[0] > 15):
            parts['bonnet_parts'].append(mesh)
        elif tris in (80, 64, 40) and low[0] > 85 and abs(centre(mesh)[1]) > 25:
            parts['lamp_parts'].append(mesh)
        elif tris == 330:
            #the bumper beam is one piece with the chassis ladder
            if reference is None:
                beam = mesh.positions[mesh.tris][:, :, 0].min(axis=1) > 132
                parts['beam_keys'] = {uv_key(mesh, tri) for tri in mesh.tris[beam]}
            else:
                beam = np.array([uv_key(mesh, tri) in reference['beam_keys'] for tri in mesh.tris])
            bar = Mesh(mesh.label, mesh.positions, mesh.normals, mesh.colours, mesh.uvs, mesh.tris, mesh.properties)
            bar.keep_triangles(beam)
            mesh.keep_triangles(~beam)
            parts['bumper_front'].append(bar)
            parts['parts'].append(mesh)
        elif (tris in (68, 22, 24) and low[0] > 130 if reference is None
              else signature(mesh) in reference['hook_signatures'] and centre(mesh)[0] > 100):
            parts['bumper_front'].append(mesh)
        else:
            parts['parts'].append(mesh)
    parts['bonnet_signatures'] = {signature(m) for m in parts['bonnet_parts']}
    parts['hook_signatures'] = {signature(m) for m in parts['bumper_front'] if len(m.tris) in (68, 22, 24)}
    for mesh in groups(meshes['Autochassis']):
        tris = len(mesh.tris)
        if tris == 234:
            parts['chassis'].append(mesh)
        elif centre(mesh)[0] < -140:
            parts['spare_rim'].append(mesh)
        else:
            parts['rims'].append(mesh)
    for mesh in groups(meshes.get('Tires')) if 'Tires' in meshes else ():
        (parts['spare'] if centre(mesh)[0] < -140 else parts['tyres']).append(mesh)
    for mesh in groups(meshes['Decals01']):
        low, high = bounds(mesh)
        key = 'bonnet_decal' if len(mesh.tris) == 6 and low[0] > 20 else 'bumper_rear_decal' if high[0] < -148 else 'decals'
        parts[key].append(mesh)
    parts['lights'] = [meshes['Lights']]
    if 'Jerrycan' in meshes:
        parts['jerrycan'] = [meshes['Jerrycan']]
    return parts


def wheel_sets(parts):
    wheels = {}
    for tyre in parts['tyres']:
        c = centre(tyre)
        name = ('F' if c[0] > 0 else 'R') + ('L' if c[1] > 0 else 'R')
        low, high = bounds(tyre)
        wheels[name] = dict(tyre=tyre, rims=[], centre=c, radius=float(max(high[0] - low[0], high[2] - low[2]) / 2),
                            half_width=float((high[1] - low[1]) / 2))
    assert sorted(wheels) == ['FL', 'FR', 'RL', 'RR'], sorted(wheels)
    for rim in parts['rims']:
        c = centre(rim)
        name = min(wheels, key=lambda key: np.linalg.norm(wheels[key]['centre'] - c))
        assert np.linalg.norm(wheels[name]['centre'] - c) < wheels[name]['radius'], name
        wheels[name]['rims'].append(rim)
    assert all(len(w['rims']) == 3 for w in wheels.values())
    return wheels


def box(low, high, flip=False):
    low, high = np.array(low, dtype=float), np.array(high, dtype=float)
    positions, normals, tris = [], [], []
    for axis in range(3):
        for sign in (-1, 1):
            a, b = [i for i in range(3) if i != axis]
            corners = []
            for u, v in ((0, 0), (1, 0), (1, 1), (0, 1)):
                p = np.zeros(3)
                p[axis] = high[axis] if sign > 0 else low[axis]
                p[a] = high[a] if u else low[a]
                p[b] = high[b] if v else low[b]
                corners.append(p)
            n = np.zeros(3)
            n[axis] = sign
            if np.dot(np.cross(corners[1] - corners[0], corners[2] - corners[0]), n) < 0:
                corners.reverse()
            if flip:
                corners.reverse()
                n = -n
            base = len(positions)
            positions += corners
            normals += [n] * 4
            tris += [(base, base + 1, base + 2), (base, base + 2, base + 3)]
    return np.array(positions), np.array(normals), np.array(tris, dtype=int)


def panel(corners, two_sided=True):
    corners = [np.array(c, dtype=float) for c in corners]
    n = np.cross(corners[1] - corners[0], corners[2] - corners[0])
    n /= np.linalg.norm(n)
    positions, normals, tris = list(corners), [n] * len(corners), [(0, i, i + 1) for i in range(1, len(corners) - 1)]
    if two_sided:
        base = len(positions)
        positions += corners
        normals += [-n] * len(corners)
        tris += [(base, base + i + 1, base + i) for i in range(1, len(corners) - 1)]
    return np.array(positions), np.array(normals), np.array(tris, dtype=int)


def cylinder(a, b, radius, sides=12):
    a, b = np.array(a, dtype=float), np.array(b, dtype=float)
    axis = (b - a) / np.linalg.norm(b - a)
    side = np.cross(axis, (0, 0, 1) if abs(axis[2]) < 0.9 else (1, 0, 0))
    side /= np.linalg.norm(side)
    up = np.cross(axis, side)
    positions, normals, tris = [], [], []
    for i in range(sides):
        angle = 2 * np.pi * i / sides
        radial = np.cos(angle) * side + np.sin(angle) * up
        positions += [a + radius * radial, b + radius * radial]
        normals += [radial, radial]
    for i in range(sides):
        j = (i + 1) % sides
        tris += [(2 * i, 2 * j, 2 * i + 1), (2 * i + 1, 2 * j, 2 * j + 1)]
    for end, normal in ((a, -axis), (b, axis)):
        base = len(positions)
        positions.append(end)
        normals.append(normal)
        for i in range(sides):
            angle = 2 * np.pi * i / sides
            positions.append(end + radius * (np.cos(angle) * side + np.sin(angle) * up))
            normals.append(normal)
        for i in range(sides):
            j = (i + 1) % sides
            tri = (base, base + 1 + i, base + 1 + j)
            tris.append(tri if normal is axis else tri[::-1])
    positions, normals, tris = np.array(positions), np.array(normals), np.array(tris, dtype=int)
    #wind every face outward from the axis
    mid = (a + b) / 2
    for k, (i, j, l) in enumerate(tris):
        face = np.cross(positions[j] - positions[i], positions[l] - positions[i])
        if np.dot(face, positions[[i, j, l]].mean(axis=0) - mid) < 0:
            tris[k] = (i, l, j)
    return positions, normals, tris


def authored(label, pieces, properties, colour, tile=128.0):
    positions = np.vstack([p[0] for p in pieces])
    normals = np.vstack([p[1] for p in pieces])
    tris, base = [], 0
    for p in pieces:
        tris.append(p[2] + base)
        base += len(p[0])
    tris = np.vstack(tris)
    uvs = np.zeros((len(positions), 2))
    low = positions.min(axis=0)
    for i, (p, n) in enumerate(zip(positions, normals)):
        dominant = int(np.argmax(np.abs(n)))
        a, b = [axis for axis in range(3) if axis != dominant]
        uvs[i] = ((p[a] - low[a]) / tile, (p[b] - low[b]) / tile)
    colours = np.tile(np.array((*colour, 1.0)), (len(positions), 1))
    return Mesh(label, positions, normals, colours, uvs, tris, properties)


def enclosure_properties():
    donor = next(s for s in load(ENCLOSURE_DONOR).roots[0].tree() if getattr(s, 'name', b'') == b'TruckBayEnclosure')
    return [p for p in donor.properties if p is not None]


def engine(wreck):
    pack = json.loads(gzip.decompress(ENGINE_PACK.read_bytes()))
    materials = N.Data()
    materials.read(io.BytesIO(base64.b64decode(pack['materials_nif'])))
    out = []
    for item in pack['shapes']:
        rec = item['geometry']
        kind = rec['name'].rsplit('_', 1)[1]
        holder = next(s for s in materials.roots[0].children if s.name.decode() == item['name'])
        mesh = Mesh('JeepArmyBayEngine_' + kind, np.array(rec['vertices'], dtype=float),
                    np.array(rec['normals'], dtype=float), np.array(rec['colour'], dtype=float),
                    np.array(rec['uv'], dtype=float), np.array(rec['triangles'], dtype=int),
                    [p for p in holder.properties if p is not None])
        label = components(mesh)
        keep = np.ones(len(mesh.tris), dtype=bool)
        for comp in np.unique(label):
            p = mesh.positions[label == comp]
            low, high = p.min(axis=0), p.max(axis=0)
            #the pack's own tub, gutter and tub fasteners stay behind, the jeep has its own enclosure
            wall = kind == 'bay' and (high[2] < 58.1 or high[0] < 62.4 or low[0] > 174
                                      or low[1] > 26.5 or high[1] < -26.5 or (high[0] < 69 and low[2] > 100))
            gutter = kind == 'rubber' and high[0] - low[0] > 100
            fastener = kind == 'alloy' and ((high[0] < 69 and low[2] > 100)
                                            or ((low[1] > 25.5 or high[1] < -25.5) and low[2] > 100.5))
            if wall or gutter or fastener:
                keep &= ~(label[mesh.tris] == comp).all(axis=1)
        mesh.keep_triangles(keep)
        out.append(mesh)
    low = np.vstack([m.positions for m in out]).min(axis=0)
    high = np.vstack([m.positions for m in out]).max(axis=0)
    origin = np.array(((low[0]), (low[1] + high[1]) / 2, low[2]))
    for mesh in out:
        mesh.positions = (mesh.positions - origin) * ENGINE_SCALE + np.array(ENGINE_BASE)
        if wreck:
            mesh.colours[:, :3] *= 0.45
    return out


def bay_shell(properties, wreck, lid):
    """fixed inner panels under the bonnet seam: undertray, firewall, apron, inner wings and chassis rails"""
    floor, rear, front = BAY['floor'], BAY['rear'], BAY['front']
    edge = lid.positions[np.abs(lid.positions[:, 2] - lid.positions[:, 2].min()) < 0.3]
    seam = np.polyfit(edge[:, 0], np.abs(edge[:, 1]), 1)
    top = float(lid.positions[:, 2].min()) - 0.6
    half = lambda x: float(np.polyval(seam, x)) + 1.0
    shade = (0.16, 0.16, 0.16) if wreck else (0.3, 0.29, 0.27)
    pieces = [
        panel([(rear, -half(rear), floor), (front, -half(front), floor), (front, half(front), floor), (rear, half(rear), floor)]),
        panel([(rear, -half(rear), floor), (rear, half(rear), floor), (rear, half(rear), top + 12), (rear, -half(rear), top + 12)]),
        panel([(front, -half(front), floor), (front, -half(front), top), (front, half(front), top), (front, half(front), floor)]),
    ]
    for side in (-1, 1):
        pieces.append(panel([(rear, side * half(rear), floor), (front, side * half(front), floor),
                             (front, side * half(front), top), (rear, side * half(rear), top)]))
        pieces.append(box((rear + 2, side * 22 - 2.5, floor), (front - 2, side * 22 + 2.5, floor + 5)))
    return authored('JeepArmyBayShell', pieces, properties, shade)


def pedals(properties, seat_y, floor, firewall):
    pieces = []
    for offset, width in PEDALS:
        y = seat_y + offset
        pieces.append(box((firewall - 5.0, y - width, floor + 3.0), (firewall - 3.6, y + width, floor + 9.5)))
        pieces.append(box((firewall - 3.6, y - 0.8, floor + 5.5), (firewall, y + 0.8, floor + 7.0)))
    return authored('JeepArmyPedals', pieces, properties, (0.3, 0.3, 0.3))


def windscreen(frame_trim):
    """one pane across the opening half of the frame, on the trim's own plane"""
    p = frame_trim.positions
    low, high = p.min(axis=0), p.max(axis=0)
    #frame leans back, x falls as z rises
    slope = np.polyfit(p[:, 2], p[:, 0], 1)
    inset = 2.2
    z0, z1 = low[2] + inset, high[2] - inset
    y0, y1 = low[1] + inset, high[1] - inset
    chamfer = 5.0
    outline = [(y0 + chamfer, z0), (y1 - chamfer, z0), (y1, z0 + chamfer), (y1, z1 - chamfer),
               (y1 - chamfer, z1), (y0 + chamfer, z1), (y0, z1 - chamfer), (y0, z0 + chamfer)]
    corners = [(float(np.polyval(slope, z)), y, z) for y, z in outline]
    positions, normals, tris = panel(corners, two_sided=False)
    if normals[0][0] < 0:
        normals = -normals
        tris = tris[:, ::-1]
    uvs = np.array([((y - y0) / (y1 - y0), 1 - (z - z0) / (z1 - z0)) for y, z in outline])
    return Mesh('JeepArmyGlass_Front', positions, normals, None, uvs, tris, [])


def screen_slab(frame, trim):
    """the glazed screen as eight corners: the frame's width, from the chassis hull's top to the frame's top, along its lean"""
    lean = np.polyfit(trim.positions[:, 2], trim.positions[:, 0], 1)
    foot, top = HULL['top'] - SCREEN_HULL['overlap'], float(frame.positions[:, 2].max())
    upper = frame.positions[frame.positions[:, 2] > foot]
    return np.array([(float(np.polyval(lean, z)) + side * SCREEN_HULL['half_depth'], y, z)
                     for z in (foot, top) for y in (float(upper[:, 1].min()), float(upper[:, 1].max()))
                     for side in (-1, 1)])


def collision(root, wreck, footprint, drop=0.0, screen=None):
    donor = load(BODY_DONOR).roots[0].collision_object.body
    body = clone_block(donor)
    low, high = footprint
    points = np.array([(x, y, z) for x in (low[0], high[0]) for y in (-HULL['half_width'], HULL['half_width'])
                       for z in (HULL['clip'] - drop, HULL['top'] - drop)], dtype=float)
    shape = N.bhkListShape()
    shape.material.material = 5
    for i in range(6):
        shape.unknown_floats[i] = -0.0 if i in (2, 5) else 0.0
    verts = []
    for piece in compound_belly_points(points, HULL['clip'] - drop, HULL['belly'] - drop, HULL['bevel'], 0):
        child, child_verts, _ = convex_shape(piece, 5)
        shape.add_shape(child)
        verts.append(child_verts)
    verts = np.vstack(verts)
    #mass, centre and inertia stay the chassis pieces' own, the screen adds contact only
    if screen is not None:
        shape.add_shape(convex_shape(screen, 5)[0])
    for i in range(shape.num_unknown_ints):
        shape.unknown_ints[i] = 0
    body.shape = shape
    body.translation.x = body.translation.y = body.translation.z = 0
    body.rotation.x = body.rotation.y = body.rotation.z = 0
    body.rotation.w = 1
    centroid = (verts.min(axis=0) + verts.max(axis=0)) / 2
    body.center.x, body.center.y, body.center.z = map(float, centroid)
    span = verts.max(axis=0) - verts.min(axis=0)
    for row in range(3):
        for col in range(4):
            setattr(body.inertia, f'm_{row + 1}{col + 1}', 0)
    body.inertia.m_11 = MASS * float(span[1] ** 2 + span[2] ** 2) / 12
    body.inertia.m_22 = MASS * float(span[0] ** 2 + span[2] ** 2) / 12
    body.inertia.m_33 = MASS * float(span[0] ** 2 + span[1] ** 2) / 12
    body.mass = MASS
    body.motion_system, body.quality_type = 3, 5
    body.linear_damping, body.angular_damping = 0, .05
    for filt in (body.havok_col_filter, body.havok_col_filter_copy):
        filt.layer = 4 if wreck else 35
        filt.flags_and_part_number = 0
    obj = N.bhkCollisionObject()
    obj.target, obj.body, obj.flags = root, body, 13 if wreck else 1
    root.collision_object = obj
    bsx = N.BSXFlags()
    bsx.name = b'BSX'
    bsx.integer_data = 322 if wreck else 146
    root.add_extra_data(bsx)
    return points


SHELL_KEYS = ('body', 'bonnet', 'bonnet_parts', 'bonnet_decal', 'parts', 'chassis', 'lights', 'decals', 'jerrycan',
              'spare', 'spare_rim', 'bumper_rear', 'bumper_rear_decal', 'bumper_front', 'screen', 'screen_trim')


def seat_shell(shell, canon):
    """a bent shell is set down on the intact cabin floor, so seats, lamps and column meet it where they met the donor"""
    own = bounds(next(m for m in shell['body'] if len(m.tris) == 232))
    ref = bounds(next(m for m in canon['body'] if len(m.tris) == 232))
    shift = ((ref[0][0] + ref[1][0]) / 2 - (own[0][0] + own[1][0]) / 2, 0.0, ref[0][2] - own[0][2])
    for key in SHELL_KEYS:
        shell[key] = [moved(m, shift) for m in shell[key]]


def disc_shape(name, centre, yaw, data, props, hidden=False):
    shape = N.NiTriShape()
    shape.name = name.encode()
    shape.flags = 15 if hidden else 14
    shape.scale = 1
    c, s = np.cos(yaw), np.sin(yaw)
    r = shape.rotation
    r.set_identity()
    r.m_11, r.m_12, r.m_21, r.m_22 = float(c), float(s), float(-s), float(c)
    shape.translation.x, shape.translation.y, shape.translation.z = map(float, centre)
    shape.data = data
    shape.num_properties = len(props)
    shape.properties.update_size()
    for i, prop in enumerate(props):
        shape.properties[i] = prop
    return shape


def rear_lamps(body, lights):
    """brake glows and shot-out faces on the donor's flank-mounted tail lamps, turned half toward the rear"""
    boxes = []
    brake = make_node('BrakeLights', (0, 0, 0))
    brake.flags = 15
    body.add_child(brake)
    for index, side in enumerate((1, -1)):
        lamp = next(m for m in groups(lights) if len(m.tris) == 50 and centre(m)[1] * side > 0)
        low, high = bounds(lamp)
        mid = (low + high) / 2
        outer = high[1] if side > 0 else low[1]
        yaw = side * np.radians(135)
        normal = np.array((np.cos(yaw), np.sin(yaw), 0))
        spot = np.array((mid[0], outer, mid[2]))
        brake.add_child(disc_shape('RearLampBrakeGlow' + ('L' if side > 0 else 'R'), spot + 0.9 * normal, yaw,
                                   lenses.build_glow_disc(REAR_GLOW), lamp_properties((1, .015, .003))))
        body.add_child(disc_shape(f'RearLampDead{index}Brake', spot + 0.6 * normal, yaw,
                                  lenses.build_disc(REAR_GLOW), lenses.fresh_dead_props(), hidden=True))
        boxes.append(dict(minimum=(low - (3, 2, 3)).tolist(), maximum=(high + (3, 2, 3)).tolist()))
    return boxes


def debris(node, parts):
    """a loose prop for one detachable node, its shapes named as they are on the car so livery swaps find them"""
    filename, form, mass = PROPS[node]
    points = np.vstack([mesh.positions for _, mesh in parts])
    low, high = points.min(axis=0), points.max(axis=0)
    middle = (low + high) / 2
    #shots and crashes are judged against the panel itself, trim strips reach past it
    panel_low, panel_high = bounds(parts[0][1])
    data = N.Data(version=0x14020007, user_version=11, user_version_2=34)
    data.header.endian_type = 1
    root = N.BSFadeNode()
    root.name = ('JeepArmy' + node + 'Debris').encode()
    root.flags = 14
    data.roots = [root]
    flags = N.BSXFlags()
    flags.name = b'BSX'
    flags.integer_data = 2 | 64 | 256
    root.add_extra_data(flags)
    for label, mesh in parts:
        attach(root, label, mesh, middle)
    donor = load(MESHES / 'clutter/jerry_can.nif').roots[0].collision_object.body
    obj = N.bhkCollisionObject()
    obj.target, obj.flags = root, 13
    obj.body = box_body(donor, mass, (high - low).tolist())
    obj.body.havok_col_filter.flags_and_part_number = obj.body.havok_col_filter_copy.flags_and_part_number = 0x40
    obj.body.restitution, obj.body.angular_damping = .04, .22
    root.collision_object = obj
    with (OUT / filename).open('wb') as stream:
        data.write(stream)
    return dict(node=node, path='drivables/jeep_army/' + filename, prop=form, mass=mass, minimum=low.tolist(),
                maximum=high.tolist(), hit_minimum=(panel_low - 6).tolist(), hit_maximum=(panel_high + 6).tolist(),
                center=middle.tolist(), marker=root.name.decode(), shapes=len(parts))


def build(variant='a', wreck=False):
    canon = classify('a')
    shell = canon if variant == 'a' else classify(variant, canon)
    wheels = wheel_sets(canon)
    worn = variant != 'a'
    if worn:
        seat_shell(shell, canon)
    if wreck:
        shell['decals'] = shell['bonnet_decal'] = shell['bumper_rear_decal'] = []

    data = N.Data(version=0x14020007, user_version=11, user_version_2=34)
    data.header.endian_type = 1
    root = N.BSFadeNode()
    root.name = b'jeep_army_hulk' if wreck else VARIANTS[variant].encode()
    root.flags = 14
    data.roots = [root]
    control = root
    if not wreck:
        for name in ('Bip01', 'Base', 'RotControl'):
            node = make_node(name, (0, 0, 0))
            control.add_child(node)
            control = node
    body = make_node('Body', (0, 0, 0))
    control.add_child(body)

    def named(label, key, source=shell, offset=(0, 0, 0)):
        if not source[key]:
            return None
        mesh = join(label, [moved(m, offset) for m in source[key]])
        mesh.properties = retexture(mesh.properties, wreck, worn)
        return mesh

    def fixed(label, key, source=shell, offset=(0, 0, 0)):
        mesh = named(label, key, source, offset)
        if mesh is not None:
            attach(body, label, mesh)
        return mesh

    for label, key in (('JeepArmyBody', 'body'), ('JeepArmyScreenFrame', 'screen'), ('JeepArmyParts', 'parts'),
                       ('JeepArmyScreenTrim', 'screen_trim'), ('JeepArmyChassis', 'chassis'),
                       ('JeepArmyLights', 'lights'), ('JeepArmyDecals', 'decals'), ('JeepArmyJerrycan', 'jerrycan'),
                       ('JeepArmySpareTyre', 'spare'), ('JeepArmySpareRim', 'spare_rim')):
        fixed(label, key)
    #running gear and cockpit come from the intact donor on every shell: lamps, seats set back, wheel raised
    fixed('JeepArmyLampHousings', 'lamp_paint', canon)
    fixed('JeepArmyLamps', 'lamp_parts', canon)
    back = (-SEAT_SHIFT, 0, 0)
    seats = [fixed('JeepArmySeatFrames', 'seat_paint', canon, back), fixed('JeepArmySeatPads', 'seat_pad', canon, back)]
    front_y = float(np.mean([abs(centre(m)[1]) for m in canon['seat_paint']]))
    for mesh in seats:
        copies = []
        for side in (-1, 1):
            half = Mesh(mesh.label, mesh.positions, mesh.normals, mesh.colours, mesh.uvs, mesh.tris, mesh.properties)
            half.keep_triangles((mesh.positions[mesh.tris][:, :, 1].mean(axis=1) * side) > 0)
            copies.append(moved(half, (-REAR_SEAT_SHIFT, side * (REAR_SEAT_Y - front_y), 0)))
        label = mesh.label.replace('Seat', 'RearSeat')
        attach(body, label, join(label, copies))
    cushion_top = float(max(m.positions[:, 2].max() for m in canon['seat_pad'] if len(m.tris) == 128))
    well = next(m for m in canon['body'] if len(m.tris) == 232).positions
    footwell = well[(well[:, 0] > -10) & (np.abs(well[:, 1]) < 50)]
    floor = float(footwell[:, 2].min())
    firewall = float(footwell[footwell[:, 2] < floor + 10][:, 0].max())
    dash = float(well[(well[:, 2] > DIAL_Z - 3) & (well[:, 2] < DIAL_Z + 3)][:, 0].max())
    backs = np.vstack([m.positions for m in canon['seat_pad'] if len(m.tris) == 136])
    seat_x = float(backs[np.abs(backs[:, 2] - cushion_top - 6.5) < 5][:, 0].max()) - SEAT_SHIFT
    lift = (0, 0, WHEEL_LIFT)
    column = canon['column'][0]
    span = column.positions[:, 0]
    column = moved(column, (0, 0, 0))
    column.positions[:, 2] += WHEEL_LIFT * (span.max() - span) / (span.max() - span.min())
    steering = join('JeepArmySteering', [moved(m, lift) for m in canon['steer_parts']] + [column])
    steering.properties = retexture(steering.properties, wreck, worn)
    attach(body, 'JeepArmySteering', steering)
    fixed('JeepArmySteeringHub', 'steer_paint', canon, lift)
    ring = next(m for m in canon['steer_parts'] if len(m.tris) == 120).positions + np.array(lift)
    ring_centre = (ring.min(axis=0) + ring.max(axis=0)) / 2
    spread = ring - ring_centre
    _, _, vt = np.linalg.svd(spread, full_matrices=False)
    axle = vt[2] if vt[2][0] > 0 else -vt[2]
    radius = float(np.linalg.norm(spread - np.outer(spread @ axle, axle), axis=1).max())
    up = np.array((0, 0, 1.0)) - axle * axle[2]
    up /= np.linalg.norm(up)
    steer_y = float(ring_centre[1])
    trim = enclosure_properties()
    attach(body, 'JeepArmyPedals', pedals(trim, steer_y, floor, firewall))

    detached = {}

    def hinged(node_name, pivot, items):
        node = make_node(node_name, pivot)
        body.add_child(node)
        kept = [(label, mesh) for label, mesh in items if mesh is not None]
        for label, mesh in kept:
            attach(node, label, mesh, pivot)
        detached[node_name] = (pivot, kept)
        return node

    bonnet = named('JeepArmyBonnetPanel', 'bonnet')
    lid = next(m for m in shell['bonnet'] if len(m.tris) != 56)
    hinge = (float(bounds(lid)[0][0]), 0.0, float(bounds(lid)[1][2]))
    hood = hinged('Hood', hinge, [('JeepArmyBonnetPanel', bonnet), ('JeepArmyBonnetFittings', named('JeepArmyBonnetFittings', 'bonnet_parts')),
                                  ('JeepArmyBonnetDecal', named('JeepArmyBonnetDecal', 'bonnet_decal'))])
    inner = Mesh('JeepArmyBonnetInner', bonnet.positions - 0.5 * bonnet.normals, -bonnet.normals,
                 np.tile(np.array((.3, .3, .3, 1.0)), (len(bonnet.positions), 1)), bonnet.uvs,
                 bonnet.tris[:, ::-1], bonnet.properties)
    lining = attach(hood, 'JeepArmyBonnetInner', inner, hinge)
    for prop in lining.properties:
        if isinstance(prop, N.BSShaderPPLightingProperty):
            prop.shader_flags_2.sf_2_vertex_colors = True
    detached['Hood'][1].insert(1, ('JeepArmyBonnetInner', inner))

    canon_lid = next(m for m in canon['bonnet'] if len(m.tris) != 56)
    attach(body, 'JeepArmyBayShell', bay_shell(trim, wreck, canon_lid))
    for mesh in engine(wreck):
        attach(body, mesh.label, mesh)

    beam = named('JeepArmyFrontBumperPanel', 'bumper_front')
    low, high = bounds(beam)
    hinged('BumperFront', (float(low[0]), 0.0, float((low[2] + high[2]) / 2)), [('JeepArmyFrontBumperPanel', beam)])
    rear_bumper = named('JeepArmyRearBumperPanel', 'bumper_rear')
    low, high = bounds(rear_bumper)
    hinged('BumperRear', (float(high[0]), 0.0, float((low[2] + high[2]) / 2)),
           [('JeepArmyRearBumperPanel', rear_bumper), ('JeepArmyRearBumperDecal', named('JeepArmyRearBumperDecal', 'bumper_rear_decal'))])

    glass = slab = None
    if variant == 'a' and not wreck:
        trim = join('trim', shell['screen_trim'])
        glass = windscreen(trim)
        set_glass_material(attach(body, 'JeepArmyGlass_Front', glass), data, 1)
        slab = screen_slab(join('frame', shell['screen']), trim)

    for name, wheel in wheels.items():
        pivot = wheel['centre']
        holder = control
        if not wreck and name[0] == 'F':
            holder = make_node('Steer' + name, pivot)
            control.add_child(holder)
        spin = make_node('Wheel' + name, (0, 0, 0) if not wreck and name[0] == 'F' else pivot)
        holder.add_child(spin)
        if not wreck:
            spin.add_child(make_node('DrvWheelRest', (spin.translation.x, spin.translation.y, spin.translation.z)))
        rim = join(f'Wheel{name}_Rim', wheel['rims'])
        rim.properties = retexture(rim.properties, wreck, worn)
        attach(spin, f'Wheel{name}_Rim', rim, pivot)
        if not wreck:
            tyre = moved(wheel['tyre'], (0, 0, 0))
            tyre.properties = retexture(tyre.properties, wreck, worn)
            attach(spin, f'Wheel{name}_Tire', tyre, pivot)

    report = dict(variant=variant, wreck=wreck, scale=SCALE, mass=MASS)
    if not wreck:
        nodes, node_parents = index_scene(data)
        for side in wheels:
            ensure_emitter('jeep_army', nodes, node_parents, side, 'TireSmoke', 24, False)
            ensure_emitter('jeep_army', nodes, node_parents, side, 'TireDust', 4, False)
        ensure_engine_smoke(nodes, node_parents, float(ENGINE_BASE[0] + 30), False)
        report['rear_lights'] = dict(parts=rear_lamps(body, join('lights', shell['lights'])))
        report['dials'] = [instruments.dial(root, 'jeep_army', name, np.array((dash - 0.3, y, DIAL_Z)),
                                            instruments.basis_from_normal((1, 0, 0)), DIAL_RADIUS, 'pod') for name, y in DIALS]

    low, high = bounds(join('tub', shell['body']))
    drop = 0.0
    if wreck:
        #no tyres left, the hulk rests on its rims
        rim = join('rim', wheels['FL']['rims'])
        drop = wheels['FL']['radius'] - float((bounds(rim)[1][2] - bounds(rim)[0][2]) / 2)
        for child in root.children:
            child.translation.z -= drop
    hull = collision(root, wreck, (low, high), drop, slab)

    points = []
    for shape in root.tree():
        if isinstance(shape, N.NiTriShape) and not shape.name.startswith((b'RearLamp', b'Road')):
            m = np.array(shape.get_transform(root).as_list()).reshape(4, 4)
            v = np.array([(q.x, q.y, q.z, 1.0) for q in shape.data.vertices]) @ m
            points.append(v[:, :3])
    points = np.vstack(points)
    low, high = points.min(axis=0), points.max(axis=0)
    bound = N.BSBound()
    bound.name = b'BBX'
    bound.center.x, bound.center.y, bound.center.z = map(float, (low + high) / 2)
    bound.dimensions.x, bound.dimensions.y, bound.dimensions.z = map(float, (high - low) / 2)
    root.add_extra_data(bound)

    folder = MESHES / VARIANTS[variant]
    path = OUT / 'jeep_army_hulk.nif' if wreck else folder / (VARIANTS[variant] + '_onebody.nif')
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open('wb') as stream:
        data.write(stream)
    if variant == 'a' and not wreck:
        parts = []
        for node_name, (pivot, items) in detached.items():
            part = debris(node_name, items)
            part.update(pivot=list(pivot), center_offset=[part['center'][i] - pivot[i] for i in range(3)])
            parts.append(part)
        report['parts'] = parts
    pelvis = (seat_x + 11.0, steer_y, cushion_top + 6.5)
    lenses_left = sorted((m for m in canon['lamp_parts'] if len(m.tris) == 64 and centre(m)[1] > 0),
                         key=lambda m: -centre(m)[2])
    report['lamps'] = [[float(centre(m)[1]), float(centre(m)[2]), float((bounds(m)[1][2] - bounds(m)[0][2]) * 0.42)]
                       for m in lenses_left]
    report.update(file=str(path.relative_to(ROOT)), minimum=low.tolist(), maximum=high.tolist(),
        wheels={k: dict(centre=w['centre'].tolist(), radius=w['radius'], half_width=w['half_width'])
                for k, w in wheels.items()},
        hinge=list(hinge), cushion_top=cushion_top, floor=floor, firewall=firewall, dash=dash,
        pelvis=list(pelvis), seat=[pelvis[0], pelvis[1], pelvis[2] - 36.85],
        steering=dict(centre=ring_centre.tolist(), radius=radius, axis=axle.tolist(), top=up.tolist(), side=[0, 1, 0]),
        pedals=[[firewall - 5.0, steer_y + PEDALS[0][0], floor + 6.25], [firewall - 5.0, steer_y + PEDALS[2][0], floor + 6.25]],
        rear_seats=[[pelvis[0] - REAR_SEAT_SHIFT, side * REAR_SEAT_Y, pelvis[2]] for side in (1, -1)],
        passenger=[pelvis[0], -pelvis[1], pelvis[2]], hull=hull.tolist(),
        screen_hull=None if slab is None else slab.tolist(),
        glass=None if glass is None else dict(minimum=glass.positions.min(axis=0).tolist(),
                                              maximum=glass.positions.max(axis=0).tolist()))
    return report


def driver_preview():
    """the cockpit alone as plain shapes, the driver fitter's Blender import cannot read the rigged one-body"""
    source = load(OUT / 'jeep_army_onebody.nif').roots[0]
    data = N.Data(version=0x14020007, user_version=11, user_version_2=34)
    data.header.endian_type = 1
    root = N.NiNode()
    root.name = b'jeep_army_cockpit'
    root.flags = 14
    data.roots = [root]
    wanted = (b'JeepArmyBody', b'JeepArmySeatFrames', b'JeepArmySeatPads', b'JeepArmySteering', b'JeepArmySteeringHub',
              b'JeepArmyPedals', b'JeepArmyScreenFrame')
    for mesh in collect(source):
        if mesh.label.encode() in wanted:
            root.add_child(make_shape(mesh.label, mesh))
    with (WORK / 'driver_cockpit.nif').open('wb') as stream:
        data.write(stream)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.parse_args()
    #the lamp and dial helpers read their donors by repository-relative path
    os.chdir(ROOT)
    WORK.mkdir(parents=True, exist_ok=True)
    report = dict(live=build('a'), battered=build('b'), stripped=build('c'), wreck=build('c', True))
    (WORK / 'build_report.json').write_text(json.dumps(report, indent=2) + '\n')
    live = report['live']
    damage = dict(profile=PROFILE, parts=live['parts'], rear_lights=live['rear_lights'], seat=live['seat'],
                  wheel=dict(node='JeepArmySteering', **live['steering']), pedals=live['pedals'])
    (WORK / 'damage_profiles.json').write_text(json.dumps(damage, indent=2) + '\n')
    driver_preview()
    for key in ('file', 'minimum', 'maximum', 'pelvis', 'seat', 'hinge'):
        print(key, live[key])


if __name__ == '__main__':
    main()
