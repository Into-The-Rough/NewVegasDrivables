"""Convert the vanilla B-29 hangar prop into a drivable one-body four-engine bomber.

pyffi writes its string table through set(), so run this with PYTHONHASHSEED=0.
"""
import io
import json
import math
import time
from pathlib import Path
from texture_finish import finish

if not hasattr(time, 'clock'):
    time.clock = time.perf_counter
import numpy as np
from pyffi.formats.nif import NifFormat as N
from scipy.spatial import ConvexHull
from PIL import Image, ImageDraw, ImageFont
from bsa_archive import BSAReader
from build_vertibird_onebody import load, find, make_node
from build_boat02 import private_shader, geometry, box
from build_small_plane import components, hinge, fitted_collision
from build_small_plane_cockpit import face
from build_vertibird_wash import node as fx_node
from build_small_plane_effects import system as fx_system, extra as fx_extra

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'mod/meshes/drivables/b29'
TEXTURES = ROOT / 'mod/textures/drivables/b29'
BSA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa')
HANGAR = r'meshes\vehicles\b29\b29_hanger.nif'
PARTPROP = r'meshes\vehicles\b29\b29_partprop.nif'
VERTIBIRD = r'meshes\vehicles\vertibirdencount01.nif'

MASS = 33000.0
CENTRE = (0, 0, 170)
INERTIA = (5.0e6, 4.5e6, 9.0e6)
GEAR = [(733.0, 0, 171.82), (-133.20, 349.79, 167.49), (-133.20, -349.79, 167.49)]
STEER = [(27.40, 0, -136.21), (39.69, 0, -108.91), (39.69, 0, -108.91)]
WHEEL_RADIUS = [35.61, 58.58, 58.58]
#aviation numbering: engine one is the left outboard
PROPS = [(288.8, 789.8, 264.1), (341.7, 349.8, 240.1), (341.7, -349.8, 240.1), (288.8, -789.8, 264.1)]
BLADE_TIP = 208.09
BLADE_PLANE = 12.8

#25 percent chord hinge, x -190.5 at |y| 136 falling to -227.1 at |y| 1700, z rises with the dihedral
HINGE_X, HINGE_T = -190.5, 136.0
SWEEP = (-227.1 + 190.5) / (1700.0 - 136.0)
HINGE_Z, DIHEDRAL_T = 202.25, 135.57
DIHEDRAL = (317.60 - 202.25) / (1699.53 - 135.57)
AILERON = (867.0, 1700.0)
FLAPS = ((136.0, 271.0), (429.0, 713.0))
ELEVATOR_X, ELEVATOR_Y = -1361.0, (100.0, 500.0)
#vertical hinge a third of the chord forward of the trailing edge, from the fin root to the tip
RUDDER_X, RUDDER_FOOT, RUDDER_PIVOT_Z = -1376.0, 400.0, 550.0

PANEL = (790.0, 56.5, 248.0)
PANEL_TILT = .35
DIAL_RADIUS = 6.0
DIAL_SPACING = 7.0
DIALS = [('Speed', 'SPEED', 'MPH', [str(n) for n in range(0, 301, 50)]),
         ('Height', 'HEIGHT', 'm AGL', [str(n) for n in range(0, 3001, 500)]),
         ('Heading', 'HEADING', '', ['N', 'E', 'S', 'W']),
         ('Climb', 'CLIMB', 'm/s', ['-15', '-9', '-3', '+3', '+9', '+15'])]

MARKERS = [('PlaneSeat', (755, 56.5, 170)), ('PassengerSeat1', (755, -56.5, 170)),
           ('PlaneCamera', (761, 56.5, 280)), ('PlaneExit', (755, 1850, 0))]
TRAILS = [('L', (-110, 1760, 322)), ('R', (-110, -1760, 322))]
WASH = [('L', (300, 349.8, 240)), ('R', (300, -349.8, 240))]
SMOKE = [(-180, 789.8, 250), (-340, 349.8, 230), (-340, -349.8, 230), (-180, -789.8, 250)]
FX_BRANCHES = tuple(b'PlaneTrail' + s for s in (b'L', b'R')) + \
    tuple(b'PlaneWash' + s for s in (b'L', b'R')) + \
    tuple(b'PlaneWashSource' + s for s in (b'L', b'R')) + \
    tuple(('PlaneSmokeSource%d' % i).encode() for i in range(4))

GEAR_LEFT = [0, 2, 4, 67, 69, 70, 75, 117, 119, 120, 123, 170, 184, 209, 210, 211, 216, 217, 218, 219,
             220, 221, 222, 223, 224, 225, 252, 253, 254, 255, 264, 265, 268, 270, 272, 275, 278, 282,
             285, 290, 291]
GEAR_RIGHT = [1, 3, 5, 66, 68, 71, 74, 116, 118, 121, 122, 167, 203, 208, 212, 213, 226, 227, 228, 229,
              230, 231, 232, 233, 234, 235, 256, 257, 258, 259, 266, 267, 269, 271, 273, 274, 281, 283,
              284, 292, 293]
MAIN_WHEELS = {1: [0, 2], 2: [1, 3]}
HANGAR_PROPS = [46, 50, 51, 52, 53, 240, 241, 247, 251, 277, 306, 307, 308, 309,
                47, 54, 55, 56, 57, 236, 237, 238, 239, 280, 294, 299, 304, 305,
                48, 58, 59, 60, 61, 242, 243, 244, 245, 279, 295, 296, 297, 298,
                49, 62, 63, 64, 65, 246, 248, 249, 250, 276, 300, 301, 302, 303]
NOSE_STRUT = [2, 3, 4, 5, 6, 10, 11, 13, 15, 16, 17, 20, 21, 22, 23, 24, 25, 28, 29]
NOSE_BAY = [9, 12, 14, 26, 27]
TAIL_SKID = [7, 8, 18, 19]

COLLISION_BANDS = [('fuselage_fwd', 200, 900), ('fuselage_mid', -700, 260), ('fuselage_aft', -1600, -640)]


def donor(archive, path):
    data = N.Data()
    data.read(io.BytesIO(archive.extract(path)))
    return data


def hinge_x(span):
    return HINGE_X + SWEEP * (span - HINGE_T)


def hinge_z(span):
    return HINGE_Z + DIHEDRAL * (span - DIHEDRAL_T)


class Mesh:
    """plane-space geometry: x forward, y left, z up"""

    def __init__(self, verts, normals, uv, colors, tris, comps, props, has_colors):
        self.verts, self.normals, self.uv, self.colors = verts, normals, uv, colors
        self.tris, self.comps, self.props, self.has_colors = tris, comps, props, has_colors

    @staticmethod
    def of(shape, root, remap=True):
        transform = shape.get_transform(root)
        rotation = transform.get_matrix_33()
        points = [(v * transform).as_list() for v in shape.data.vertices]
        normals = [(n * rotation).as_list() for n in shape.data.normals]
        if remap:
            points = [(-p[1], p[0], p[2]) for p in points]
            normals = [(-n[1], n[0], n[2]) for n in normals]
        uv = [(c.u, c.v) for c in shape.data.uv_sets[0]]
        colors = [(c.r, c.g, c.b, c.a) for c in shape.data.vertex_colors] if shape.data.has_vertex_colors \
            else [(1, 1, 1, 1)] * len(points)
        return Mesh(np.array(points, dtype=float), np.array(normals, dtype=float), np.array(uv, dtype=float),
                    np.array(colors, dtype=float), list(shape.data.get_triangles()), components(shape),
                    list(shape.properties), bool(shape.data.has_vertex_colors))


def subset(mesh, triangles, name, offset=(0, 0, 0), basis=None, flags=14):
    ids = sorted({i for tri in triangles for i in tri})
    index = {v: i for i, v in enumerate(ids)}
    shape = N.NiTriShape()
    shape.name = name.encode()
    shape.flags = flags
    shape.scale = 1
    shape.rotation.set_identity()
    data = shape.data = N.NiTriShapeData()
    points = mesh.verts[ids] - np.asarray(offset, dtype=float)
    normals = mesh.normals[ids]
    if basis is not None:
        points = points @ basis.T
        normals = normals @ basis.T
    normals = normals / np.maximum(np.linalg.norm(normals, axis=1)[:, None], 1e-9)
    data.num_vertices = len(ids)
    data.has_vertices = True
    data.vertices.update_size()
    for slot, p in zip(data.vertices, points):
        slot.x, slot.y, slot.z = map(float, p)
    data.set_triangles([tuple(index[i] for i in tri) for tri in triangles])
    data.has_normals = True
    data.normals.update_size()
    for slot, p in zip(data.normals, normals):
        slot.x, slot.y, slot.z = map(float, p)
    data.num_uv_sets = 1
    data.uv_sets.update_size()
    for slot, p in zip(data.uv_sets[0], mesh.uv[ids]):
        slot.u, slot.v = map(float, p)
    if mesh.has_colors:
        data.has_vertex_colors = True
        data.vertex_colors.update_size()
        for slot, p in zip(data.vertex_colors, mesh.colors[ids]):
            slot.r, slot.g, slot.b, slot.a = map(float, p)
    shape.num_properties = len(mesh.props)
    shape.properties.update_size()
    for i, prop in enumerate(mesh.props):
        shape.properties[i] = private_shader(prop) if isinstance(prop, N.BSShaderPPLightingProperty) else prop
    data.update_center_radius()
    shape.update_tangent_space()
    return shape


def area(polygon):
    return float(np.linalg.norm(np.cross(polygon[1][:3] - polygon[0][:3], polygon[2][:3] - polygon[0][:3]))) * .5


def split_polygon(poly, plane, eps=1e-4):
    #a vertex on the cut belongs to both halves, plain sutherland-hodgman drops the outside piece
    #when every vertex is either outside or exactly on the plane, which loses whole triangles
    normal = np.asarray(plane[:3], dtype=float)
    scale = float(np.linalg.norm(normal)) or 1.0
    distance = [(float(np.dot(p[:3], normal)) + plane[3]) / scale for p in poly]
    if max(distance) <= eps:
        return [], list(poly)
    if min(distance) >= -eps:
        return list(poly), []
    inside, outside = [], []
    pairs = list(zip(poly, distance))
    for (a, da), (b, db) in zip(pairs, pairs[1:] + pairs[:1]):
        if da >= -eps:
            inside.append(a)
        if da <= eps:
            outside.append(a)
        if (da > eps and db < -eps) or (da < -eps and db > eps):
            point = a + (b - a) * (da / (da - db))
            inside.append(point)
            outside.append(point)
    return (inside if len(inside) >= 3 else []), (outside if len(outside) >= 3 else [])


def articulate(mesh, plan):
    """plan maps a component to (default group, [(group, [planes])]); missing components are dropped"""
    groups, before, after = {}, 0.0, 0.0
    for tri in mesh.tris:
        comp = mesh.comps[tri[0]]
        if comp not in plan:
            continue
        default, regions = plan[comp]
        polygon = [np.concatenate((mesh.verts[i], mesh.normals[i], mesh.uv[i], mesh.colors[i])) for i in tri]
        before += area(polygon)
        remaining = [polygon]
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
        groups.setdefault(default, []).extend(remaining)
    vertices, triangles = [], {}
    for name, polys in groups.items():
        for poly in polys:
            for i in range(1, len(poly) - 1):
                fan = [poly[0], poly[i], poly[i + 1]]
                size = area(fan)
                if size < 1e-6:
                    continue
                start = len(vertices)
                vertices.extend(fan)
                triangles.setdefault(name, []).append((start, start + 1, start + 2))
                after += size
    assert abs(after - before) / before < 1e-6, (before, after)
    rows = np.array(vertices)
    return Mesh(rows[:, 0:3], rows[:, 3:6], rows[:, 6:8], rows[:, 8:12], [], {},
                mesh.props, mesh.has_colors), triangles


def span_planes(sign, low, high):
    return [(0, sign, 0, -low), (0, -sign, 0, high)]


def wing_plan():
    regions = []
    for sign in (1, -1):
        chord = (-1, SWEEP * sign, 0, HINGE_X - SWEEP * HINGE_T)
        side = 'L' if sign > 0 else 'R'
        regions.append(('PlaneAileron' + side, span_planes(sign, *AILERON) + [chord]))
        for low, high in FLAPS:
            regions.append(('PlaneFlap' + side, span_planes(sign, low, high) + [chord]))
    regions.append(('wingL', [(0, 1, 0, 0)]))
    return {0: ('wingR', regions)}


def fin_plan():
    plan = {0: ('fin', [('PlaneRudder', [(0, 0, 1, -RUDDER_FOOT), (-1, 0, 0, RUDDER_X)])])}
    plan[1] = plan[2] = ('fin', [])
    return plan


def stabiliser_plan():
    regions = [('PlaneElevator', span_planes(sign, *ELEVATOR_Y) + [(-1, 0, 0, ELEVATOR_X)]) for sign in (1, -1)]
    plan = {0: ('stab', regions), 1: ('stab', regions)}
    for comp in (2, 4):
        plan[comp] = ('gearDoor1', [])
    for comp in (3, 5):
        plan[comp] = ('gearDoor2', [])
    return plan


def whole(mesh, assign):
    """group triangles of an uncut shape, assign maps a component to a group or None"""
    groups = {}
    for tri in mesh.tris:
        name = assign(mesh.comps[tri[0]])
        if name:
            groups.setdefault(name, []).append(tri)
    return groups


def private_no_lighting(source):
    shader = N.BSShaderNoLightingProperty()
    for field in ('name', 'smooth', 'shader_type', 'environment_map_scale', 'texture_clamp_mode', 'file_name',
                  'falloff_start_angle', 'falloff_stop_angle', 'falloff_start_opacity', 'falloff_stop_opacity'):
        setattr(shader, field, getattr(source, field))
    shader.shader_flags.deepcopy(source.shader_flags)
    shader.shader_flags_2.deepcopy(source.shader_flags_2)
    return shader


def blur_disc(source, name, radius, height):
    points = np.array([v.as_list() for v in source.data.vertices])
    scale = radius / np.hypot(points[:, 0], points[:, 1]).max()
    shape = N.NiTriShape()
    shape.name = name.encode()
    #hidden until the propeller spools; the runtime scales it in
    shape.flags = 15
    shape.scale = 1
    shape.rotation.set_identity()
    data = shape.data = N.NiTriShapeData()
    data.num_vertices = len(points)
    data.has_vertices = True
    data.vertices.update_size()
    for slot, p in zip(data.vertices, points):
        slot.x, slot.y, slot.z = float(p[0] * scale), float(p[1] * scale), height
    faces = list(source.data.get_triangles())
    data.set_triangles(faces)
    data.has_normals = True
    data.normals.update_size()
    flat = np.zeros((len(points), 3))
    for a, b, c in faces:
        flat[[a, b, c]] += (0, 0, 1) if np.cross(points[b] - points[a], points[c] - points[a])[2] > 0 else (0, 0, -1)
    flat[np.linalg.norm(flat, axis=1) < 1e-9] = (0, 0, 1)
    flat /= np.linalg.norm(flat, axis=1)[:, None]
    for slot, p in zip(data.normals, flat):
        slot.x, slot.y, slot.z = map(float, p)
    data.num_uv_sets = source.data.num_uv_sets & 0x3F
    data.uv_sets.update_size()
    for src, dst in zip(source.data.uv_sets, data.uv_sets):
        for slot, uv in zip(dst, src):
            slot.u, slot.v = uv.u, uv.v
    if source.data.has_vertex_colors:
        data.has_vertex_colors = True
        data.vertex_colors.update_size()
        for slot, col in zip(data.vertex_colors, source.data.vertex_colors):
            slot.deepcopy(col)
    props = [private_no_lighting(p) if isinstance(p, N.BSShaderNoLightingProperty) else p
             for p in source.properties]
    shape.num_properties = len(props)
    shape.properties.update_size()
    for i, prop in enumerate(props):
        shape.properties[i] = prop
    data.update_center_radius()
    return shape


def dial_textures():
    TEXTURES.mkdir(parents=True, exist_ok=True)
    font_path = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf'
    font = ImageFont.truetype(font_path, 17)
    small = ImageFont.truetype(font_path, 15)
    import random
    for index, (name, title, unit, labels) in enumerate(DIALS):
        for night in (False, True):
            image = Image.new('RGB', (256, 256))
            rng = random.Random(97 + index)
            image.putdata([(v, v, v) if not night else (v, int(v * .68), int(v * .3))
                           for v in (rng.randrange(12, 20) for _ in range(256 * 256))])
            draw = ImageDraw.Draw(image)
            ink = (206, 192, 152) if not night else (222, 133, 44)
            draw.ellipse((3, 3, 253, 253), outline=(58, 54, 45), width=7)
            draw.ellipse((12, 12, 244, 244), outline=ink, width=2)
            compass = name == 'Heading'
            count = 36 if compass else (len(labels) - 1) * 5
            for tick in range(count if compass else count + 1):
                angle = math.radians(tick * 360 / count if compass else -120 + tick * 240 / count)
                major = tick % (9 if compass else 5) == 0

                def point(distance, angle=angle):
                    return (128 + math.sin(angle) * distance, 128 - math.cos(angle) * distance)
                draw.line([point(106), point(91 if major else 99)], fill=ink, width=3 if major else 2)
                if major:
                    draw.text(point(77), labels[tick // (9 if compass else 5)], font=font, anchor='mm', fill=ink)
            draw.text((128, 173), title, font=small, anchor='mm', fill=ink)
            draw.text((128, 191), unit, font=small, anchor='mm', fill=ink)
            image.save(TEXTURES / (name.lower() + ('_lit' if night else '') + '.dds'))
            finish(TEXTURES / (name.lower() + ('_lit' if night else '') + '.dds'), 'mips')
    Image.new('RGB', (4, 4), (222, 188, 124)).save(TEXTURES / 'needle.dds')
    Image.new('RGB', (4, 4), (128, 128, 255)).save(TEXTURES / 'flat_n.dds')


def dial_properties(lit_donor, day_donor, filename, night):
    material = N.NiMaterialProperty()
    material.diffuse_color.r = material.diffuse_color.g = material.diffuse_color.b = 1
    material.ambient_color.r = material.ambient_color.g = material.ambient_color.b = 1
    material.alpha = 1
    path = ('textures\\drivables\\b29\\' + filename + '.dds').encode()
    if night:
        shader = private_no_lighting(lit_donor)
        shader.shader_flags.sf_vertex_alpha = 0
        shader.shader_flags.sf_alpha_texture = 0
        shader.shader_flags_2.sf_2_z_buffer_write = 1
        shader.file_name = path
        shader.falloff_start_angle = shader.falloff_start_opacity = 1
        material.emissive_color.r = material.emissive_color.g = material.emissive_color.b = 1
    else:
        shader = private_shader(day_donor)
        textures = shader.texture_set = N.BSShaderTextureSet()
        textures.num_textures = 6
        textures.textures.update_size()
        textures.textures[0] = path
        textures.textures[1] = b'textures\\drivables\\b29\\flat_n.dds'
    return [material, shader]


def cockpit(body, lit_donor, day_donor, housing_props):
    dial_textures()
    panel = make_node('PlaneInstruments', PANEL)
    panel.rotation.m_11 = panel.rotation.m_33 = math.cos(PANEL_TILT)
    panel.rotation.m_13 = -math.sin(PANEL_TILT)
    panel.rotation.m_31 = math.sin(PANEL_TILT)
    body.add_child(panel)
    panel.add_child(box('PlaneInstrumentHousing', (1.6, 0, 0), (1.6, 15, 15), housing_props))
    day = make_node('PlaneCockpitDay', (0, 0, 0))
    night = make_node('PlaneCockpitNight', (0, 0, 0))
    night.flags |= 1
    panel.add_child(day)
    panel.add_child(night)
    for index, (name, _, _, _) in enumerate(DIALS):
        y = DIAL_SPACING * (1 if index % 2 == 0 else -1)
        z = DIAL_SPACING * (1 if index < 2 else -1)
        for lit, parent in ((False, day), (True, night)):
            obj = face('PlaneFace' + name + ('Lit' if lit else ''), DIAL_RADIUS,
                       dial_properties(lit_donor, day_donor, name.lower() + ('_lit' if lit else ''), lit))
            obj.translation.x, obj.translation.y, obj.translation.z = -.08, y, z
            parent.add_child(obj)
        pivot = make_node('PlaneDial' + name, (-.20, y, z))
        panel.add_child(pivot)
        for lit in (False, True):
            needle = geometry('PlaneNeedle' + ('Night' if lit else 'Day') + name,
                              [(0, -.18, -.7), (0, -.08, 4.1), (0, .08, 4.1), (0, .18, -.7)],
                              [(0, 1, 2), (0, 2, 3)], dial_properties(lit_donor, day_donor, 'needle', lit))
            if lit:
                needle.flags |= 1
            pivot.add_child(needle)
        cap = face('PlaneDialHub' + name, .4, dial_properties(lit_donor, day_donor, 'needle', False))
        cap.translation.x = -.04
        pivot.add_child(cap)
    return {'dials': [d[0] for d in DIALS], 'mount': list(PANEL), 'tilt': PANEL_TILT,
            'radius': DIAL_RADIUS, 'full_scale': {'speed_mph': 300, 'height_m': 3000, 'climb_ms': 15}}


def effects(root, archive):
    trail = archive.extract(r'meshes\effects\ambient\fxwaterspray01.nif')
    dust = archive.extract(VERTIBIRD)
    spray = archive.extract(r'meshes\effects\watersplash.nif')
    sparks = archive.extract(r'meshes\effects\trapcomputersparksfx.nif')
    systems = []
    for side, position in TRAILS:
        tip = fx_node('PlaneTrail' + side)
        tip.translation.x, tip.translation.y, tip.translation.z = position
        fx_system(trail, b'Strips', 'PlaneVapour' + side, tip, False)
        root.add_child(tip)
        systems.append(('PlaneTrail' + side, 'PlaneVapour' + side))
    for side, position in WASH:
        source = fx_node('PlaneWashSource' + side)
        source.translation.x, source.translation.y, source.translation.z = position
        root.add_child(source)
        systems.append(('PlaneWashSource' + side, []))
        patch = fx_node('PlaneWash' + side)
        patch.translation.x, patch.translation.y, patch.translation.z = position[0], position[1], 24
        fx_system(dust, b'pTornadoWisps', 'PlaneDust' + side, patch, True)
        fx_extra(spray, b'pWater02', 'Spray', side, patch)
        fx_extra(dust, b'pTornadoDebris', 'Grit', side, patch)
        fx_extra(sparks, b'pShocks01', 'Sparks', side, patch)
        root.add_child(patch)
        systems.append(('PlaneWash' + side, ['PlaneDust' + side, 'PlaneSpray' + side,
                                             'PlaneGrit' + side, 'PlaneSparks' + side]))
    for index, position in enumerate(SMOKE):
        mount = fx_node('PlaneSmokeSource%d' % index)
        mount.translation.x, mount.translation.y, mount.translation.z = position
        fx_extra(dust, b'pTornadoWisps', 'Smoke', str(index), mount)
        root.add_child(mount)
        systems.append(('PlaneSmokeSource%d' % index, 'PlaneSmoke%d' % index))
    return systems


def strip_effects(root):
    for child in list(root.children):
        if child and child.name in FX_BRANCHES:
            root.remove_child(child)


def hull_inset(points):
    #the greedy simplification fitted_collision runs, measured without building the shape
    selected = sorted(set(points.argmin(axis=0)) | set(points.argmax(axis=0)))
    while True:
        hull = ConvexHull(points[selected])
        error = (points @ hull.equations[:, :3].T + hull.equations[:, 3]).max(axis=1)
        if error.max() <= 1.5 or len(selected) == 64:
            return float(error.max())
        selected.append(int(error.argmax()))


def fitted_hulls(points, name, report, depth=0):
    """a 64-vertex hull cannot wrap a whole bomber panel, so halve a part until the fit holds"""
    points = np.asarray(points, dtype=float)
    if depth < 4 and hull_inset(points) > 2.9:
        axis = int(np.argmax(points.max(0) - points.min(0)))
        middle = (points[:, axis].min() + points[:, axis].max()) * .5
        overlap = (points[:, axis].max() - points[:, axis].min()) * .05
        low = points[points[:, axis] <= middle + overlap]
        high = points[points[:, axis] >= middle - overlap]
        if 4 <= len(low) < len(points) and 4 <= len(high) < len(points):
            return fitted_hulls(low, name + '_a', report, depth + 1) + \
                fitted_hulls(high, name + '_b', report, depth + 1)
    child, fit = fitted_collision(points)
    report.append(dict(part=name, points=len(points), **fit))
    return [child]


def collision(sources, report):
    shape = N.bhkListShape()
    shape.material.material = 5
    fuselage = np.vstack([sources['NV_B29Hanger:0'].verts, sources['NV_B29Hanger00:0'].verts])
    wing = sources['NV_B29Hanger05:0']
    cowls = sources['NV_B29Hanger06:0']
    fin = sources['NV_B29Hanger03:0']
    stab = sources['NV_B29Hanger10:0']
    parts = []
    for name, low, high in COLLISION_BANDS:
        parts.append((name, fuselage[(fuselage[:, 0] >= low) & (fuselage[:, 0] <= high)]))
    for side, sign in (('wing_left', 1), ('wing_right', -1)):
        parts.append((side, wing.verts[wing.verts[:, 1] * sign >= 0]))
    for comp, name in ((0, 'nacelle_inboard_left'), (2, 'nacelle_outboard_left'),
                       (1, 'nacelle_inboard_right'), (3, 'nacelle_outboard_right')):
        parts.append((name, cowls.verts[[cowls.comps[i] == comp for i in range(len(cowls.verts))]]))
    parts.append(('fin', fin.verts[[fin.comps[i] == 0 for i in range(len(fin.verts))]]))
    for comp, name in ((1, 'stabiliser_left'), (0, 'stabiliser_right')):
        parts.append((name, stab.verts[[stab.comps[i] == comp for i in range(len(stab.verts))]]))
    for name, points in parts:
        for child in fitted_hulls(points, name, report):
            shape.add_shape(child)
    for i in range(shape.num_unknown_ints):
        shape.unknown_ints[i] = 0
    return shape


def rigid_body(root, shape):
    body = root.collision_object.body
    body.shape = shape
    body.mass = MASS
    body.center.x, body.center.y, body.center.z, body.center.w = \
        CENTRE[0] / 7, CENTRE[1] / 7, CENTRE[2] / 7, 0
    body.translation.x = body.translation.y = body.translation.z = body.translation.w = 0
    body.rotation.x = body.rotation.y = body.rotation.z = 0
    body.rotation.w = 1
    body.motion_system = 3
    body.quality_type = 5
    body.max_linear_velocity = 1300
    body.max_angular_velocity = 3
    body.linear_damping = 0
    body.angular_damping = 0.03
    body.friction = 0.55
    body.restitution = 0.05
    body.havok_col_filter.layer = body.havok_col_filter_copy.layer = 35
    for row in range(1, 4):
        for col in range(1, 5):
            setattr(body.inertia, 'm_%d%d' % (row, col), 0)
    #authored in havok lengths squared, the runtime rebuilds the tensor from the body
    for i, value in enumerate(INERTIA, 1):
        setattr(body.inertia, 'm_%d%d' % (i, i), value * 100)


def geometry_bounds(root):
    low = np.array([1e9, 1e9, 1e9])
    high = -low
    for obj in root.tree():
        if isinstance(obj, N.NiTriBasedGeom):
            transform = obj.get_transform(root)
            points = np.array([(v * transform).as_list() for v in obj.data.vertices])
            low = np.minimum(low, points.min(0))
            high = np.maximum(high, points.max(0))
    return low, high


def dent_profile(root):
    parts = []
    for name in ('PlaneMesh_body', 'PlaneMesh_wingL', 'PlaneMesh_wingR'):
        obj = find(root, name)
        obj.data.keep_flags |= 0x1F
        obj.data.radius += 24
        assert len(obj.data.tangents) == obj.data.num_vertices, name
        parts.append((name, obj.data.num_vertices, obj.data.num_triangles))
    header = '#pragma once\n\nnamespace BodyDent\n{\n\tinline constexpr Profile kB29Profile = '
    header += '{0x000C39,"b29",{0,0,0},{1,1,1},{{0,0,0},{0,0,0}},0,3,{'
    header += ','.join('{"%s",%d,%d}' % part for part in parts) + '}};\n}\n'
    (ROOT / 'dynamics/GeneratedB29DentProfile.h').write_text(header)
    return parts


def wreck(data, root):
    strip_effects(root)
    root.name = b'b29_wreck'
    for obj in root.tree():
        if isinstance(obj, N.NiTriBasedGeom):
            if not obj.data.has_vertex_colors:
                obj.data.has_vertex_colors = True
                obj.data.vertex_colors.update_size()
                for colour in obj.data.vertex_colors:
                    colour.r = colour.g = colour.b = colour.a = 1
            for prop in obj.properties:
                if isinstance(prop, N.BSShaderPPLightingProperty):
                    prop.shader_flags_2.sf_2_vertex_colors = 1
            for colour in obj.data.vertex_colors:
                colour.r *= .32
                colour.g *= .29
                colour.b *= .27
            if obj.name.startswith(b'PlaneBlade'):
                for vertex in obj.data.vertices:
                    vertex.z += max(0.0, math.hypot(vertex.x, vertex.y) - 30) * .35
                obj.data.update_center_radius()
        if isinstance(obj, N.NiAVObject) and obj.name.startswith(b'PlaneGear'):
            angle = .38
            obj.rotation.m_11 = obj.rotation.m_33 = math.cos(angle)
            obj.rotation.m_13 = -math.sin(angle)
            obj.rotation.m_31 = math.sin(angle)
    with (OUT / 'b29_wreck.nif').open('wb') as stream:
        data.write(stream)


REQUIRED = ['Bip01', 'Base', 'RotControl', 'Body', 'PlaneAileronL', 'PlaneAileronR', 'PlaneFlapL',
            'PlaneFlapR', 'PlaneElevator', 'PlaneRudder', 'PlaneMesh_body', 'PlaneMesh_wingL',
            'PlaneMesh_wingR', 'PlaneCockpitDay', 'PlaneCockpitNight'] \
    + [n for i in range(3) for n in ('PlaneGear%d' % i, 'PlaneSteer%d' % i, 'PlaneWheel%d' % i)] \
    + [n for i in range(4) for n in ('PlanePropMount%d' % i, 'PlaneProp%d' % i, 'PlaneBlade%d' % i,
                                     'PlaneHub%d' % i, 'PlaneBlur%d' % i)] \
    + [n for n, _ in MARKERS] \
    + [p + d[0] for d in DIALS for p in ('PlaneDial', 'PlaneFace', 'PlaneDialHub',
                                         'PlaneNeedleDay', 'PlaneNeedleNight')] \
    + ['PlaneFace' + d[0] + 'Lit' for d in DIALS] \
    + [n + s for s in 'LR' for n in ('PlaneTrail', 'PlaneVapour', 'PlaneWashSource', 'PlaneWash',
                                     'PlaneDust', 'PlaneSpray', 'PlaneGrit', 'PlaneSparks')] \
    + [n % i for i in range(4) for n in ('PlaneSmokeSource%d', 'PlaneSmoke%d')]
#the rest pose must reproduce the donor, so every moved shape is checked against its source surface
MOVED = {'PlaneMesh_wheel0': 'NV_B29Hanger02:0', 'PlaneMesh_strut0': 'NV_B29Hanger02:0',
         'PlaneMesh_wheel1': 'NV_B29Hanger11:0', 'PlaneMesh_strut1': 'NV_B29Hanger11:0',
         'PlaneMesh_wheel2': 'NV_B29Hanger11:0', 'PlaneMesh_strut2': 'NV_B29Hanger11:0',
         'PlaneMesh_gearDoor0': 'NV_B29Hanger04:0', 'PlaneMesh_gearDoor1': 'NV_B29Hanger10:0',
         'PlaneMesh_gearDoor2': 'NV_B29Hanger10:0', 'PlaneMesh_PlaneAileronL': 'NV_B29Hanger05:0',
         'PlaneMesh_PlaneAileronR': 'NV_B29Hanger05:0', 'PlaneMesh_PlaneFlapL': 'NV_B29Hanger05:0',
         'PlaneMesh_PlaneFlapR': 'NV_B29Hanger05:0', 'PlaneMesh_wingL': 'NV_B29Hanger05:0',
         'PlaneMesh_wingR': 'NV_B29Hanger05:0', 'PlaneMesh_PlaneElevator': 'NV_B29Hanger10:0',
         'PlaneMesh_PlaneRudder': 'NV_B29Hanger03:0'}


def surface_gap(points, mesh):
    """largest distance from a sample point to the donor surface it was cut from"""
    tris = np.array(mesh.tris)
    a, b, c = mesh.verts[tris[:, 0]], mesh.verts[tris[:, 1]], mesh.verts[tris[:, 2]]
    ab, ac = b - a, c - a
    normal = np.cross(ab, ac)
    length = np.linalg.norm(normal, axis=1)
    keep = length > 1e-9
    a, ab, ac, unit = a[keep], ab[keep], ac[keep], normal[keep] / length[keep][:, None]
    d00, d01, d11 = (ab * ab).sum(1), (ab * ac).sum(1), (ac * ac).sum(1)
    den = d00 * d11 - d01 * d01
    worst = 0.0
    for point in points:
        ap = point - a
        v = (d11 * (ap * ab).sum(1) - d01 * (ap * ac).sum(1)) / den
        w = (d00 * (ap * ac).sum(1) - d01 * (ap * ab).sum(1)) / den
        near = (v >= -1e-4) & (w >= -1e-4) & (v + w <= 1 + 1e-4)
        worst = max(worst, float(np.where(near, np.abs((ap * unit).sum(1)), np.inf).min()))
    return worst


def verify(sources, report):
    archives = [BSAReader(BSA.with_name(f)) for f in ('Fallout - Textures.bsa', 'Fallout - Textures2.bsa')]
    checks = {}
    for filename in ('b29_onebody.nif', 'b29_wreck.nif'):
        data = load(OUT / filename)
        assert data.version == 0x14020007 and data.user_version == 11 and data.user_version_2 == 34, filename
        root = data.roots[0]
        assert root.name == (filename[:-4].replace('_onebody', '')).encode(), root.name
        nodes = list(root.tree())
        live = filename == 'b29_onebody.nif'
        names = {n.name.decode() for n in nodes if isinstance(n, N.NiAVObject)}
        if live:
            missing = [n for n in REQUIRED if n not in names]
            assert not missing, missing
        bounds = np.array(report['bounds']).reshape(2, 3)
        shaders, triangles, agreement = set(), 0, []
        for obj in nodes:
            if isinstance(obj, N.NiAVObject):
                assert np.linalg.det(np.array(obj.rotation.as_list())) > .99, obj.name
                assert not obj.controller or isinstance(obj, N.NiParticleSystem), obj.name
            if isinstance(obj, N.NiTriBasedGeom):
                transform = obj.get_transform(root)
                points = np.array([(v * transform).as_list() for v in obj.data.vertices])
                assert np.isfinite(points).all(), obj.name
                if live:
                    assert (points >= bounds[0] - .1).all() and (points <= bounds[1] + .1).all(), \
                        (obj.name, points.min(0), points.max(0))
                normals = np.array([n.as_list() for n in obj.data.normals])
                assert np.allclose(np.linalg.norm(normals, axis=1), 1, atol=.015), obj.name
                faces = np.array(list(obj.data.get_triangles()))
                triangles += len(faces)
                geometric = np.cross(points[faces[:, 1]] - points[faces[:, 0]],
                                     points[faces[:, 2]] - points[faces[:, 0]])
                #the propeller mount turns the blades, so compare winding and shading in one frame
                vertex = (normals @ np.array(transform.get_matrix_33().as_list()))[faces].sum(1)
                agreement.append((obj.name.decode(), len(faces),
                                  float(((geometric * vertex).sum(1) > 0).mean())))
                for prop in obj.properties:
                    if isinstance(prop, (N.BSShaderPPLightingProperty, N.BSShaderNoLightingProperty)):
                        assert id(prop) not in shaders, ('shared shader', obj.name)
                        shaders.add(id(prop))
            paths = list(obj.textures) if isinstance(obj, N.BSShaderTextureSet) else \
                [obj.file_name] if isinstance(obj, N.BSShaderNoLightingProperty) else []
            for raw in paths:
                path = raw.decode().replace('\\', '/').lower()
                if path:
                    assert (ROOT / 'mod' / path).is_file() or \
                        any(a.extract(path) is not None for a in archives), path
        outward = [row for row in agreement if row[1] >= 100 and row[2] < .8]
        assert not outward, outward
        checks[filename] = {'triangles': triangles, 'shapes': len(agreement),
                            'worst_winding_agreement': min(r[2] for r in agreement)}
        if not live:
            continue
        for name, source in MOVED.items():
            obj = find(root, name)
            transform = obj.get_transform(root)
            step = max(1, obj.data.num_vertices // 64)
            sample = [np.array((obj.data.vertices[i] * transform).as_list())
                      for i in range(0, obj.data.num_vertices, step)]
            gap = surface_gap(sample, sources[source])
            assert gap < .01, (name, gap)
            checks.setdefault('rest_pose_gap', {})[name] = round(gap, 6)
        for i in range(4):
            axis = np.array([0, 0, 1]) @ np.array(find(root, 'PlanePropMount%d' % i).rotation.as_list())
            assert np.allclose(axis, [1, 0, 0]), i
            blur = find(root, 'PlaneBlur%d' % i)
            assert blur.flags & 1 and not find(root, 'PlaneBlade%d' % i).flags & 1
            assert any(isinstance(p, N.NiAlphaProperty) for p in blur.properties)
            mount = find(root, 'PlanePropMount%d' % i)
            assert np.allclose(mount.translation.as_list(), PROPS[i])
            tip = max(math.hypot(v.x, v.y) for v in find(root, 'PlaneBlade%d' % i).data.vertices)
            assert abs(tip - BLADE_TIP) < .01, tip
        for name in REQUIRED:
            if name.startswith(('PlaneVapour', 'PlaneDust', 'PlaneSpray', 'PlaneGrit',
                                'PlaneSparks', 'PlaneSmoke')) and 'Source' not in name:
                obj = find(root, name)
                assert isinstance(obj, N.NiParticleSystem), name
                assert isinstance(obj.controller, N.NiPSysEmitterCtlr) and obj.controller.target is obj, name
                interpolator = obj.controller.interpolator
                assert isinstance(interpolator, N.NiFloatInterpolator) and not interpolator.data, name
        shell = Mesh.of(find(root, 'PlaneMesh_body'), root, remap=False)
        glass = Mesh.of(find(root, 'PlaneMesh_glass'), root, remap=False)
        cabin = ConvexHull(np.vstack([shell.verts[shell.verts[:, 0] > 300], glass.verts]))
        def contained(point):
            return float((cabin.equations[:, :3] @ np.asarray(point) + cabin.equations[:, 3]).max())
        for name, position in MARKERS[:3]:
            assert contained(position) < 0, (name, contained(position))
        panel = find(root, 'PlaneInstruments')
        for obj in panel.tree():
            if isinstance(obj, N.NiTriBasedGeom):
                transform = obj.get_transform(root)
                worst = max(contained((v * transform).as_list()) for v in obj.data.vertices)
                assert worst < 0, (obj.name, worst)
                checks['instrument_inset'] = round(min(checks.get('instrument_inset', 0), worst), 3)
        body = root.collision_object.body
        assert body.shape.num_sub_shapes == report['collision_parts']
        planes = []
        for part in body.shape.sub_shapes:
            assert isinstance(part, N.bhkConvexVerticesShape) and part.num_vertices <= 64
            corners = np.array([v.as_list()[:3] for v in part.vertices])
            equations = np.array([n.as_list() for n in part.normals])
            assert np.isfinite(corners).all() and np.isfinite(equations).all()
            assert (equations[:, :3] @ corners.T + equations[:, 3, None] < .001).all()
            planes.append(equations)
        def solid(point):
            p = np.asarray(point, dtype=float) / 7
            return any((e[:, :3] @ p + e[:, 3] < .001).all() for e in planes)
        for sign in (1, -1):
            #the wing at |y| 1400 spans x -285..-25 and z 278..310, the outer panel must stop the plane
            assert solid([-155, sign * 1400, 295]), sign
            assert not solid([80, sign * 1400, 60]), sign
            assert solid([100, sign * 349.79, 240]), 'inboard nacelle'
            assert solid([50, sign * 789.79, 250]), 'outboard nacelle'
            assert not solid([100, sign * 349.79, 40]), 'open air under the nacelle'
        assert solid([0, 0, 225]) and solid([700, 0, 250]) and solid([-1400, 0, 320])
        assert not solid([0, 0, 40]) and not solid([-1400, 0, 60])
    return checks


def main():
    archive = BSAReader(BSA)
    hangar = donor(archive, HANGAR)
    source_root = hangar.roots[0]
    sources = {obj.name.decode(): Mesh.of(obj, source_root)
               for obj in source_root.tree() if isinstance(obj, N.NiTriBasedGeom)}
    source_triangles = sum(len(m.tris) for m in sources.values())

    rig = load(ROOT / 'mod/meshes/drivables/hoverbike/hoverbike_onebody.nif')
    root = rig.roots[0]
    root.name = b'b29'
    control = find(root, 'RotControl')
    for child in list(control.children):
        control.remove_child(child)
    for obj in root.tree():
        if isinstance(obj, N.NiAVObject):
            obj.controller = None
    body = make_node('Body', (0, 0, 0))
    control.add_child(body)

    targets = {}
    for i, (pivot, steer) in enumerate(zip(GEAR, STEER)):
        leg = make_node('PlaneGear%d' % i, pivot)
        body.add_child(leg)
        oleo = make_node('PlaneSteer%d' % i, steer)
        leg.add_child(oleo)
        spin = make_node('PlaneWheel%d' % i, (0, 0, 0))
        oleo.add_child(spin)
        hub = tuple(pivot[a] + steer[a] for a in range(3))
        targets['gearDoor%d' % i] = (leg, pivot, None)
        targets['strut%d' % i] = (oleo, hub, None)
        targets['wheel%d' % i] = (spin, hub, None)
    for sign in (1, -1):
        side = 'L' if sign > 0 else 'R'
        #both sides share the +y hinge sense so the runtime's opposed aileron
        #angles deflect differentially and its equal flap angles deflect together
        axis = (SWEEP * sign, 1, DIHEDRAL * sign)
        for part, low, high in (('Aileron', AILERON[0], AILERON[1]), ('Flap', FLAPS[0][0], FLAPS[1][1])):
            span = (low + high) * .5
            name = 'Plane' + part + side
            targets[name] = hinge(body, name, (hinge_x(span), sign * span, hinge_z(span)), axis)
    for name, pivot in (('PlaneElevator', (ELEVATOR_X, 0, 308.1)), ('PlaneRudder', (RUDDER_X, 0, RUDDER_PIVOT_Z))):
        node = make_node(name, pivot)
        body.add_child(node)
        targets[name] = (node, pivot, None)
    for name, position in MARKERS:
        body.add_child(make_node(name, position))

    def nose(comp):
        if comp in (0, 1):
            return 'wheel0'
        if comp in TAIL_SKID:
            return 'skid'
        if comp in NOSE_BAY:
            return 'nosebay'
        assert comp in NOSE_STRUT, comp
        return 'strut0'

    def engines(comp):
        if comp in HANGAR_PROPS:
            return None
        for leg, wheels in MAIN_WHEELS.items():
            if comp in wheels:
                return 'wheel%d' % leg
        if comp in GEAR_LEFT:
            return 'strut1'
        if comp in GEAR_RIGHT:
            return 'strut2'
        return 'enginebay'

    pieces = {}
    plain = [('NV_B29Hanger:0', lambda c: 'body'), ('NV_B29Hanger00:0', lambda c: 'tube'),
             ('NV_B29Hanger01:0', lambda c: 'cockpit'), ('NV_B29Hanger02:0', nose),
             ('NV_B29Hanger04:0', lambda c: 'gearDoor0' if c in (11, 12) else 'panels'),
             ('NV_B29Hanger06:0', lambda c: 'engines'), ('NV_B29Hanger07:0', lambda c: 'glass'),
             ('NV_B29Hanger08:0', lambda c: 'liner'), ('NV_B29Hanger11:0', engines),
             ('NV_B29Hanger12:0', lambda c: 'backplate'), ('NV_B29Hanger13:0', lambda c: 'art')]
    for name, assign in plain:
        mesh = sources[name]
        for group, triangles in whole(mesh, assign).items():
            pieces[group] = (mesh, triangles)
    for name, plan in (('NV_B29Hanger05:0', wing_plan()), ('NV_B29Hanger03:0', fin_plan()),
                       ('NV_B29Hanger10:0', stabiliser_plan())):
        cut, grouped = articulate(sources[name], plan)
        for group, triangles in grouped.items():
            pieces[group] = (cut, triangles)

    part_triangles = {}
    for group in sorted(pieces):
        mesh, triangles = pieces[group]
        node, offset, basis = targets.get(group, (body, (0, 0, 0), None))
        node.add_child(subset(mesh, triangles, 'PlaneMesh_' + group, offset, basis))
        part_triangles['PlaneMesh_' + group] = len(triangles)

    blur_source = next(obj for obj in donor(archive, VERTIBIRD).roots[0].tree()
                       if isinstance(obj, N.NiTriBasedGeom) and obj.name == b'PropBlurLeft')
    prop_data = donor(archive, PARTPROP)
    prop_shape = next(obj for obj in prop_data.roots[0].tree()
                      if isinstance(obj, N.NiTriBasedGeom) and obj.name == b'B29_PartProp:0')
    prop_mesh = Mesh.of(prop_shape, prop_data.roots[0], remap=False)
    blades = [t for t in prop_mesh.tris if 1 <= prop_mesh.comps[t[0]] <= 8]
    hubs = [t for t in prop_mesh.tris if prop_mesh.comps[t[0]] == 0 or prop_mesh.comps[t[0]] >= 9]
    prop_triangles = []
    for i, position in enumerate(PROPS):
        mount = make_node('PlanePropMount%d' % i, position)
        #map the donor propeller's z spin axis onto the plane's forward x
        mount.rotation.m_11, mount.rotation.m_13 = 0, -1
        mount.rotation.m_31, mount.rotation.m_33 = 1, 0
        spinner = make_node('PlaneProp%d' % i, (0, 0, 0))
        mount.add_child(spinner)
        body.add_child(mount)
        spinner.add_child(subset(prop_mesh, blades, 'PlaneBlade%d' % i))
        spinner.add_child(subset(prop_mesh, hubs, 'PlaneHub%d' % i))
        spinner.add_child(blur_disc(blur_source, 'PlaneBlur%d' % i, BLADE_TIP, BLADE_PLANE))
        prop_triangles.append(len(blades) + len(hubs) + len(list(blur_source.data.get_triangles())))

    shell = list(find(body, 'PlaneMesh_body').properties)
    lit_donor = next(p for p in sources['NV_B29Hanger09:0'].props if isinstance(p, N.BSShaderNoLightingProperty))
    day_donor = next(p for p in shell if isinstance(p, N.BSShaderPPLightingProperty))
    instruments = cockpit(body, lit_donor, day_donor, shell)
    from fit_b29_cabin import install as fit_cabin
    fit_cabin(root)

    collision_fit = []
    rigid_body(root, collision(sources, collision_fit))
    OUT.mkdir(parents=True, exist_ok=True)
    dent = dent_profile(root)
    fx = effects(root, archive)
    low, high = geometry_bounds(root)
    #float32 puts the tyre contact patches a hair under zero
    bounds = [int(math.floor(v + 1e-3)) for v in low] + [int(math.ceil(v - 1e-3)) for v in high]
    with (OUT / 'b29_onebody.nif').open('wb') as stream:
        rig.write(stream)
    live_triangles = sum(len(list(o.data.get_triangles())) for o in root.tree()
                         if isinstance(o, N.NiTriBasedGeom))
    wreck(rig, root)
    wreck_low, wreck_high = geometry_bounds(root)
    wreck_bounds = [int(math.floor(v + 1e-3)) for v in wreck_low] + \
        [int(math.ceil(v - 1e-3)) for v in wreck_high]

    report = {
        'source': HANGAR, 'propeller_source': PARTPROP, 'blur_source': VERTIBIRD,
        'rig_source': 'mod/meshes/drivables/hoverbike/hoverbike_onebody.nif',
        'source_triangles': source_triangles,
        'deleted_triangles': {'ao_rings': len(sources['NV_B29Hanger09:0'].tris),
                              'hangar_propellers': sum(1 for t in sources['NV_B29Hanger11:0'].tris
                                                       if sources['NV_B29Hanger11:0'].comps[t[0]] in HANGAR_PROPS)},
        'part_triangles': part_triangles, 'live_triangles': live_triangles,
        'triangle_ledger': {'source': source_triangles,
                            'kept': source_triangles - len(sources['NV_B29Hanger09:0'].tris)
                            - sum(1 for t in sources['NV_B29Hanger11:0'].tris
                                  if sources['NV_B29Hanger11:0'].comps[t[0]] in HANGAR_PROPS),
                            'after_cuts': sum(part_triangles.values()),
                            'propellers': sum(prop_triangles),
                            'instruments': live_triangles - sum(part_triangles.values()) - sum(prop_triangles)},
        'propeller_hubs': [list(p) for p in PROPS], 'propeller_triangles': prop_triangles,
        'propeller_tip_radius': BLADE_TIP,
        'gear_pivots': [list(p) for p in GEAR], 'gear_steer_local': [list(p) for p in STEER],
        'wheel_centres': [[GEAR[i][a] + STEER[i][a] for a in range(3)] for i in range(3)],
        'wheel_radii': WHEEL_RADIUS,
        'centre_of_mass': list(CENTRE), 'mass': MASS, 'inertia_kg_m2': list(INERTIA),
        'collision_parts': len(collision_fit), 'collision_fit': collision_fit,
        'bounds': bounds, 'wreck_bounds': wreck_bounds,
        'pilot_seat': find(root, 'PlaneSeat').translation.as_list(), 'passenger_seat': list(MARKERS[1][1]),
        'camera': list(MARKERS[2][1]), 'exit': list(MARKERS[3][1]),
        'dent_parts': [{'name': n, 'vertices': v, 'triangles': t} for n, v, t in dent],
        'effects': [{'node': n, 'systems': s if isinstance(s, list) else [s]} for n, s in fx],
        'cockpit': instruments,
        'hinge_line': {'x_at_136': hinge_x(136), 'x_at_1700': hinge_x(1700),
                       'z_at_136': hinge_z(136), 'z_at_1700': hinge_z(1700),
                       'sweep': SWEEP, 'dihedral': DIHEDRAL},
        'outputs': ['b29_onebody.nif', 'b29_wreck.nif'],
    }
    report['checks'] = verify(sources, report)
    (OUT / 'build_report.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({k: report[k] for k in ('source_triangles', 'live_triangles', 'collision_parts',
                                             'bounds', 'dent_parts', 'checks')}, indent=1))


if __name__ == '__main__':
    main()
