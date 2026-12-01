"""Fit live instruments without rebuilding road cabins or changing driver poses."""
import argparse
import io
import json
import math
from pathlib import Path
from texture_finish import finish
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter
from build_corvega_instruments import cap, components, properties as corvega_properties
from build_boat02 import geometry, box, private_shader
from build_small_plane_cockpit import face
from build_vehicle_onebody import copy_vertex_data, new_shape
from build_vertibird_onebody import load, find, make_node
from pyffi.formats.nif import NifFormat as N
from fleet_instrument_profiles import CARS, BLANK_CAPS, PANELS, FORMULA, FORMULA_NEEDLES, FORMULA_MARKS, BUGGY_MARKS

ROOT = Path(__file__).resolve().parents[1]
TEXTURES = ROOT/'mod/textures/drivables/road_instruments'
MAXIMUM = dict(Speed=120, Rpm=9000, Fuel=1, Condition=1, Throttle=1)


def kind(name):
    return next(k for k in MAXIMUM if name.startswith(k))


def properties(texture, decal=False):
    props = corvega_properties(texture, decal)
    shader = next(p for p in props if isinstance(p, N.BSShaderPPLightingProperty))
    for i in (0, 1):
        shader.texture_set.textures[i] = shader.texture_set.textures[i].replace(b'corvega_instruments', b'road_instruments')
    return props


def textures():
    TEXTURES.mkdir(parents=True, exist_ok=True)
    font = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf', 18)
    small = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf', 15)
    labels = dict(Speed=('MPH', [(i*5, str(i*20)) for i in range(7)]),
                  Rpm=('RPM\nx1000', [(0, '0'), (10, '3'), (20, '6'), (30, '9')]),
                  Fuel=('FUEL', [(0, 'E'), (15, '1/2'), (30, 'F')]),
                  Condition=('COND', [(0, '0'), (15, '50'), (30, '100')]),
                  Throttle=('THR %', [(0, '0'), (15, '50'), (30, '100')]))
    for name, (label, marks) in labels.items():
        for style in (('dark',) if name in ('Condition', 'Throttle') else ('dark', 'light', 'pod')):
            im = Image.new('RGBA', (256, 256), (17, 19, 18, 255) if style == 'pod' else (0, 0, 0, 0))
            d = ImageDraw.Draw(im)
            ink = (30, 32, 29, 255) if style == 'dark' else (218, 208, 172, 255)
            for tick in range(31):
                a = math.radians(-135+tick*9)
                def pt(r): return (128+r*math.sin(a), 128-r*math.cos(a))
                d.line((pt(111), pt(96 if tick%5 == 0 else 104)), fill=ink, width=3)
            for tick, text in marks:
                a = math.radians(-135+tick*9)
                d.text((128+72*math.sin(a), 128-72*math.cos(a)), text, font=font, anchor='mm', fill=ink)
            d.text((128, 177), label, font=small, anchor='mm', fill=ink)
            d.ellipse((123, 123, 133, 133), fill=ink)
            im.save(TEXTURES/f'{name.lower()}_{style}.dds')
    for name, colour in [('needle', (211, 77, 39)), ('housing', (44, 46, 43))]:
        Image.new('RGB', (4, 4), colour).save(TEXTURES/f'{name}.dds')
    Image.new('RGBA', (4, 4), (128, 128, 255, 0)).save(TEXTURES/'flat_n.dds')


def world_points(source, root):
    matrix = np.array(source.get_transform(root).as_list())
    return np.array([v.as_list() for v in source.data.vertices])@matrix[:3, :3]+matrix[3, :3]


def basis_from_normal(x):
    x = np.asarray(x, dtype=float)
    x /= np.linalg.norm(x)
    if x[0] < 0: x = -x
    up = np.array([0., 0., 1.])-x*x[2]
    up /= np.linalg.norm(up)
    return np.array([x, np.cross(up, x), up])


def plane(source, root, component, front=False):
    verts = world_points(source, root)
    triangles = components(source.data)[component]
    if front:
        triangles = [t for t in triangles if abs(np.cross(verts[t[1]]-verts[t[0]], verts[t[2]]-verts[t[0]])[0])
                     > .97*np.linalg.norm(np.cross(verts[t[1]]-verts[t[0]], verts[t[2]]-verts[t[0]]))]
    ids = sorted({i for t in triangles for i in t})
    points = verts[ids]
    centre = (points.min(0)+points.max(0))/2
    _, _, axes = np.linalg.svd(points-centre)
    basis = basis_from_normal(axes[-1])
    local = (points-centre)@basis.T
    radius = min(np.ptp(local[:, 1]), np.ptp(local[:, 2]))/2
    return centre, basis, radius, ids, local


def node_world(root, name, centre, basis):
    parent = find(root, 'Body')
    assert isinstance(parent, N.NiNode)
    transform = np.eye(4)
    transform[:3, :3], transform[3, :3] = basis, centre
    transform = transform@np.linalg.inv(np.array(parent.get_transform(root).as_list()))
    node = make_node(name, transform[3, :3])
    for i in range(3):
        for j in range(3):
            setattr(node.rotation, f'm_{i+1}{j+1}', transform[i, j])
    parent.add_child(node)
    return node


def casing(name, radius):
    points = [(x, -radius*math.sin(i*math.tau/48), radius*math.cos(i*math.tau/48)) for x in (0, 1.2) for i in range(48)]
    triangles = []
    for i in range(48):
        j = (i+1)%48
        triangles.extend([(i, j+48, i+48), (i, j, j+48)])
    return geometry(name, points, triangles, properties('housing'))


def dial(root, car, name, centre, basis, radius, style=None, maximum=None, start=-135, sweep=270, units='kMph', needle=None):
    prefix = 'Road'+car+'_'+name
    mount = node_world(root, prefix+'Mount', centre, basis)
    if style:
        if style == 'pod':
            mount.add_child(face(prefix+'Rim', radius*1.08, properties('housing')))
            housing = casing(prefix+'Housing', radius*1.08)
            mount.add_child(housing)
        surface = face(prefix+'Face', radius, properties(kind(name).lower()+'_'+style, style != 'pod'))
        surface.translation.x = -.015
        mount.add_child(surface)
    pivot = make_node(prefix, (0, 0, 0))
    pivot.flags |= 1
    if needle is None:
        needle = geometry(prefix+'Needle', [(-.05, -radius*.022, -radius*.08), (-.05, 0, radius*.86), (-.05, radius*.022, -radius*.08)], [(0, 1, 2)], properties('needle'))
    pivot.add_child(needle)
    mount.add_child(pivot)
    return dict(node=prefix, reading=kind(name), maximum=MAXIMUM[kind(name)] if maximum is None else maximum,
                start=float(start), sweep=float(sweep), units=units, centre=np.asarray(centre).tolist(), radius=float(radius))


def panel_hit(source, root, y, z, xmin):
    v = world_points(source, root)
    hits = []
    for t in source.data.get_triangles():
        p = v[list(t)]
        m = np.vstack((p[:, 1:].T, np.ones(3)))
        if abs(np.linalg.det(m)) < 1e-7: continue
        w = np.linalg.solve(m, [y, z, 1])
        n = np.cross(p[1]-p[0], p[2]-p[0])
        if w.min() < -1e-5 or abs(n[0])/np.linalg.norm(n) < .7: continue
        x = w@p[:, 0]
        if x > xmin: hits.append((x, n))
    assert hits, (source.name, y, z)
    x, normal = min(hits, key=lambda h: h[0])
    return np.array([x, y, z]), basis_from_normal(normal)


def subset(source, triangles):
    ids = sorted({i for t in triangles for i in t})
    remap = {old: i for i, old in enumerate(ids)}
    return copy_vertex_data(source.data, ids, [tuple(remap[i] for i in t) for t in triangles]), ids


def buggy(root, car):
    source = find(root, 'BuggyBodyLights')
    assert source.skin_instance is None
    connected = components(source.data)
    removed = set()
    result = []
    for name, face_part, needle_part, maximum in [('Speed', 4, 9, 200), ('Rpm', 5, 8, 6000)]:
        centre, basis, radius, face_ids, face_local = plane(source, root, face_part)
        uv = np.array([source.data.uv_sets[0][i].as_list() for i in face_ids])
        fit = np.linalg.lstsq(np.c_[face_local[:, 1:], np.ones(len(face_ids))], uv, rcond=None)[0]
        lo, hi = uv.min(0), uv.max(0)
        marks = []
        for i, mark in enumerate(BUGGY_MARKS[name]):
            y, z = ((lo+(hi-lo)*mark)-fit[2])@np.linalg.inv(fit[:2])
            value = 10+i*20 if name == 'Speed' else i*1000
            marks.append([value, math.degrees(math.atan2(-y, z))])
        if name == 'Speed':
            marks = [[0, marks[0][1]-(marks[1][1]-marks[0][1])/2]]+marks+[[200, marks[-1][1]+(marks[-1][1]-marks[-2][1])/2]]
        data, ids = subset(source, connected[needle_part])
        points = (world_points(source, root)[ids]-centre)@basis.T
        for v, p in zip(data.vertices, points): v.x, v.y, v.z = p
        matrix = np.array(source.get_transform(root).as_list())[:3, :3]@basis.T
        for normal in data.normals:
            normal.x, normal.y, normal.z = np.array(normal.as_list())@matrix
        data.update_center_radius()
        shape = new_shape(source, 'Road'+car+'_'+name+'Needle', data)
        shape.scale = min(1, radius*.94/np.linalg.norm(points[:, 1:], axis=1).max())
        for i, prop in enumerate(shape.properties):
            if isinstance(prop, N.BSShaderPPLightingProperty): shape.properties[i] = private_shader(prop)
        shape.update_tangent_space()
        result.append(dial(root, car, name, centre, basis, radius, maximum=maximum, start=-140 if name == 'Speed' else -130,
                           sweep=280 if name == 'Speed' else 260, units='kKmh', needle=shape))
        result[-1]['marks'] = marks
        result[-1]['start'], result[-1]['sweep'] = marks[0][1], marks[-1][1]-marks[0][1]
        removed.update(connected[needle_part])
    source.data, _ = subset(source, [t for t in source.data.get_triangles() if t not in removed])
    source.update_tangent_space()
    return result


def formula(root, car):
    source = find(root, 'FormulaInterior')
    shader = next(p for p in source.properties if isinstance(p, N.BSShaderPPLightingProperty))
    original = ROOT/'mod/textures/drivables/formula_interior_d.dds'
    im = Image.open(original).convert('RGB')
    result = []
    for name, component, maximum, hub, low, high in FORMULA:
        centre, basis, radius, ids, local = plane(source, root, component)
        uv = np.array([source.data.uv_sets[0][i].as_list() for i in ids])
        fit = np.linalg.lstsq(np.c_[local[:, 1:], np.ones(len(ids))], uv, rcond=None)[0]
        lo, hi = uv.min(0), uv.max(0)
        def position(p): return ((lo+(hi-lo)*p)-fit[2])@np.linalg.inv(fit[:2])
        hub_pos = position(hub)
        centre += hub_pos@basis[1:]
        def angle(p):
            y, z = position(p)-hub_pos
            return math.degrees(math.atan2(-y, z))
        start, end = angle(low), angle(high)
        sweep = (end-start)%360
        assert 170 < sweep < 245, (name, start, sweep)
        radius = min(np.linalg.norm(position(low)-hub_pos), np.linalg.norm(position(high)-hub_pos))
        entry = dial(root, car, name, centre-basis[0]*.025, basis, radius, maximum=maximum, start=start, sweep=sweep, units='kKmh')
        if component in FORMULA_MARKS:
            entry['marks'] = [[i*(1000 if name.startswith('Rpm') else 20), angle(p)] for i, p in enumerate(FORMULA_MARKS[component])]
        entry.update(component=component, hub_uv=(lo+(hi-lo)*hub).tolist(), low_uv=(lo+(hi-lo)*low).tolist(), high_uv=(lo+(hi-lo)*high).tolist())
        result.append(entry)
        pixels = np.array(im)
        coords = [(lo+(hi-lo)*p)*im.size for p in FORMULA_NEEDLES[component]]
        mask = Image.new('L', im.size)
        draw = ImageDraw.Draw(mask)
        if component in (55, 58, 59):
            draw.line([tuple(p) for p in coords], fill=255, width=6)
            select = np.array(mask)>0
            select &= (pixels[:, :, 0].astype(float)>pixels[:, :, 1]*1.35+15)
            pixels[select] = (0, 0, 0)
            hub_pixel = (lo+(hi-lo)*hub)*im.size
            yy, xx = np.indices(select.shape)
            hub_mask = select & ((xx-hub_pixel[0])**2+(yy-hub_pixel[1])**2 < ((hi-lo)[0]*im.width*.072)**2)
            pixels[hub_mask] = (215, 218, 211)
        else:
            draw.polygon([tuple(p) for p in coords], fill=255)
            if component == 57:
                line = Image.new('L', im.size)
                points = [(lo+(hi-lo)*p)*im.size for p in [(.51,.64),(.64,.19)]]
                ImageDraw.Draw(line).line([tuple(p) for p in points], fill=255, width=7)
                red = (pixels[:,:,0].astype(float)>pixels[:,:,1]*1.2+12) & (np.array(line)>0)
                mask_array = np.array(mask);mask_array[red] = 255;mask = Image.fromarray(mask_array)
            mask = mask.filter(ImageFilter.MaxFilter(3))
            select = np.array(mask)>0
            if component == 60:
                pixels[select] = (0, 0, 0)
            else:
                from scipy.ndimage import distance_transform_edt, gaussian_filter
                _, nearest = distance_transform_edt(select, return_indices=True)
                restored = pixels[tuple(nearest)].astype(float)
                restored = gaussian_filter(restored, sigma=(1.2,1.2,0))
                pixels[select] = restored[select].astype('uint8')
                bounds = ((.596,.135),(.686,.231)) if component == 57 else ((.774,.280),(.850,.388))
                low_pixel, high_pixel = [(lo+(hi-lo)*p)*im.size for p in bounds]
                x0,y0 = np.floor(low_pixel).astype(int);x1,y1 = np.ceil(high_pixel).astype(int)
                original_pixels = np.array(Image.open(original).convert('RGB'))
                region = original_pixels[y0:y1,x0:x1]
                keep = np.ones(region.shape[:2], dtype=bool)
                if component == 57:
                    keep &= region[:,:,0].astype(float) <= region[:,:,1]*1.2+12
                pixels[y0:y1,x0:x1][keep] = region[keep]
        im = Image.fromarray(pixels)
    im.save(TEXTURES/'formula_faces.dds')
    finish(TEXTURES/'formula_faces.dds', 'dxt1')
    shader = private_shader(shader)
    ts = N.BSShaderTextureSet();ts.deepcopy(shader.texture_set);shader.texture_set = ts
    ts.textures[0] = b'textures\\drivables\\road_instruments\\formula_faces.dds'
    for i, prop in enumerate(source.properties):
        if isinstance(prop, N.BSShaderPPLightingProperty): source.properties[i] = shader
    return result


def install(root, car):
    if find(root, 'Road'+car+'_Speed'): return None
    if car == 'buggy': return buggy(root, car)
    if car == 'formula': return formula(root, car)
    result = []
    if car in BLANK_CAPS:
        shape, specs = BLANK_CAPS[car]
        source = find(root, shape)
        for name, component in specs:
            if car == 'hotrod':
                centre, basis, radius, _, local = plane(source, root, component, True)
                centre += basis[0]*(local[:, 0].min()-.025)
                radius *= .86
            else:
                centre, basis, radius = cap(source, components(source.data)[component])
                matrix = np.array(source.get_transform(root).as_list())
                centre = centre@matrix[:3, :3]+matrix[3, :3]
                basis = basis@matrix[:3, :3]
                centre -= basis[0]*.03
            result.append(dial(root, car, name, centre, basis, radius, 'dark' if car == 'hotrod' else 'light'))
    elif car in PANELS:
        source_name, positions, radius = PANELS[car]
        source = find(root, source_name)
        for name, (y, z) in zip(('Speed', 'Rpm', 'Fuel'), positions):
            centre, basis = panel_hit(source, root, y, z, 55 if car == 'patrol_car' else 0)
            result.append(dial(root, car, name, centre-basis[0]*.3, basis, radius, 'pod'))
    elif car == 'golf_cart':
        basis = basis_from_normal([.8, 0, -.6])
        for name, y in [('Speed', 20), ('Rpm', 29), ('Fuel', 11)]:
            centre = np.array([17., y, 76.])
            result.append(dial(root, car, name, centre, basis, 3.5, 'pod'))
        bracket = node_world(root, 'Roadgolf_cart_Bracket', [21, 20, 72], np.eye(3))
        bracket.add_child(box('Roadgolf_cart_Support', (0, 0, 0), (1.5, 13, 3.5), properties('housing')))
    elif car == 'interceptor':
        for name, centre, normal, radius in [('Speed', [56.45, -41.813, 73.133], [1, 0, 0], 3.45),
                ('Rpm', [43.9005, -25.68586, 73.53918], [.965, 0, -.262], 4.0),
                ('Fuel', [56.4, -30.311, 73.133], [1, 0, 0], 3.45)]:
            result.append(dial(root, car, name, np.array(centre), basis_from_normal(normal), radius, 'dark'))
    assert result, car
    return result


def header(rigs):
    lines = []
    for car in CARS:
        lines.append('\t\t{ "'+car+'", {')
        for d in rigs[car]:
            marks = d.get('marks', [])
            calibration = '{'+', '.join('{%.7ff, %.7ff}' % tuple(p) for p in marks)+'}'
            lines.append('\t\t\t{ "%s", k%s, %.7ff, %.7ff, %.7ff, DashboardPolicy::%s, %s, %d },' %
                         (d['node'], d['reading'], d['maximum'], d['start'], d['sweep'], d['units'], calibration, len(marks)))
        lines.append('\t\t} },')
    return '\n'.join(lines)+'\n'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--before', type=Path)
    parser.add_argument('--output', type=Path, default=ROOT/'mod/meshes/drivables')
    parser.add_argument('--manifest', type=Path, default=ROOT/'tools/fleet_instrument_calibration.json')
    args = parser.parse_args()
    textures()
    rigs = json.loads(args.manifest.read_text()) if args.manifest.exists() else {}
    for car in CARS:
        path = ROOT/f'mod/meshes/drivables/{car}/{car}_onebody.nif'
        source = args.before/f'{car}_onebody.nif' if args.before else path
        model = load(source)
        fitted = install(model.roots[0], car)
        if fitted is not None: rigs[car] = fitted
        out = args.output/car/f'{car}_onebody.nif'
        out.parent.mkdir(parents=True, exist_ok=True)
        stream = io.BytesIO();model.write(stream);out.write_bytes(stream.getvalue())
        print(car, 'installed' if fitted else 'already fitted', flush=True)
    args.manifest.write_text(json.dumps(rigs, indent=2))
    (ROOT/'drivables/RoadInstrumentRigs.inl').write_text(header(rigs))


if __name__ == '__main__':
    main()
