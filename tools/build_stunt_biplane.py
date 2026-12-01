"""Rig the Rusty Old Biplane as a flyable single-engine tail-dragger.

usage: PYTHONHASHSEED=0 python3 tools/build_stunt_biplane.py
reads the part dump the blender parts stage leaves in assets/work/stunt-biplanes/rusty and writes
rusty_biplane_onebody.nif, rusty_biplane_wreck.nif and build_report.json. the dump is the parked display
frame, this levels the thrust line onto +x about the main wheels' contact line, so the plane rests
tail-down on its three wheels at the measured pitch.
"""
import io
import json
import math
import time
from pathlib import Path

if not hasattr(time, 'clock'):
    time.clock = time.perf_counter
import numpy as np
from PIL import Image, ImageDraw
from scipy.spatial import ConvexHull
from pyffi.formats.nif import NifFormat as N
from bsa_archive import BSAReader
from build_vertibird_onebody import load, find, make_node
from build_boat02 import private_shader
from build_small_plane import hinge
from build_b29 import split_polygon, blur_disc, fitted_hulls, geometry_bounds, strip_effects
from build_vertibird_wash import node as fx_node
from build_small_plane_effects import system as fx_system, extra as fx_extra

ROOT = Path(__file__).resolve().parents[1]
PARTS = ROOT / 'assets/work/stunt-biplanes/rusty/rusty_biplane_parts.npz'
OUT = ROOT / 'mod/meshes/drivables/stunt_biplanes'
RIG = ROOT / 'mod/meshes/drivables/b29/b29_onebody.nif'
BSA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa')
VERTIBIRD = r'meshes\vehicles\vertibirdencount01.nif'
TEXTURES = (b'textures\\drivables\\stunt_biplanes\\rusty_biplane_d.dds',
            b'textures\\drivables\\stunt_biplanes\\rusty_biplane_n.dds')
UNITS = 70.0

BODY, GLASS, FIN, UPPER = 'main_body.003_Baked', 'Material.002', 'tail_Baked', 'upper_wing_Baked'
SPINNER, BLADES = 'Propeller_base_Baked', 'Propeller_Baked'
MAIN_WHEELS, MAIN_GEAR, TAIL_WHEEL = 'front_wheels_Baked', 'front_wheels_support_Baked', 'back_wheel_Baked'
WING_PARTS = (UPPER, 'upper_wing_detail_Baked', 'lower_wing_detail_Baked', 'Detail_Wing_Baked')
STRUT_PARTS = ('support_Baked', 'support_2_Baked', 'Cables_Baked')
TAIL_PARTS = (FIN, 'tail_connection_Baked')

#ailerons start outboard of the interplane strut fittings at |y| 199.7
AILERON_ROOT = 205.0
AILERON_CHORD = .28
RUDDER_CHORD = .38
#the lower wing's panels start where the fuselage side ends
FUSELAGE_HALF_WIDTH = 38.0
#the firewall sits this far behind the cowling's front, the wing and fuel stay aft of it
COWLING = 75.0
#the canopy bubble is see-through so the pilot shows and sees out, its flat underside is dropped
GLASS_ALPHA = .25

MASS = 900.0
#fraction of the combined mean aerodynamic chord behind its leading edge
CG_CHORD = .27
#everything except the engine, kg, the engine takes the rest so the centre of mass lands on CG_CHORD
MASSES = {'fuselage': 160, 'lower_wing': 70, 'upper_wing': 70, 'struts': 25, 'tail': 12,
          'main_gear': 40, 'tail_gear': 6, 'propeller': 30, 'pilot': 80, 'fuel': 70}
#fuselage structure per unit skin area at the tail end and at the nose, the aft truss is light
FUSELAGE_TAPER = (.5, 1.5)
#the wreck's main legs splay and the tail fork folds aft, radians, and it rests on them
WRECK_SPLAY = .6
WRECK_TAIL_FOLD = .9

#the donor pilot pose, posed eye less pelvis and pelvis less actor origin
EYE_FROM_PELVIS = np.array((38.09, 0.0, 44.42))
PELVIS_FROM_SEAT = 74.2
#first-person eye below the canopy crown and ahead of its peak
EYE_BELOW_CROWN = 11.0
EYE_AHEAD_OF_CROWN = 4.0
#left of the lower wingtip by a stride
EXIT_SIDE = 380.0

PROP_BASIS = np.array([[0.0, 0.0, -1.0], [0.0, 1.0, 0.0], [1.0, 0.0, 0.0]])


class Part:
    """corner rows x y z nx ny nz u v and index triangles"""

    def __init__(self, rows, tris):
        self.rows, self.tris = np.asarray(rows, dtype=float), np.asarray(tris, dtype=np.int64).reshape(-1, 3)

    @property
    def pos(self):
        return self.rows[:, :3]

    def used(self):
        return self.pos[np.unique(self.tris)]

    def subset(self, mask):
        return Part(self.rows, self.tris[mask]).compact()

    def compact(self):
        ids, inverse = np.unique(self.tris, return_inverse=True)
        return Part(self.rows[ids], inverse.reshape(-1, 3))

    def centroids(self):
        return self.pos[self.tris].mean(1)

    def areas(self):
        p = self.pos[self.tris]
        return np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1) * .5

    def components(self):
        key = {}
        ids = np.array([key.setdefault(tuple(v), len(key)) for v in np.round(self.pos, 3)])
        parent = list(range(len(key)))

        def root(a):
            while parent[a] != a:
                parent[a] = parent[parent[a]]
                a = parent[a]
            return a
        for a, b, c in ids[self.tris]:
            parent[root(a)] = root(b)
            parent[root(c)] = root(b)
        labels = np.array([root(ids[t[0]]) for t in self.tris])
        groups = [self.subset(labels == label) for label in np.unique(labels)]
        return sorted(groups, key=lambda g: (-len(g.tris), tuple(np.round(g.used().mean(0), 3))))

    def transformed(self, rotation, origin=(0, 0, 0), pivot=(0, 0, 0)):
        rows = self.rows.copy()
        rows[:, :3] = (self.pos - pivot) @ rotation.T + origin
        rows[:, 3:6] = self.rows[:, 3:6] @ rotation.T
        return Part(rows, self.tris)


def merge(parts):
    rows, tris, base = [], [], 0
    for part in parts:
        rows.append(part.rows)
        tris.append(part.tris + base)
        base += len(part.rows)
    return weld(np.vstack(rows), np.vstack(tris))


def weld(rows, tris):
    keys, inverse = np.unique(np.round(rows, 5), axis=0, return_inverse=True)
    tris = inverse.reshape(-1)[tris]
    keep = (tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])
    return Part(keys, tris[keep]).compact()


def load_parts():
    data = np.load(PARTS)
    parts = {}
    for key in sorted(data.files):
        if key.endswith('|tri'):
            name = key[:-4]
            rows = np.hstack([data[name + '|pos'], data[name + '|nrm'], data[name + '|uv']])
            parts[name] = weld(rows, data[key])
    return parts, float(data['scale'][0]), int(data['source_triangles'][0])


def cut(part, regions):
    """regions [(name, [planes])] in order, plane (a, b, c, d) keeps a x + b y + c z + d >= 0, the rest is 'rest'"""
    groups, before, after = {}, part.areas().sum(), 0.0
    for tri in part.tris:
        remaining = [[part.rows[i] for i in tri]]
        for name, planes in regions:
            leftover = []
            for poly in remaining:
                for plane in planes:
                    poly, outside = split_polygon(poly, plane)
                    if len(outside) >= 3:
                        leftover.append(outside)
                    if len(poly) < 3:
                        break
                if len(poly) >= 3:
                    groups.setdefault(name, []).append(poly)
            remaining = leftover
        groups.setdefault('rest', []).extend(remaining)
    out = {}
    for name, polys in groups.items():
        rows, tris = [], []
        for poly in polys:
            for i in range(1, len(poly) - 1):
                fan = [poly[0], poly[i], poly[i + 1]]
                start = len(rows)
                rows.extend(fan)
                tris.append((start, start + 1, start + 2))
        if tris:
            out[name] = weld(np.array(rows), np.array(tris))
            after += out[name].areas().sum()
    assert abs(after - before) / before < 1e-5, (before, after)
    return out


def principal(part):
    """area-weighted centroid and principal axes of a surface"""
    weights = part.areas()
    centres = part.centroids()
    mean = (centres * weights[:, None]).sum(0) / weights.sum()
    offset = centres - mean
    values, vectors = np.linalg.eigh((offset * weights[:, None]).T @ offset / weights.sum())
    return mean, values, vectors.T


def spin_axis(part):
    #a body of revolution has one distinct principal spread, its axis
    _, values, vectors = principal(part)
    gaps = [abs(values[i] - values[(i + 1) % 3]) + abs(values[i] - values[(i + 2) % 3]) for i in range(3)]
    axis = vectors[int(np.argmax(gaps))]
    return axis if axis[0] > 0 else -axis


def rotation_y(angle):
    c, s = math.cos(angle), math.sin(angle)
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rotation_between(a, b):
    a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
    v, c = np.cross(a, b), float(np.dot(a, b))
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + k + k @ k / (1 + c)


def wheel_hub(tyre):
    low, high = tyre.used().min(0), tyre.used().max(0)
    return (low + high) * .5, float(high[2] - low[2]) * .5


def planform(part, mask=None, cell=.5):
    """rasterised top view, returns area in units^2 and the chord, leading edge per span column"""
    tris = part.pos[part.tris if mask is None else part.tris[mask]]
    low, high = tris.reshape(-1, 3).min(0)[:2] - 2, tris.reshape(-1, 3).max(0)[:2] + 2
    size = np.ceil((high - low) / cell).astype(int)
    image = Image.new('1', (int(size[0]), int(size[1])))
    draw = ImageDraw.Draw(image)
    for tri in tris:
        draw.polygon([tuple((p[:2] - low) / cell) for p in tri], fill=1)
    grid = np.array(image, dtype=bool)
    columns = grid.sum(1) * cell
    leading = np.array([low[0] + (np.nonzero(row)[0].max() + .5) * cell if row.any() else np.nan for row in grid])
    span = low[1] + (np.arange(grid.shape[0]) + .5) * cell
    return float(grid.sum()) * cell * cell, span, columns, leading


def mean_chord(span, chord, leading, cell=.5):
    """mean aerodynamic chord and its leading edge x"""
    keep = chord > 0
    chord, leading = chord[keep], leading[keep]
    area = chord.sum() * cell
    mac = float((chord ** 2).sum() * cell / area)
    return mac, float((chord * leading).sum() * cell / area)


def make_shape(part, name, offset=(0, 0, 0), basis=None, properties=(), flags=14):
    shape = N.NiTriShape()
    shape.name = name.encode()
    shape.flags = flags
    shape.scale = 1
    shape.rotation.set_identity()
    data = shape.data = N.NiTriShapeData()
    points = part.pos - np.asarray(offset, dtype=float)
    normals = part.rows[:, 3:6]
    if basis is not None:
        points, normals = points @ basis.T, normals @ basis.T
    normals = normals / np.maximum(np.linalg.norm(normals, axis=1)[:, None], 1e-9)
    assert len(points) < 65535, (name, len(points))
    data.num_vertices = len(points)
    data.has_vertices = True
    data.vertices.update_size()
    for slot, p in zip(data.vertices, points):
        slot.x, slot.y, slot.z = map(float, p)
    data.set_triangles([tuple(int(i) for i in t) for t in part.tris])
    data.has_normals = True
    data.normals.update_size()
    for slot, n in zip(data.normals, normals):
        slot.x, slot.y, slot.z = map(float, n)
    data.num_uv_sets = 1
    data.uv_sets.update_size()
    for slot, uv in zip(data.uv_sets[0], part.rows[:, 6:8]):
        slot.u, slot.v = float(uv[0]), float(1 - uv[1])
    shape.num_properties = len(properties)
    shape.properties.update_size()
    for i, prop in enumerate(properties):
        shape.properties[i] = prop
    data.update_center_radius()
    shape.update_tangent_space()
    return shape


def material(alpha=1.0):
    mat = N.NiMaterialProperty()
    mat.name = b'rusty_biplane_material'
    mat.specular_color.r = mat.specular_color.g = mat.specular_color.b = 1.0
    mat.glossiness = 8.0
    mat.alpha = alpha
    mat.emit_multi = 1.0
    return mat


def shader():
    prop = N.BSShaderPPLightingProperty()
    prop.smooth = 1
    prop.shader_type = 1
    prop.environment_map_scale = 1.0
    prop.texture_clamp_mode = 3
    prop.unknown_float_4 = 4.0
    prop.unknown_float_5 = 1.0
    prop.shader_flags.sf_specular = 1
    prop.shader_flags.sf_remappable_textures = 1
    prop.shader_flags.sf_z_buffer_test = 1
    prop.shader_flags_2.sf_2_z_buffer_write = 1
    textures = prop.texture_set = N.BSShaderTextureSet()
    textures.num_textures = 6
    textures.textures.update_size()
    textures.textures[0], textures.textures[1] = TEXTURES
    return prop


def opaque():
    return [material(), shader()]


def glass():
    blend = N.NiAlphaProperty()
    blend.flags = 4333
    blend.threshold = 0
    prop = shader()
    prop.shader_flags_2.sf_2_z_buffer_write = 0
    sides = N.NiStencilProperty()
    sides.flags = 19840
    return [blend, material(GLASS_ALPHA), prop, sides]


def level(parts):
    """the parked frame turned nose down about the main wheels' contact line until the spinner axis is level"""
    axis = spin_axis(parts[SPINNER])
    pitch = math.atan2(axis[2], axis[0])
    tyres = parts[MAIN_WHEELS].components()[:2]
    contact = np.array([np.mean([wheel_hub(t)[0][0] for t in tyres]), 0.0, 0.0])
    turn = rotation_y(pitch)
    return {name: part.transformed(turn, contact, contact) for name, part in parts.items()}, pitch, contact, axis


def measure(parts):
    m = {}
    wheels = parts[MAIN_WHEELS].components()
    tyres = sorted(wheels[:2], key=lambda t: -t.used()[:, 1].mean())
    m['main_hubs'] = [wheel_hub(t)[0] for t in tyres]
    m['main_radius'] = float(np.mean([wheel_hub(t)[1] for t in tyres]))
    m['main_wheels'] = {side: merge([w for w in wheels if np.sign(w.used()[:, 1].mean()) == sign])
                        for side, sign in ((1, 1), (2, -1))}
    gear = parts[MAIN_GEAR].components()
    axle = max(gear, key=lambda g: np.ptp(g.used()[:, 1]))
    fittings = [g for g in gear if g is not axle and np.ptp(g.used()[:, 2]) < 12]
    struts = [g for g in gear if g is not axle and not any(g is f for f in fittings)]
    assert len(fittings) == 4 and len(struts) == 4, (len(fittings), len(struts))
    halves = cut(axle, [('left', [(0, 1, 0, 0)])])
    m['main_struts'] = {1: merge([s for s in struts if s.used()[:, 1].mean() > 0] + [halves['left']]),
                        2: merge([s for s in struts if s.used()[:, 1].mean() < 0] + [halves['rest']])}
    m['fittings'] = merge(fittings)
    m['main_pivots'] = [np.mean([f.used().mean(0) for f in fittings if np.sign(f.used()[:, 1].mean()) == sign], 0)
                        for sign in (1, -1)]
    tail = parts[TAIL_WHEEL].components()
    fork = max(tail, key=lambda g: np.ptp(g.used()[:, 2]) if np.ptp(g.used()[:, 0]) < 6 else 0)
    tyre = tail[0]
    hub, radius = wheel_hub(tyre)
    m['tail_hub'], m['tail_radius'] = hub, radius
    m['tail_wheel'] = merge([g for g in tail if g is not fork])
    m['tail_fork'] = fork
    top = fork.used()[np.argmax(fork.used()[:, 2])]
    m['tail_pivot'] = np.array([hub[0], 0.0, top[2]])

    spinner, blades = parts[SPINNER], parts[BLADES]
    axis = spin_axis(spinner)
    centre = principal(spinner)[0]
    blade_centre = principal(blades)[0]
    hub = centre + axis * float(np.dot(blade_centre - centre, axis))
    m['prop_axis_residual'] = axis
    true = rotation_between(axis, np.array([1.0, 0, 0]))
    m['spinner'] = spinner.transformed(true, hub, hub)
    m['blades'] = blades.transformed(true, hub, hub)
    local = (m['blades'].pos - hub) @ PROP_BASIS.T
    m['prop_hub'] = hub
    m['blade_tip'] = float(np.hypot(local[:, 0], local[:, 1]).max())
    m['blade_plane'] = float(local[:, 2].mean())
    m['blade_count'] = len(blades.components())

    upper = parts[UPPER]
    band = upper.used()
    outer = band[np.abs(band[:, 1]) > AILERON_ROOT]
    tip = outer[np.abs(outer[:, 1]) < np.abs(band[:, 1]).max() - 25]
    trailing, leading = float(tip[:, 0].min()), float(tip[:, 0].max())
    m['aileron_hinge_x'] = trailing + AILERON_CHORD * (leading - trailing)
    near = band[np.abs(band[:, 0] - m['aileron_hinge_x']) < 4]
    m['aileron_hinge_z'] = {s: float(near[np.sign(near[:, 1]) == s][:, 2].mean()) for s in (1, -1)}
    m['upper_tip_y'] = float(np.abs(band[:, 1]).max())
    m['upper_tip_x'] = float(band[np.abs(band[:, 1]) > m['upper_tip_y'] - 6][:, 0].mean())
    m['upper_tip_z'] = float(band[np.abs(band[:, 1]) > m['upper_tip_y'] - 6][:, 2].mean())
    fin = parts[FIN].used()
    m['rudder_hinge_x'] = float(fin[:, 0].min() + RUDDER_CHORD * np.ptp(fin[:, 0]))
    m['rudder_pivot_z'] = float((fin[:, 2].min() + fin[:, 2].max()) * .5)

    body = parts[BODY]
    centres = body.centroids()
    lower_area, span, chord, leading = planform(body, lower_wing(body))
    root = (np.abs(span) > FUSELAGE_HALF_WIDTH) & (np.abs(span) < FUSELAGE_HALF_WIDTH + 4) & (chord > 0)
    root_chord, root_leading = float(chord[root].mean()), float(np.nanmean(leading[root]))
    carry = np.abs(span) <= FUSELAGE_HALF_WIDTH
    chord, leading = chord.copy(), leading.copy()
    chord[carry], leading[carry] = root_chord, root_leading
    m['lower_wing_area'] = float(chord.sum() * .5)
    m['lower_mac'] = mean_chord(span, chord, leading)
    upper_area, span, chord, leading = planform(upper)
    m['upper_wing_area'] = upper_area
    m['upper_mac'] = mean_chord(span, chord, leading)
    a, b = m['upper_wing_area'], m['lower_wing_area']
    m['mac'] = (m['upper_mac'][0] * a + m['lower_mac'][0] * b) / (a + b)
    m['mac_leading'] = (m['upper_mac'][1] * a + m['lower_mac'][1] * b) / (a + b)
    m['cg_x'] = m['mac_leading'] - CG_CHORD * m['mac']

    glass_part = parts[GLASS]
    crown = glass_part.used()[np.argmax(glass_part.used()[:, 2])]
    m['canopy_crown'] = crown
    floor = body.used()
    tub = floor[(np.abs(floor[:, 1]) < 20) & (np.abs(floor[:, 0] - crown[0]) < 30)]
    m['cockpit_floor'] = float(np.median(tub[tub[:, 2] < crown[2] - 20][:, 2])) if len(tub) else None
    eye = np.array([crown[0] + EYE_AHEAD_OF_CROWN, 0.0, crown[2] - EYE_BELOW_CROWN])
    pelvis = eye - EYE_FROM_PELVIS
    m['eye'], m['pelvis'] = eye, pelvis
    m['seat'] = pelvis - (0, 0, PELVIS_FROM_SEAT)
    return m


def lower_wing(body):
    """triangles of the lower wing panels, the cowling flares past the fuselage width ahead of the firewall"""
    centres = body.centroids()
    return (np.abs(centres[:, 1]) > FUSELAGE_HALF_WIDTH) & (centres[:, 0] < body.used()[:, 0].max() - COWLING)


def surface_mass(part, mask=None, taper=None):
    """triangle centroids carrying the part's mass in proportion to area, optionally ramped from tail to nose"""
    weights = part.areas() if mask is None else part.areas()[mask]
    centres = part.centroids() if mask is None else part.centroids()[mask]
    if taper:
        x = centres[:, 0]
        weights = weights * np.interp(x, (x.min(), x.max()), taper)
    return centres, weights / weights.sum()


def box_points(centre, half, count=6):
    axes = [np.linspace(-h, h, count) for h in half]
    grid = np.stack(np.meshgrid(*axes, indexing='ij'), -1).reshape(-1, 3)
    return grid + centre, np.full(len(grid), 1.0 / len(grid))


def cylinder_points(centre, radius, length, count=12):
    xs = np.linspace(-length / 2, length / 2, count)
    rs = radius * np.sqrt((np.arange(count) + .5) / count)
    angles = np.linspace(0, 2 * math.pi, count, endpoint=False)
    grid = np.array([(x, r * math.cos(a), r * math.sin(a)) for x in xs for r in rs for a in angles])
    return grid + centre, np.full(len(grid), 1.0 / len(grid))


def mass_model(parts, m):
    """centre of mass and inertia from the airframe's surfaces, the engine balancing it onto the design point"""
    body = parts[BODY]
    side = lower_wing(body)
    hub = m['prop_hub']
    firewall = float(parts[BODY].used()[:, 0].max()) - COWLING
    pieces = {
        'fuselage': surface_mass(body, ~side, FUSELAGE_TAPER),
        'lower_wing': surface_mass(body, side),
        'upper_wing': surface_mass(merge([parts[p] for p in WING_PARTS])),
        'struts': surface_mass(merge([parts[p] for p in STRUT_PARTS])),
        'tail': surface_mass(merge([parts[p] for p in TAIL_PARTS])),
        'main_gear': surface_mass(merge([parts[MAIN_WHEELS], parts[MAIN_GEAR]])),
        'tail_gear': surface_mass(parts[TAIL_WHEEL]),
        'propeller': surface_mass(merge([m['spinner'], m['blades']])),
        'pilot': box_points(m['pelvis'] + (8, 0, 20), (12, 16, 32)),
        'fuel': box_points(np.array([firewall - 22, 0, hub[2] - 5]), (18, 20, 12)),
    }
    engine = cylinder_points(np.array([firewall + 30, 0, hub[2]]), 34.0, 50.0)
    fixed = sum(MASSES.values())
    moment = sum(MASSES[k] * (pieces[k][0] * pieces[k][1][:, None]).sum(0) for k in MASSES)
    engine_centre = (engine[0] * engine[1][:, None]).sum(0)
    #the engine takes the remaining mass and slides along x until the centre of mass sits on CG_CHORD
    engine_mass = MASS - fixed
    centre = (moment + engine_mass * engine_centre) / MASS
    shift = (m['cg_x'] - centre[0]) * MASS / engine_mass
    engine = (engine[0] + (shift, 0, 0), engine[1])
    assert firewall < engine_centre[0] + shift < hub[0] - 25, ('engine outside the cowling', engine_centre[0] + shift)
    pieces['engine'] = engine
    masses = dict(MASSES, engine=engine_mass)
    centre = sum(masses[k] * (pieces[k][0] * pieces[k][1][:, None]).sum(0) for k in masses) / MASS
    tensor = np.zeros((3, 3))
    for key, (points, weights) in pieces.items():
        d = (points - centre) / UNITS
        w = weights * masses[key]
        tensor += np.eye(3) * (w * (d ** 2).sum(1)).sum() - (d * w[:, None]).T @ d
    contributions = {}
    for key, (points, weights) in pieces.items():
        d = (points - centre) / UNITS
        w = weights * masses[key]
        part = np.eye(3) * (w * (d ** 2).sum(1)).sum() - (d * w[:, None]).T @ d
        contributions[key] = [round(float(part[i, i]), 1) for i in range(3)]
    return centre, tensor, masses, float(engine_centre[0] + shift), contributions


def collision(parts, m, report):
    shape = N.bhkListShape()
    shape.material.material = 5
    body = parts[BODY]
    points = body.used()
    fuselage = np.vstack([points[np.abs(points[:, 1]) <= FUSELAGE_HALF_WIDTH], parts[GLASS].used(),
                          m['spinner'].used()])
    panels = body.tris[lower_wing(body)]
    lower = body.pos[np.unique(panels)]
    sides = {s: body.pos[np.unique(panels[np.sign(body.centroids()[lower_wing(body)][:, 1]) == s])] for s in (1, -1)}
    upper = parts[UPPER].used()
    fin = merge([parts[p] for p in TAIL_PARTS]).used()
    nose = float(fuselage[:, 0].max())
    bands = [('fuselage_nose', nose - 120, nose + 1), ('fuselage_mid', 20, nose - 100),
             ('fuselage_aft', fuselage[:, 0].min() - 1, 40)]
    groups = [(name, fuselage[(fuselage[:, 0] >= lo) & (fuselage[:, 0] <= hi)]) for name, lo, hi in bands]
    groups += [('lower_wing_left', sides[1]), ('lower_wing_right', sides[-1]),
               ('upper_wing_left', upper[upper[:, 1] >= -1]), ('upper_wing_right', upper[upper[:, 1] <= 1]),
               ('fin', fin)]
    for name, group in groups:
        for child in fitted_hulls(group, name, report):
            shape.add_shape(child)
    for i in range(shape.num_unknown_ints):
        shape.unknown_ints[i] = 0
    return shape


def rigid_body(root, shape, centre, tensor):
    body = root.collision_object.body
    body.shape = shape
    body.mass = MASS
    body.center.x, body.center.y, body.center.z, body.center.w = centre[0] / 7, centre[1] / 7, centre[2] / 7, 0
    body.translation.x = body.translation.y = body.translation.z = body.translation.w = 0
    body.rotation.x = body.rotation.y = body.rotation.z = 0
    body.rotation.w = 1
    body.motion_system = 3
    body.quality_type = 5
    body.max_linear_velocity = 1100
    body.max_angular_velocity = 6
    body.linear_damping = 0
    body.angular_damping = 0.03
    body.friction = 0.55
    body.restitution = 0.05
    body.havok_col_filter.layer = body.havok_col_filter_copy.layer = 35
    for row in range(1, 4):
        for col in range(1, 5):
            setattr(body.inertia, 'm_%d%d' % (row, col), 0)
    #authored in havok lengths squared, the runtime rebuilds the tensor from the body
    for i in range(3):
        setattr(body.inertia, 'm_%d%d' % (i + 1, i + 1), float(tensor[i, i]) * 100)


def effects(root, m, archive):
    trail = archive.extract(r'meshes\effects\ambient\fxwaterspray01.nif')
    dust = archive.extract(VERTIBIRD)
    spray = archive.extract(r'meshes\effects\watersplash.nif')
    sparks = archive.extract(r'meshes\effects\trapcomputersparksfx.nif')
    hub = m['prop_hub']
    placed = {}
    for side, sign in (('L', 1), ('R', -1)):
        tip = fx_node('PlaneTrail' + side)
        tip.translation.x, tip.translation.y, tip.translation.z = \
            m['upper_tip_x'], sign * (m['upper_tip_y'] - 6), m['upper_tip_z']
        fx_system(trail, b'Strips', 'PlaneVapour' + side, tip, False)
        root.add_child(tip)
        #either side of the nose just behind the disc, both follow the one engine
        position = (hub[0] - 45, sign * 45.0, hub[2])
        source = fx_node('PlaneWashSource' + side)
        source.translation.x, source.translation.y, source.translation.z = position
        root.add_child(source)
        patch = fx_node('PlaneWash' + side)
        patch.translation.x, patch.translation.y, patch.translation.z = position[0], position[1], 24
        fx_system(dust, b'pTornadoWisps', 'PlaneDust' + side, patch, True)
        fx_extra(spray, b'pWater02', 'Spray', side, patch)
        fx_extra(dust, b'pTornadoDebris', 'Grit', side, patch)
        fx_extra(sparks, b'pShocks01', 'Sparks', side, patch)
        root.add_child(patch)
        placed['trail' + side] = [tip.translation.x, tip.translation.y, tip.translation.z]
        placed['wash' + side] = list(position)
    smoke = (hub[0] - 55, 0.0, hub[2] + 30)
    mount = fx_node('PlaneSmokeSource0')
    mount.translation.x, mount.translation.y, mount.translation.z = smoke
    fx_extra(dust, b'pTornadoWisps', 'Smoke', '0', mount)
    root.add_child(mount)
    placed['smoke0'] = list(smoke)
    return placed


def rig(parts, m, archive):
    data = load(RIG)
    root = data.roots[0]
    root.name = b'rusty_biplane'
    for child in list(root.children):
        if child and child.name != b'Bip01':
            root.remove_child(child)
    control = find(root, 'RotControl')
    for child in list(control.children):
        control.remove_child(child)
    for obj in root.tree():
        if isinstance(obj, N.NiAVObject):
            obj.controller = None
    body = make_node('Body', (0, 0, 0))
    control.add_child(body)
    shapes = {}

    def attach(parent, part, name, offset=(0, 0, 0), basis=None, properties=None, flags=14):
        shape = make_shape(part, name, offset, basis, properties or opaque(), flags)
        parent.add_child(shape)
        shapes[name] = len(part.tris)
        return shape

    hubs = [m['tail_hub']] + m['main_hubs']
    pivots = [m['tail_pivot']] + m['main_pivots']
    wheels = [m['tail_wheel'], m['main_wheels'][1], m['main_wheels'][2]]
    legs = [m['tail_fork'], m['main_struts'][1], m['main_struts'][2]]
    for i in range(3):
        leg = make_node('PlaneGear%d' % i, tuple(pivots[i]))
        body.add_child(leg)
        oleo = make_node('PlaneSteer%d' % i, tuple(hubs[i] - pivots[i]))
        leg.add_child(oleo)
        spin = make_node('PlaneWheel%d' % i, (0, 0, 0))
        oleo.add_child(spin)
        attach(oleo, legs[i], 'PlaneMesh_gear%d' % i, hubs[i])
        attach(spin, wheels[i], 'PlaneMesh_wheel%d' % i, hubs[i])

    surfaces = cut(parts[UPPER], [
        ('PlaneAileronL', [(0, 1, 0, -AILERON_ROOT), (-1, 0, 0, m['aileron_hinge_x'])]),
        ('PlaneAileronR', [(0, -1, 0, -AILERON_ROOT), (-1, 0, 0, m['aileron_hinge_x'])])])
    for side, sign in (('L', 1), ('R', -1)):
        name = 'PlaneAileron' + side
        span = (AILERON_ROOT + m['upper_tip_y']) * .5
        joint, pivot, basis = hinge(body, name, (m['aileron_hinge_x'], sign * span, m['aileron_hinge_z'][sign]),
                                    (0, 1, 0))
        attach(joint, surfaces[name], 'PlaneMesh_' + name, pivot, basis)
    fin = cut(parts[FIN], [('PlaneRudder', [(-1, 0, 0, m['rudder_hinge_x'])])])
    rudder_pivot = (m['rudder_hinge_x'], 0.0, m['rudder_pivot_z'])
    rudder = make_node('PlaneRudder', rudder_pivot)
    body.add_child(rudder)
    attach(rudder, fin['PlaneRudder'], 'PlaneMesh_PlaneRudder', rudder_pivot)

    rest = [p for name, p in sorted(parts.items()) if name not in
            (UPPER, FIN, GLASS, SPINNER, BLADES, MAIN_WHEELS, MAIN_GEAR, TAIL_WHEEL)]
    attach(body, merge(rest + [surfaces['rest'], fin['rest'], m['fittings']]), 'PlaneMesh_body')
    canopy = parts[GLASS]
    corners = canopy.pos[canopy.tris]
    normals = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    down = normals[:, 2] < -.85 * np.linalg.norm(normals, axis=1)
    attach(body, canopy.subset(~down), 'PlaneMesh_glass', properties=glass())

    mount = make_node('PlanePropMount0', tuple(m['prop_hub']))
    for i in range(3):
        for j in range(3):
            setattr(mount.rotation, 'm_%d%d' % (i + 1, j + 1), float(PROP_BASIS[i, j]))
    spinner = make_node('PlaneProp0', (0, 0, 0))
    mount.add_child(spinner)
    body.add_child(mount)
    attach(spinner, m['blades'], 'PlaneBlade0', m['prop_hub'], PROP_BASIS)
    attach(spinner, m['spinner'], 'PlaneHub0', m['prop_hub'], PROP_BASIS)
    donor = N.Data()
    donor.read(io.BytesIO(archive.extract(VERTIBIRD)))
    blur_source = next(obj for obj in donor.roots[0].tree()
                       if isinstance(obj, N.NiTriBasedGeom) and obj.name == b'PropBlurLeft')
    spinner.add_child(blur_disc(blur_source, 'PlaneBlur0', m['blade_tip'], m['blade_plane']))

    markers = {'PlaneSeat': m['seat'], 'PlaneCamera': m['eye'],
               'PlaneExit': np.array([m['seat'][0], EXIT_SIDE, 0.0])}
    for name, position in markers.items():
        body.add_child(make_node(name, tuple(float(v) for v in position)))
    return data, shapes, markers


REQUIRED = ['Bip01', 'Base', 'RotControl', 'Body', 'PlaneAileronL', 'PlaneAileronR', 'PlaneRudder',
            'PlaneMesh_body', 'PlaneMesh_glass', 'PlanePropMount0', 'PlaneProp0', 'PlaneBlade0', 'PlaneHub0',
            'PlaneBlur0', 'PlaneSeat', 'PlaneCamera', 'PlaneExit', 'PlaneSmokeSource0', 'PlaneSmoke0'] \
    + [n % i for i in range(3) for n in ('PlaneGear%d', 'PlaneSteer%d', 'PlaneWheel%d')] \
    + [n + s for s in 'LR' for n in ('PlaneTrail', 'PlaneVapour', 'PlaneWashSource', 'PlaneWash',
                                     'PlaneDust', 'PlaneSpray', 'PlaneGrit', 'PlaneSparks')]
ABSENT = ['PlaneElevator', 'PlaneFlapL', 'PlaneFlapR', 'PlaneProp1', 'PlaneWingL', 'PlaneWingR']


def wreck(data, root):
    strip_effects(root)
    root.name = b'rusty_biplane_wreck'
    for obj in root.tree():
        if isinstance(obj, N.NiTriBasedGeom):
            obj.data.has_vertex_colors = True
            obj.data.vertex_colors.update_size()
            for colour in obj.data.vertex_colors:
                colour.r, colour.g, colour.b, colour.a = .32, .29, .27, 1
            for prop in obj.properties:
                if isinstance(prop, N.BSShaderPPLightingProperty):
                    prop.shader_flags_2.sf_2_vertex_colors = 1
            if obj.name == b'PlaneBlade0':
                for vertex in obj.data.vertices:
                    vertex.z += max(0.0, math.hypot(vertex.x, vertex.y) - 20) * .35
                obj.data.update_center_radius()
        if isinstance(obj, N.NiAVObject) and obj.name in (b'PlaneGear1', b'PlaneGear2'):
            angle = WRECK_SPLAY if obj.name == b'PlaneGear1' else -WRECK_SPLAY
            obj.rotation.m_22 = obj.rotation.m_33 = math.cos(angle)
            obj.rotation.m_23, obj.rotation.m_32 = math.sin(angle), -math.sin(angle)
        if isinstance(obj, N.NiAVObject) and obj.name == b'PlaneGear0':
            obj.rotation.m_11 = obj.rotation.m_33 = math.cos(WRECK_TAIL_FOLD)
            obj.rotation.m_13, obj.rotation.m_31 = -math.sin(WRECK_TAIL_FOLD), math.sin(WRECK_TAIL_FOLD)
    old = root.collision_object.body.shape
    shape = N.bhkListShape()
    shape.material.material = 5
    for child in old.sub_shapes:
        shape.add_shape(child)
    fit = []
    for obj in list(root.tree()):
        if isinstance(obj, N.NiTriBasedGeom) and obj.name.startswith((b'PlaneMesh_gear', b'PlaneMesh_wheel')):
            transform = obj.get_transform(root)
            points = np.array([(v * transform).as_list() for v in obj.data.vertices])
            for child in fitted_hulls(points, obj.name.decode(), fit):
                shape.add_shape(child)
    for i in range(shape.num_unknown_ints):
        shape.unknown_ints[i] = 0
    root.collision_object.body.shape = shape
    with (OUT / 'rusty_biplane_wreck.nif').open('wb') as stream:
        data.write(stream)
    return fit


def bounds_of(root):
    low, high = geometry_bounds(root)
    #float32 puts the tyre contact patches a hair under zero
    return [int(math.floor(v + 1e-3)) for v in low] + [int(math.ceil(v - 1e-3)) for v in high]


def resting_pitch(m):
    """nose-up angle at which all three tyres touch flat ground, oleos extended"""
    tail = m['tail_hub'] - (0, 0, m['tail_radius'])
    main = np.mean(m['main_hubs'], 0) - (0, 0, m['main_radius'])
    return math.atan2(tail[2] - main[2], main[0] - tail[0])


def verify(report):
    checks = {}
    for filename in ('rusty_biplane_onebody.nif', 'rusty_biplane_wreck.nif'):
        data = load(OUT / filename)
        assert data.version == 0x14020007 and data.user_version == 11 and data.user_version_2 == 34
        root = data.roots[0]
        live = filename == 'rusty_biplane_onebody.nif'
        names = {n.name.decode() for n in root.tree() if isinstance(n, N.NiAVObject)}
        if live:
            assert not [n for n in REQUIRED if n not in names], [n for n in REQUIRED if n not in names]
            assert not [n for n in ABSENT if n in names]
        shaders, worst = set(), 1.0
        for obj in root.tree():
            if isinstance(obj, N.NiAVObject):
                assert np.linalg.det(np.array(obj.rotation.as_list())) > .99, obj.name
                assert not obj.controller or isinstance(obj, N.NiParticleSystem), obj.name
            if isinstance(obj, N.NiTriBasedGeom):
                transform = obj.get_transform(root)
                points = np.array([(v * transform).as_list() for v in obj.data.vertices])
                assert np.isfinite(points).all(), obj.name
                normals = np.array([n.as_list() for n in obj.data.normals])
                assert np.allclose(np.linalg.norm(normals, axis=1), 1, atol=.015), obj.name
                faces = np.array(list(obj.data.get_triangles()))
                geometric = np.cross(points[faces[:, 1]] - points[faces[:, 0]], points[faces[:, 2]] - points[faces[:, 0]])
                vertex = (normals @ np.array(transform.get_matrix_33().as_list()))[faces].sum(1)
                agreement = float(((geometric * vertex).sum(1) > 0).mean())
                if len(faces) >= 100 and not obj.name.startswith(b'PlaneBlur'):
                    worst = min(worst, agreement)
                for prop in obj.properties:
                    if isinstance(prop, (N.BSShaderPPLightingProperty, N.BSShaderNoLightingProperty)):
                        assert id(prop) not in shaders, ('shared shader', obj.name)
                        shaders.add(id(prop))
                    if isinstance(prop, N.BSShaderPPLightingProperty):
                        for raw in prop.texture_set.textures:
                            if raw:
                                assert (ROOT / 'mod' / raw.decode().replace('\\', '/')).is_file(), raw
        assert worst > .8, worst
        checks[filename] = {'worst_winding_agreement': worst}
        if not live:
            hull = min(v.z * 7 for part in root.collision_object.body.shape.sub_shapes for v in part.vertices)
            gear = min((v * obj.get_transform(root)).z for obj in root.tree() if isinstance(obj, N.NiTriBasedGeom)
                       and obj.name.startswith((b'PlaneMesh_gear', b'PlaneMesh_wheel')) for v in obj.data.vertices)
            checks[filename]['resting_lowest_z'] = round(hull, 2)
            assert abs(gear - hull) < 2.5, (gear, hull)
            continue
        axis = np.array([0, 0, 1]) @ np.array(find(root, 'PlanePropMount0').rotation.as_list())
        assert np.allclose(axis, [1, 0, 0])
        assert find(root, 'PlaneBlur0').flags & 1 and not find(root, 'PlaneBlade0').flags & 1
        for name in ('PlaneGear0', 'PlaneGear1', 'PlaneGear2', 'PlaneSteer0', 'PlaneSteer1', 'PlaneSteer2',
                     'PlaneWheel0', 'PlaneWheel1', 'PlaneWheel2', 'PlaneProp0', 'PlaneRudder',
                     'PlaneAileronL', 'PlaneAileronR'):
            assert np.allclose(np.array(find(root, name).rotation.as_list()), np.eye(3)), name
        for i, hub in enumerate(report['wheel_centres']):
            spin = find(root, 'PlaneWheel%d' % i)
            assert np.allclose(spin.get_transform(root).get_translation().as_list(), hub, atol=.01)
            steer = find(root, 'PlaneSteer%d' % i)
            assert abs(steer.translation.z - report['steer_rest_z'][i]) < .005
        body = root.collision_object.body
        planes = []
        for part in body.shape.sub_shapes:
            assert isinstance(part, N.bhkConvexVerticesShape) and part.num_vertices <= 64
            corners = np.array([v.as_list()[:3] for v in part.vertices])
            equations = np.array([n.as_list() for n in part.normals])
            assert (equations[:, :3] @ corners.T + equations[:, 3, None] < .001).all()
            planes.append(equations)

        def solid(point):
            p = np.asarray(point, dtype=float) / 7
            return any((e[:, :3] @ p + e[:, 3] < .001).all() for e in planes)
        hub = report['propeller_hub']
        assert solid([hub[0] - 60, 0, hub[2]]), 'cowling'
        assert solid([report['centre_of_mass'][0], 0, report['centre_of_mass'][2]]), 'fuselage at the centre of mass'
        for sign in (1, -1):
            assert solid([report['upper_tip'][0], sign * 240, report['upper_tip'][2]]), 'upper wing'
            assert not solid([hub[0] - 20, sign * 64, 20]), 'open air at the main wheel'
        seat = report['pilot_seat']
        lowest = min(v.z * 7 for part in body.shape.sub_shapes for v in part.vertices)
        checks['collision_lowest_z'] = round(lowest, 2)
        assert lowest > 5, lowest
        checks['collision_parts'] = body.shape.num_sub_shapes
        checks['seat_inside_hull'] = solid(seat)
    return checks


def main():
    archive = BSAReader(BSA)
    parked, scale, source_triangles = load_parts()
    parts, pitch, contact, parked_axis = level(parked)
    m = measure(parts)
    centre, tensor, masses, engine_x, contributions = mass_model(parts, m)
    data, shapes, markers = rig(parts, m, archive)
    root = data.roots[0]
    fit = []
    shape = collision(parts, m, fit)
    rigid_body(root, shape, centre, tensor)
    placed = effects(root, m, archive)
    bounds = bounds_of(root)
    OUT.mkdir(parents=True, exist_ok=True)
    with (OUT / 'rusty_biplane_onebody.nif').open('wb') as stream:
        data.write(stream)
    live_triangles = sum(len(list(o.data.get_triangles())) for o in root.tree() if isinstance(o, N.NiTriBasedGeom))
    wreck_fit = wreck(data, root)
    wreck_bounds = bounds_of(root)

    hubs = [m['tail_hub']] + m['main_hubs']
    radii = [m['tail_radius'], m['main_radius'], m['main_radius']]
    pivots = [m['tail_pivot']] + m['main_pivots']
    rest = resting_pitch(m)
    r2 = lambda v: [round(float(x), 2) for x in v]
    inertia = [float(tensor[i, i]) for i in range(3)]
    report = {
        'source': 'rusty old Biplane by Schwaeli (Sketchfab, CC BY 4.0), fertig.fbx',
        'source_triangles': source_triangles, 'units_per_source_unit': scale, 'span_m': 8.5,
        'frame': 'x forward, y left, z up, game units (70 per metre); the parked display frame turned nose down '
                 'about the main wheel contact line until the spinner axis is level',
        'parked_spinner_axis': r2(parked_axis), 'level_turn_deg': round(math.degrees(pitch), 3),
        'level_turn_about': r2(contact),
        'resting_pitch_deg': round(math.degrees(rest), 3),
        'live_triangles': live_triangles, 'shape_triangles': shapes,
        'propeller_hub': r2(m['prop_hub']), 'propeller_tip_radius': round(m['blade_tip'], 2),
        'propeller_blades': m['blade_count'], 'blade_plane_local_z': round(m['blade_plane'], 3),
        'prop_axis_residual_deg': round(math.degrees(math.acos(min(1.0, abs(m['prop_axis_residual'][0])))), 3),
        'propeller_ground_clearance_level': round(float(m['prop_hub'][2] - m['blade_tip']), 2),
        'wheel_centres': [r2(h) for h in hubs], 'wheel_radii': [round(r, 2) for r in radii],
        'wheel_contacts': [r2(h - (0, 0, r)) for h, r in zip(hubs, radii)],
        'gear_pivots': [r2(p) for p in pivots],
        'steer_local': [r2(h - p) for h, p in zip(hubs, pivots)],
        'steer_rest_z': [round(float(h[2] - p[2]), 3) for h, p in zip(hubs, pivots)],
        'mass': MASS, 'masses_kg': {k: round(float(v), 1) for k, v in masses.items()},
        'engine_centre_x': round(engine_x, 2),
        'centre_of_mass': r2(centre), 'inertia_kg_m2': [round(v, 1) for v in inertia],
        'inertia_by_part_kg_m2': contributions, 'fuselage_taper': FUSELAGE_TAPER,
        'products_of_inertia_kg_m2': [round(float(tensor[0, 1]), 2), round(float(tensor[0, 2]), 2),
                                      round(float(tensor[1, 2]), 2)],
        'wing_area_m2': {'upper': round(m['upper_wing_area'] / UNITS ** 2, 3),
                         'lower': round(m['lower_wing_area'] / UNITS ** 2, 3),
                         'total': round((m['upper_wing_area'] + m['lower_wing_area']) / UNITS ** 2, 3)},
        'mean_chord': {'upper': r2(m['upper_mac']), 'lower': r2(m['lower_mac']),
                       'combined': round(m['mac'], 2), 'combined_leading_x': round(m['mac_leading'], 2),
                       'cg_fraction': CG_CHORD},
        'aileron_hinge_x': round(m['aileron_hinge_x'], 2), 'aileron_span': [AILERON_ROOT, round(m['upper_tip_y'], 2)],
        'rudder_hinge_x': round(m['rudder_hinge_x'], 2), 'rudder_pivot_z': round(m['rudder_pivot_z'], 2),
        'upper_tip': [round(m['upper_tip_x'], 2), round(m['upper_tip_y'], 2), round(m['upper_tip_z'], 2)],
        'canopy_crown': r2(m['canopy_crown']), 'cockpit_floor_z': m['cockpit_floor'],
        'pilot_seat': r2(markers['PlaneSeat']), 'pilot_pelvis': r2(m['pelvis']),
        'camera': r2(markers['PlaneCamera']), 'exit': r2(markers['PlaneExit']),
        'effects': placed, 'collision_parts': len(fit), 'collision_fit': fit,
        'bounds': bounds, 'wreck_bounds': wreck_bounds, 'wreck_gear_collision_fit': wreck_fit,
        'outputs': ['rusty_biplane_onebody.nif', 'rusty_biplane_wreck.nif'],
    }
    report['checks'] = verify(report)
    (OUT / 'build_report.json').write_text(json.dumps(report, indent=1) + '\n')
    print(json.dumps({k: report[k] for k in report if k not in ('collision_fit', 'shape_triangles', 'effects')}, indent=1))


if __name__ == '__main__':
    main()
