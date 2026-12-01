"""Build stock-art roadside props with movable collision."""
import argparse
import io
import json
import math
import os
from pathlib import Path
import struct
import sys

if os.environ.get("PYTHONHASHSEED") != "0":
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED="0"))

from build_roadside_burst import BSA, BSAReader, N, read
from build_vehicle_door_props import box_body
from build_vehicle_onebody import load, set_bound
from build_old_rusty_bonnet import components
from build_dynamic_wrecks import shape_for, mass_properties, clipped_points, fit
from build_roadside_kept import replace_geometry, fixed_shape
from make_esp import DEFAULT_MANIFEST, manifest_records, update_metadata, write_atomic
import numpy as np
from scipy.spatial import ConvexHull

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / 'mod/meshes/drivables/roadside'
HEADER = ROOT / 'drivables/RoadsideSignProfiles.h'
REPORT = ROOT / 'docs/ROADSIDE_SIGN_ASSETS.json'
SPECS = (
    (0x000153E5, 0xC00, 'Sign25MPH01', 'Clutter\\Signs\\Sign25MPH01.NIF'),
    (0x00015474, 0xC01, 'Sign50MPH01', 'Clutter\\Signs\\Suburban\\Sign50MPH01.NIF'),
    (0x00015475, 0xC02, 'Sign125MPH01', 'Clutter\\Signs\\Suburban\\Sign125MPH01.NIF'),
    (0x00015479, 0xC03, 'SignStop01', 'Clutter\\Signs\\Suburban\\SignStop01.NIF'),
    (0x0001D47C, 0xC04, 'SignStop02', 'Clutter\\Signs\\Suburban\\SignStop02.NIF'),
    (0x0010A713, 0xC05, 'NVWoodCart', 'vehicles\\NV_WoodCart.NIF'),
    (0x0001F970, 0xC07, 'StreetLight01', 'Architecture\\Urban\\StreetDressing\\StreetLight01.NIF'),
    (0x00020765, 0xC08, 'StreetLight02', 'Architecture\\Urban\\StreetDressing\\StreetLight02.NIF'),
    (0x00021362, 0xC09, 'StreetLight03', 'Architecture\\Urban\\StreetDressing\\StreetLight03.NIF'),
    (0x00022609, 0xC0A, 'UtilityPoleWSingle01', 'Architecture\\Urban\\StreetDressing\\UtilityPoleWSingle01.NIF'),
    (0x0002260A, 0xC0B, 'UtilityPoleWSingle02', 'Architecture\\Urban\\StreetDressing\\UtilityPoleWSingle02.NIF'),
    (0x0012761F, 0xC0C, 'UtilityPoleWSingle01NV', 'architecture\\urban\\streetdressing\\UtilityPoleWSingle01NV.nif'),
    (0x00127620, 0xC0D, 'UtilityPoleWSingle02NV', 'architecture\\urban\\streetdressing\\UtilityPoleWSingle02NV.nif'),
    (0x000BE80B, 0xC0E, 'RoadBlock01', 'Clutter\\Junk\\RoadBlock01.NIF'),
    (0x000F1D4B, 0xC0F, 'dlc04boardwalkbarricade01', 'dlc04\\architecture\\boardwalk\\dlc04boardwalkbarricade01.nif'),
    (0x000F1D4C, 0xC10, 'dlc04boardwalkbarricade02', 'dlc04\\architecture\\boardwalk\\dlc04boardwalkbarricade02.nif'),
    (0x000F1D4D, 0xC11, 'dlc04boardwalkbarricade03', 'dlc04\\architecture\\boardwalk\\dlc04boardwalkbarricade03.nif'),
    (0x000CCF68, 0xCDF, 'RRSignArm', 'Clutter\\NV_RRSign\\RRSign.NIF'),
    #placed crossing signals are scaled, the loose prop spawns at unit scale so the art carries it
    (0x000CCF68, 0xCE9, 'RRSignArm132', 'Clutter\\NV_RRSign\\RRSign.NIF', 1.32),
    (0x000CCF68, 0xCEA, 'RRSignArm150', 'Clutter\\NV_RRSign\\RRSign.NIF', 1.5),
    (0x001482E0, 0xCF5, 'NVSignRad', 'clutter\\SignNV\\NV_SignRad.NIF'),
)
#a fixed static left at the source's pose when only the loose piece comes away
KEPT = {'RRSignArm': 0xCEB, 'RRSignArm132': 0xCEC, 'RRSignArm150': 0xCED}
#a strike only counts inside the loose piece's bounds grown by this many game units
STRIKE_MARGIN = 12.0
MASS = 22.0
#a sign part reaching this share of the whole sign's height is its post
POST_SPAN = 0.75
#crossing signal parts by height: foot, gate mechanism, lamps, crossbuck. the mast and gate arm are matched apart
CROSSING_TOPS = (30.0, 84.0, 125.0)
CROSSING_ARM = 5
ARM_MASS = 15.0


def freeze_wires(root):
    root.controller = None
    for child in list(getattr(root, 'children', [])):
        if not child:
            continue
        if child.flags & 1:
            #hidden morph targets are authoring data, not extra visible wire bundles.
            root.remove_child(child)
        else:
            freeze_wires(child)


def KEPT_NAME(name):
    return name.replace('Arm', 'Post')


def scale_children(root, scale):
    for child in root.children:
        child.scale *= scale
        child.translation.x *= scale
        child.translation.y *= scale
        child.translation.z *= scale


def build_kept(path, archive, scale, triangles, groups, marker):
    data = read(archive.extract('meshes/' + path.replace('\\', '/')))
    root = data.roots[0]
    assert root.collision_object and root.collision_object.target is root
    body = root.collision_object.body
    assert body.mass == 0 and body.motion_system == 7
    scale_children(root, scale)
    geoms = [g for g in data.get_global_iterator() if isinstance(g, N.NiGeometry)]
    assert len(geoms) == 1
    transform = geoms[0].get_transform(root)
    points = [(geoms[0].data.vertices[v] * transform).as_tuple() for t in triangles for v in t]
    replace_geometry(root, geoms[0], triangles)
    body.shape = fixed_shape(groups, N.Fallout3HavokMaterial.MATSHEETMETAL)
    root.name = marker.encode()
    visual = [child.get_hash() for child in root.children]
    stream = io.BytesIO()
    data.write(stream)
    blob = stream.getvalue()
    check = read(blob).roots[0]
    rb = check.collision_object.body
    assert [child.get_hash() for child in check.children] == visual
    assert rb.mass == 0 and rb.motion_system == 7 and rb.havok_col_filter.layer == body.havok_col_filter.layer
    assert rb.shape.num_sub_shapes == len(groups)
    bounds = [math.floor(min(p[a] for p in points)) for a in range(3)]
    bounds += [math.ceil(max(p[a] for p in points)) for a in range(3)]
    return dict(marker=marker, bounds=bounds, blob=blob, triangles=len(triangles))


def build(spec, archive):
    base, low, name, path, *rest = spec
    scale = rest[0] if rest else 1.0
    cart = name == 'NVWoodCart'
    pole = name.startswith('UtilityPole')
    animated = pole and name.endswith('NV')
    tall = pole or name.startswith('StreetLight')
    barrier = name == 'RoadBlock01' or name.startswith('dlc04boardwalkbarricade')
    crossing = name.startswith('RRSign')
    wood = cart or pole or name == 'RoadBlock01'
    mass = (20.0 if name == 'RoadBlock01' else 12.0) if barrier else (260.0 if 'Single02' in name else 180.0) if pole else 120.0 if tall else ARM_MASS if crossing else 90.0 if cart else MASS
    data = read(archive.extract('meshes/' + path.replace('\\', '/')))
    root = data.roots[0]
    assert root.rotation.is_identity() and root.scale == 1 and root.translation.as_tuple() == (0, 0, 0)
    source_collision_node = ''
    if animated:
        owners = [o for o in data.get_global_iterator()
            if isinstance(o, N.NiAVObject) and o.collision_object]
        assert not root.collision_object and len(owners) == 1
        source_collision_node = owners[0].name.decode()
        freeze_wires(root)
    assert not root.controller
    if barrier or crossing:
        assert root.collision_object and root.collision_object.target is root
    if scale != 1.0:
        mass = float(round(mass * scale ** 3))
        scale_children(root, scale)
    if tall:
        #the second streetlamp has a separate fixed glass body below its root.
        for obj in data.get_global_iterator():
            if isinstance(obj, N.NiAVObject) and obj is not root:
                obj.collision_object = None
    marker = 'DrvRoadside' + name
    source_marker = root.name.decode()
    groups = [] if barrier else [[] for _ in range(6)] if crossing else [[], []]
    split = [[], []]
    materials = []
    all_points = []
    mesh = []
    trimmed = 0
    triangles = 0
    heights = [(v * g.get_transform(root)).z for g in data.get_global_iterator() if isinstance(g, N.NiGeometry) for v in g.data.vertices]
    height = max(heights) - min(heights)
    for geom in data.get_global_iterator():
        if not isinstance(geom, N.NiGeometry):
            continue
        assert not geom.skin_instance and not geom.controller
        if pole:
            assert geom.get_transform(root).is_identity()
            #the stock pole extends 167 units underground; the detached piece breaks at grade.
            for v in geom.data.vertices:
                if v.z < 0.5:
                    v.z = 0.5
                    trimmed += 1
            set_bound(geom.data)
        points = [(v * geom.get_transform(root)).as_tuple() for v in geom.data.vertices]
        all_points.extend(points)
        mesh.extend([[points[v] for v in t] for t in geom.data.get_triangles()])
        triangles += len(geom.data.get_triangles())
        for part in components(geom.data):
            used = sorted({v for t in part for v in t})
            ps = np.array([points[v] for v in used])
            if crossing:
                top = ps[:, 2].max()
                #the mast spans the full height and the gate arm reaches past the mechanism
                group = 4 if np.ptp(ps[:, 2]) > 90 else CROSSING_ARM if ps[:, 0].min() > 40 else int(np.searchsorted(CROSSING_TOPS, (ps[:, 2].min() + top) / 2))
                groups[group].extend(ps)
                split[group == CROSSING_ARM].extend(part)
            elif barrier:
                if np.ptp(ps[:, 0]) > 100 and np.ptp(ps[:, 2]) > 70:
                    #the connected metal arch needs separate legs and crown, not a solid sheet.
                    part_mesh = np.array([[points[v] for v in t] for t in part])
                    left, right = ps[:, 0].min(), ps[:, 0].max()
                    cuts = (left-.01, left+16, right-16, right+.01)
                    groups.extend(clipped_points(part_mesh, a, b) for a,b in zip(cuts,cuts[1:]))
                else:
                    groups.append(ps)
            else:
                #the connected post spans the full height; face/back/lettering belong to the plate.
                group = 0 if np.ptp(ps[:, 2]) > POST_SPAN * height else 1
                groups[group].extend(ps)
    kept = None
    strike_box = [0.0] * 6
    if crossing:
        geoms = [g for g in data.get_global_iterator() if isinstance(g, N.NiGeometry)]
        assert len(geoms) == 1 and split[0] and split[1]
        all_points = [points[v] for t in split[1] for v in t]
        triangles = len(split[1])
        lo, hi = np.min(all_points, axis=0) / scale - STRIKE_MARGIN, np.max(all_points, axis=0) / scale + STRIKE_MARGIN
        strike_box = [float(round(c, 2)) for c in (*lo, *hi)]
        kept = build_kept(path, archive, scale, split[0], groups[:CROSSING_ARM], 'DrvRoadside' + KEPT_NAME(name))
        kept.update(low=f'{KEPT[name]:06X}', name=KEPT_NAME(name))
        replace_geometry(root, geoms[0], split[1])
        groups = [groups[CROSSING_ARM]]
    visual = [child.get_hash() for child in root.children]
    if tall:
        #slice crossing triangles, not just vertices: long post faces need support at each seam.
        mesh = np.array(mesh)[:, :, [2, 1, 0]]
        cuts = (0.5, 90, 300, 460, float(mesh[:, :, 0].max()) + 0.01)
        groups = [clipped_points(mesh, a, b)[:, [2, 1, 0]] for a, b in zip(cuts, cuts[1:])]
    if cart:
        ps = np.array(all_points)
        axis = int(np.argmax(np.ptp(ps, axis=0)[:2]))
        cuts = np.linspace(ps[:, axis].min(), ps[:, axis].max(), 5)
        groups = [ps[(ps[:, axis] >= cuts[i]-1) & (ps[:, axis] <= cuts[i+1]+1)] for i in range(4)]
    shapes, properties = [], []
    for group in groups:
        ps = np.unique(np.array(group), axis=0)
        #do not give buried post tips a ground-penetrating support shape.
        if not cart and not barrier:
            ps[:, 2] = np.maximum(ps[:, 2], 0.5)
        ps /= 7.0
        if tall or barrier or crossing:
            vertices, hull = fit(ps)
        else:
            hull = ConvexHull(ps)
            vertices = ps[hull.vertices]
            hull = ConvexHull(vertices)
        material = N.Fallout3HavokMaterial.MATWOOD if wood else N.Fallout3HavokMaterial.MATSHEETMETAL
        shapes.append(shape_for(vertices, hull, material))
        volume, center_of, tensor = mass_properties(vertices, hull)
        properties.append((volume, center_of, tensor))
    compound = N.bhkListShape()
    compound.material.material = material
    compound.num_sub_shapes = compound.num_unknown_ints = len(shapes)
    compound.sub_shapes.update_size()
    compound.unknown_ints.update_size()
    for i, shape in enumerate(shapes):
        compound.sub_shapes[i] = shape
    donor = load(ROOT / 'mod/meshes/drivables/clutter/jerry_can.nif')
    body = box_body(donor.roots[0].collision_object.body, mass, (1, 1, 1))
    body.shape = compound
    total = sum(p[0] for p in properties)
    center = sum(m * c for m, c, _ in properties) / total
    inertia = np.zeros((3, 3))
    for m, c, tensor in properties:
        delta = c - center
        inertia += tensor + m * (np.dot(delta, delta) * np.eye(3) - np.outer(delta, delta))
    inertia *= mass / total
    assert np.linalg.eigvalsh(inertia).min() > 0
    body.center.x, body.center.y, body.center.z = center
    for row in range(3):
        for col in range(3):
            setattr(body.inertia, f'm_{row+1}{col+1}', inertia[row, col])
    body.friction = 0.7
    body.restitution = 0.04
    body.linear_damping = 0.08
    body.angular_damping = 0.25
    body.havok_col_filter.flags_and_part_number = 0x40
    body.havok_col_filter_copy.flags_and_part_number = 0x40
    root.name = marker.encode()
    root.flags = 15  #app-culled until the original/replacement handoff, not a render-frustum flag
    for extra in root.get_extra_datas():
        if isinstance(extra, N.BSXFlags):
            extra.integer_data = 2 | 64 | 256
    collision = N.bhkCollisionObject()
    collision.target = root
    collision.flags = 13
    collision.body = body
    root.collision_object = collision
    assert [child.get_hash() for child in root.children] == visual
    stream = io.BytesIO()
    data.write(stream)
    blob = stream.getvalue()
    check = read(blob)
    assert [child.get_hash() for child in check.roots[0].children] == visual
    rb = check.roots[0].collision_object.body
    assert sum(isinstance(o, N.bhkRigidBody) for o in check.get_global_iterator()) == 1
    assert not any(isinstance(o, N.NiTimeController) for o in check.get_global_iterator())
    assert rb.mass == mass and rb.motion_system == 4 and rb.quality_type == 3
    assert rb.num_constraints == 0 and rb.havok_col_filter.layer == 10
    assert rb.shape.num_sub_shapes == len(groups) and check.roots[0].flags & 1
    bounds = [math.floor(min(p[a] for p in all_points)) for a in range(3)]
    bounds += [math.ceil(max(p[a] for p in all_points)) for a in range(3)]
    extent = math.ceil(max(math.sqrt(sum(c*c for c in p)) for p in all_points))
    return blob, kept, dict(base=f'{base:08X}', prop=f'{low:06X}', name=name, strike_box=strike_box,
        kept=kept and {k: kept[k] for k in ('low', 'name', 'marker', 'bounds')},
        source=path, source_marker=source_marker, source_collision_node=source_collision_node,
        marker=marker, bounds=bounds, extent=extent, scale=scale,
        mass=mass, wood=wood, placed_only=tall or barrier or crossing, small_barrier=barrier,
        frozen_wires=animated, trimmed_buried_vertices=trimmed,
        speed_fraction=.18 if pole else .25 if tall else .35 if cart else .65,
        speed_cap=3.5 if pole else 5.0 if tall else 7.0 if cart or barrier else 12.0,
        center_havok=center.tolist(), inertia_havok=inertia.tolist(),
        triangles=triangles, hull_vertices=[s.num_vertices for s in shapes])


def add_records(manifest, reports):
    def add(signature, low, marker, bounds, name, extra):
        group = next(g for g in manifest['groups'] if g['signature'] == signature)
        form = f'{0x01000000 | int(low, 16):08X}'
        record = dict(signature=signature, form_id=form, flags='00000000',
            revision='00000000', version=15, unknown=0, editor_id=marker,
            subrecords=[
                dict(type='EDID', text=marker+'\0'),
                dict(type='OBND', hex=struct.pack('<6h', *bounds).hex()),
                dict(type='MODL', text='drivables\\roadside\\'+name+'.nif\0')] + extra)
        existing = next((r for r in manifest_records(manifest) if r['form_id'] == form), None)
        if existing:
            assert existing.get('editor_id') == marker, 'FormID already owned'
            existing.update(record)
        else:
            group['records'].append(record)
        group['records'].sort(key=lambda r: int(r['form_id'], 16))
    for report in reports:
        add('MSTT', report['prop'], report['marker'], report['bounds'], report['name'], [dict(type='DATA', text='\0')])
        if report['kept']:
            kept = report['kept']
            add('STAT', kept['low'], kept['marker'], kept['bounds'], kept['name'], [])
    update_metadata(manifest)


def outputs():
    archive = BSAReader(str(BSA))
    reports = []
    result = {}
    for spec in SPECS:
        blob, kept, report = build(spec, archive)
        reports.append(report)
        result[OUTPUT / (report['name']+'.nif')] = blob
        if kept:
            result[OUTPUT / (kept['name']+'.nif')] = kept['blob']
    lines = ['#pragma once', '', 'namespace Drivables::RoadsideSigns', '{',
        '\tstruct Profile { unsigned baseID, propLow; const char* sourcePath; const char* sourceMarker; const char* sourceCollisionNode; const char* marker; const char* path; bool wood, placedOnly; float mass, speedFraction, speedCap, extent, scale; unsigned keptLow; const char* keptMarker; const char* keptPath; float strikeBox[6]; };',
        '\tinline constexpr Profile profiles[] = {']
    for r in reports:
        literal = lambda s: json.dumps(s)
        lines.append(f'\t\t{{0x{r["base"]}, 0x{r["prop"]}, {literal(r["source"])}, '
            f'{literal(r["source_marker"])}, {literal(r["source_collision_node"])}, {literal(r["marker"])}, '
            f'{literal("drivables"+chr(92)+"roadside"+chr(92)+r["name"]+".nif")}, {str(r["wood"]).lower()}, '
            f'{str(r["placed_only"]).lower()}, {r["mass"]}f, {r["speed_fraction"]}f, {r["speed_cap"]}f, {r["extent"]}.0f, {r["scale"]}f, '
            f'0x{r["kept"]["low"] if r["kept"] else "000000"}, {literal(r["kept"]["marker"] if r["kept"] else "")}, '
            f'{literal("drivables"+chr(92)+"roadside"+chr(92)+r["kept"]["name"]+".nif" if r["kept"] else "")}, '
            f'{{{", ".join(f"{c}f" for c in r["strike_box"])}}}}},')
    lines += ['\t};', '}', '']
    result[HEADER] = '\n'.join(lines).encode()
    result[REPORT] = (json.dumps(reports, indent=2)+'\n').encode()
    return result, reports


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--records', action='store_true')
    args = parser.parse_args()
    files, reports = outputs()
    for path, blob in files.items():
        if args.check:
            assert path.read_bytes() == blob, f'{path} is stale'
        else:
            write_atomic(path, blob)
    if args.records:
        before = DEFAULT_MANIFEST.read_bytes()
        manifest = json.loads(before)
        add_records(manifest, reports)
        if args.check:
            assert manifest == json.loads(before)
        else:
            assert DEFAULT_MANIFEST.read_bytes() == before, 'manifest changed; retry'
            write_atomic(DEFAULT_MANIFEST, (json.dumps(manifest, indent='\t')+'\n').encode())
    print('roadside props: five signs, cart, three streetlamps, four single utility poles, four small barriers, the railway crossing gate arm with its kept signal and the radiation sign')
