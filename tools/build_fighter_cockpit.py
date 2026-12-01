"""Author the fighter's pilot station without changing its flight rig."""
import math
from pathlib import Path
from texture_finish import finish

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from build_boat02 import geometry, private_shader
from build_small_plane_cockpit import face
from build_vertibird_onebody import find, make_node
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
TEXTURES = ROOT / 'mod/textures/drivables/fighter_jet'
PANEL = (124, 0, 160)
TILT = .18
DIALS = [('Speed', 8.5, 7), ('Height', -8.5, 7),
         ('Heading', 8.5, -8.5), ('Climb', -8.5, -8.5)]
GRIPS = {'L': (104, 14, 167.2), 'R': (104, -14, 167.2)}
PEDALS = {'L': (85, 12, 110.2), 'R': (85, -12, 110.2)}


def textures():
    TEXTURES.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(51027)
    colors = {'paint': (48, 57, 54), 'panel': (28, 33, 34), 'rubber': (22, 23, 22),
              'metal': (111, 115, 109), 'canvas': (83, 77, 51), 'red': (119, 38, 27)}
    for name, color in colors.items():
        noise = rng.normal(0, 1.2 if name == 'rubber' else 2.2, (512, 512, 1))
        pixels = np.clip(np.array(color) + noise, 0, 255).astype(np.uint8)
        if name == 'canvas':
            pixels[::3] = np.minimum(pixels[::3].astype(int) + 5, 255)
            pixels[:, ::3] = np.minimum(pixels[:, ::3].astype(int) + 3, 255)
        image = Image.fromarray(pixels, 'RGB')
        draw = ImageDraw.Draw(image)
        if name in ('paint', 'metal'):
            for _ in range(65):
                x, y = rng.integers(0, 512, 2)
                color = (83, 87, 79) if name == 'paint' else (88, 90, 83)
                draw.line((int(x), int(y), int(x + rng.integers(2, 11)), int(y + 1)), fill=color)
        image.save(TEXTURES / (name + '.dds'))
        finish(TEXTURES / (name + '.dds'), 'dxt1')
    normal = np.zeros((64, 64, 4), dtype=np.uint8)
    normal[:, :, :3] = (128, 128, 255)
    normal[:, :, 3] = 30
    Image.fromarray(normal, 'RGBA').save(TEXTURES / 'cockpit_n.dds')
    labels = Image.new('RGB', (512, 512), colors['panel'])
    draw = ImageDraw.Draw(labels)
    font = '/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf'
    titles = ['', 'THROTTLE', 'IDLE     MIL', 'ELECTRICAL',
              'BAT    GEN    LIGHTS', 'ARMAMENT', 'MASTER SAFE', 'DO NOT STEP']
    for i, title in enumerate(titles):
        draw.text((256, i * 64 + 32), title,
                  font=ImageFont.truetype(font, 24 if len(title) > 16 else 28),
                  anchor='mm', fill=(200, 191, 160))
    labels.save(TEXTURES / 'placards.dds')
    #the labels are small text, block compression would smear them
    finish(TEXTURES / 'placards.dds', 'mips')


def material(donor, texture, gloss=12):
    shader = private_shader(next(p for p in donor if isinstance(p, N.BSShaderPPLightingProperty)))
    shader.texture_set = N.BSShaderTextureSet()
    shader.texture_set.num_textures = 6
    shader.texture_set.textures.update_size()
    shader.texture_set.textures[0] = ('textures\\drivables\\fighter_jet\\' + texture + '.dds').encode()
    shader.texture_set.textures[1] = b'textures\\drivables\\fighter_jet\\cockpit_n.dds'
    shader.shader_flags.sf_specular = 1
    shader.shader_flags.sf_vertex_alpha = 0
    shader.shader_flags.sf_alpha_texture = 0
    prop = N.NiMaterialProperty()
    prop.diffuse_color.r = prop.diffuse_color.g = prop.diffuse_color.b = 1
    prop.ambient_color.r = prop.ambient_color.g = prop.ambient_color.b = 1
    prop.specular_color.r = prop.specular_color.g = prop.specular_color.b = .25
    prop.glossiness = gloss
    prop.alpha = 1
    return [prop, shader]


def outline(width, height, radius, center=(0, 0)):
    points = []
    for sx, sy, angle in [(1, 1, 0), (-1, 1, 90), (-1, -1, 180), (1, -1, 270)]:
        for a in np.linspace(angle, angle + 90, 7):
            r = math.radians(a)
            points.append((center[0] + sx * (width - radius) + radius * math.cos(r),
                           center[1] + sy * (height - radius) + radius * math.sin(r)))
    return np.array(points)


def prism(name, edge, low, high, props, axis=0, bevel=.3):
    edge = np.array(edge, dtype=float)
    center = edge.mean(0)
    inner = center + (edge - center) * (1 - bevel / np.min(np.ptp(edge, axis=0) / 2))
    count = len(edge)
    vertices, triangles = [], []
    for depth, ring in [(low, inner), (low + bevel, edge), (high - bevel, edge), (high, inner)]:
        for a, b in ring:
            point = [0., 0., 0.]
            point[axis], point[(axis + 1) % 3], point[(axis + 2) % 3] = depth, a, b
            vertices.append(point)
    for ring in range(3):
        for i in range(count):
            a, b = ring * count + i, ring * count + (i + 1) % count
            triangles.extend([(a, b, b + count), (a, b + count, a + count)])
    for ring, reverse in [(0, True), (3, False)]:
        start = len(vertices)
        vertices.extend(vertices[ring * count:(ring + 1) * count])
        for i in range(1, count - 1):
            tri = (start, start + i, start + i + 1)
            triangles.append(tri[::-1] if reverse else tri)
    return geometry(name, vertices, triangles, props)


def tube(name, path, radius, props, segments=12):
    path = np.array(path, dtype=float)
    radii = [radius] * len(path) if np.isscalar(radius) else radius
    vertices, triangles = [], []
    for i, center in enumerate(path):
        axis = path[min(i + 1, len(path) - 1)] - path[max(0, i - 1)]
        axis /= np.linalg.norm(axis)
        side = np.cross(axis, (0, 1, 0) if abs(axis[1]) < .9 else (1, 0, 0))
        side /= np.linalg.norm(side)
        up = np.cross(axis, side)
        for a in np.linspace(0, math.tau, segments, endpoint=False):
            vertices.append(center + radii[i] * (side * math.cos(a) + up * math.sin(a)))
    for i in range(len(path) - 1):
        for j in range(segments):
            a, b = i * segments + j, i * segments + (j + 1) % segments
            triangles.extend([(a, b, b + segments), (a, b + segments, a + segments)])
    for ring, reverse in [(0, True), (len(path) - 1, False)]:
        start = len(vertices)
        vertices.extend(vertices[ring * segments:(ring + 1) * segments])
        for j in range(1, segments - 1):
            tri = (start, start + j, start + j + 1)
            triangles.append(tri[::-1] if reverse else tri)
    return geometry(name, vertices, triangles, props)


def ring(name, y, z, profile, props, segments=48):
    vertices, triangles = [], []
    for x, radius in profile:
        vertices.extend((x, y + radius * math.cos(a), z + radius * math.sin(a))
                        for a in np.linspace(0, math.tau, segments, endpoint=False))
    for i in range(len(profile) - 1):
        for j in range(segments):
            a, b = i * segments + j, i * segments + (j + 1) % segments
            triangles.extend([(a, a + segments, b + segments), (a, b + segments, b)])
    return geometry(name, vertices, triangles, props)


def placard(name, center, width, height, row, props, axis=0):
    points = []
    for a, b in [(-1, -1), (-1, 1), (1, 1), (1, -1)]:
        point = list(center)
        point[(axis + 1) % 3] += a * width / 2
        point[(axis + 2) % 3] += b * height / 2
        points.append(point)
    shape = geometry(name, points, [(0, 1, 2), (0, 2, 3)], props)
    for uv, (u, v) in zip(shape.data.uv_sets[0], [(1, 1), (1, 0), (0, 0), (0, 1)]):
        uv.u, uv.v = u, (row + v) / 8
    if axis == 2:
        shape.data.set_triangles([(2, 1, 0), (3, 2, 0)])
        for normal in shape.data.normals:
            normal.x, normal.y, normal.z = 0, 0, 1
    shape.update_tangent_space()
    return shape


def batch(parent, name, prefixes):
    shapes = [s for s in parent.children if isinstance(s, N.NiTriBasedGeom)
              and s.name.decode().startswith(prefixes)]
    vertices, triangles, normals, uvs = [], [], [], []
    for shape in shapes:
        start = len(vertices)
        vertices.extend(p.as_list() for p in shape.data.vertices)
        normals.extend(p.as_list() for p in shape.data.normals)
        uvs.extend(p.as_list() for p in shape.data.uv_sets[0])
        triangles.extend(tuple(start + i for i in tri) for tri in shape.data.get_triangles())
    merged = geometry(name, vertices, triangles, list(shapes[0].properties))
    for normal, value in zip(merged.data.normals, normals):
        normal.x, normal.y, normal.z = value
    for uv, value in zip(merged.data.uv_sets[0], uvs):
        uv.u, uv.v = value
    merged.update_tangent_space()
    for shape in shapes:
        parent.remove_child(shape)
    parent.add_child(merged)


def install(body, donor, heavy):
    textures()
    materials = {name: material(donor, name, 40 if name == 'metal' else 12)
                 for name in ('paint', 'panel', 'rubber', 'metal', 'canvas', 'red', 'placards')}
    lining = find(body, 'PlaneMesh_cockpit')
    lining.num_properties = len(materials['paint'])
    lining.properties.update_size()
    for i, prop in enumerate(materials['paint']):
        lining.properties[i] = private_shader(prop) if isinstance(prop, N.BSShaderPPLightingProperty) else prop
    station = make_node('FighterCockpit', (0, 0, 0))
    body.add_child(station)
    panel = make_node('PlaneInstruments', PANEL)
    panel.rotation.m_11 = panel.rotation.m_33 = math.cos(TILT)
    panel.rotation.m_13 = -math.sin(TILT)
    panel.rotation.m_31 = math.sin(TILT)
    station.add_child(panel)
    edge = [(-20, -21), (20, -21), (22, -19), (22, 3), (18, 10),
            (10, 15), (0, 16), (-10, 15), (-18, 10), (-22, 3), (-22, -19)]
    panel.add_child(prism('FighterPanelHousing', edge, -.3, 4, materials['paint'], bevel=.8))
    panel.add_child(prism('FighterInstrumentPanel', np.array(edge) * .96, -1.1, -.35,
                         materials['panel'], bevel=.25))
    hood = [(3, y, z + 1) for y, z in edge[3:10]]
    panel.add_child(tube('FighterPaddedCoaming', hood, 1.25, materials['rubber'], 16))
    day, night = make_node('PlaneCockpitDay', (0, 0, 0)), make_node('PlaneCockpitNight', (0, 0, 0))
    night.flags |= 1
    panel.add_child(day)
    panel.add_child(night)
    for name, y, z in DIALS:
        panel.add_child(ring('FighterBezel' + name, y, z,
                            [(-1.2, 6.8), (-1.6, 6.9), (-2.8, 6.8), (-3.25, 6.45),
                             (-3.3, 5.95), (-2.45, 5.8)], materials['metal']))
        panel.add_child(ring('FighterSeal' + name, y, z,
                            [(-1.12, 7.1), (-1.3, 7.15), (-1.5, 6.85)], materials['rubber']))
        for lit, parent in [(False, day), (True, night)]:
            source = find(heavy, 'PlaneFace' + name + ('Lit' if lit else ''))
            dial = face('PlaneFace' + name + ('Lit' if lit else ''), 5.8, list(source.properties))
            dial.translation.x, dial.translation.y, dial.translation.z = -2.45, y, z
            parent.add_child(dial)
        pivot = make_node('PlaneDial' + name, (-2.65, y, z))
        panel.add_child(pivot)
        for lit in (False, True):
            source = find(heavy, 'PlaneNeedle' + ('Night' if lit else 'Day') + name)
            needle = geometry('PlaneNeedle' + ('Night' if lit else 'Day') + name,
                              [(0, -.14, -.7), (0, -.07, 4), (0, .07, 4), (0, .14, -.7)],
                              [(0, 1, 2), (0, 2, 3)], list(source.properties))
            if lit:
                needle.flags |= 1
            pivot.add_child(needle)
        cap = face('PlaneDialHub' + name, .38, materials['metal'])
        cap.translation.x = -.15
        pivot.add_child(cap)
        for i, (dy, dz) in enumerate([(-5.3, -5.3), (5.3, -5.3), (5.3, 5.3), (-5.3, 5.3)]):
            panel.add_child(tube(f'FighterGaugeScrew{name}{i}',
                                [(-1.15, y + dy, z + dz), (-1.5, y + dy, z + dz)],
                                .38, materials['metal'], 8))
    station.add_child(prism('FighterFloor', outline(38, 24, 4, (81, 0)), 108, 109.3,
                           materials['paint'], axis=2, bevel=.4))
    for side, sign in [('L', 1), ('R', -1)]:
        station.add_child(prism('FighterConsole' + side, outline(31, 4.4, 2, (86, sign * 20.2)),
                               129, 148, materials['paint'], axis=2, bevel=.7))
        station.add_child(prism('FighterConsoleTop' + side, outline(28, 3.85, 1.5, (87, sign * 20.2)),
                               147.9, 148.4, materials['panel'], axis=2, bevel=.15))
        station.add_child(tube('FighterCanopyRail' + side,
                              [(37, sign * 18, 165), (75, sign * 25.1, 168.4),
                               (108, sign * 24.2, 169), (123, sign * 20, 168)],
                              .65, materials['paint'], 10))
        p = PEDALS[side]
        station.add_child(prism('FighterPedal' + side, outline(6, 4.6, .8, (p[0], p[1])),
                               p[2] - .8, p[2], materials['metal'], axis=2, bevel=.2))
        for i in range(5):
            station.add_child(tube(f'FighterPedalTread{side}{i}',
                                  [(p[0] - 4 + i * 2, p[1] - 3.7, p[2] + .15),
                                   (p[0] - 4 + i * 2, p[1] + 3.7, p[2] + .15)],
                                  .25, materials['rubber'], 6))
    station.add_child(prism('FighterSeatPan', outline(18, 18, 5, (54, 0)), 129, 133,
                           materials['paint'], axis=2, bevel=.8))
    station.add_child(prism('PlanePilotSeat', outline(16.5, 16, 4, (54, 0)), 132, 135,
                           materials['canvas'], axis=2, bevel=1))
    station.add_child(prism('PlanePilotBack', outline(16, 19, 4, (0, 154)), 33, 37,
                           materials['canvas'], bevel=1))
    for y in (-11, -5.5, 0, 5.5, 11):
        station.add_child(tube('FighterSeatStitch' + str(y), [(37.1, y, 139), (37.1, y, 169)],
                              .12, materials['rubber'], 5))
    station.add_child(tube('FighterStickColumn', [(94, -3, 112), (94, -4, 140), (103, -14, 162)],
                          1.1, materials['metal'], 16))
    station.add_child(tube('FighterStickBoot', [(94, -3, z) for z in np.linspace(113, 125, 10)],
                          [4, 4.2, 3.3, 3.9, 3, 3.6, 2.8, 3.3, 2.2, 1.3], materials['rubber'], 20))
    station.add_child(tube('FighterStickGrip', [(104, -17, 167.2), (104, -16, 167.2),
                                             (104, -12, 167.2), (104, -11, 167.2)],
                          [1.1, 2.1, 2.1, 1.1], materials['rubber'], 16))
    station.add_child(tube('FighterGunButton', [(103.5, -11, 168.2), (103.5, -11, 169.0)],
                          .8, materials['red'], 12))
    station.add_child(tube('FighterTrigger', [(106, -14, 166), (107, -14, 163.7)],
                          .45, materials['metal'], 8))
    station.add_child(prism('FighterThrottleSlot', outline(9, .6, .4, (97, 20)), 148.4, 148.7,
                           materials['rubber'], axis=2, bevel=.08))
    station.add_child(tube('FighterThrottleLever', [(97, 20, 148.7), (102, 20, 164), (104, 14, 167.2)],
                          .65, materials['metal'], 10))
    station.add_child(tube('FighterThrottleGrip', [(104, 11.8, 167.2), (104, 16.2, 167.2)],
                          1.65, materials['rubber'], 16))
    station.add_child(placard('FighterThrottleLegend', (79, 20, 148.5), 13, 3, 1,
                             materials['placards'], axis=2))
    station.add_child(placard('FighterElectricalLegend', (106, -20, 148.5), 15, 3.2, 3,
                             materials['placards'], axis=2))
    for i in range(3):
        x, y = 96 - i * 7, -20
        station.add_child(prism('FighterSwitchBase' + str(i), outline(2.2, 2.2, .4, (x, y)),
                               148.4, 148.9, materials['metal'], axis=2, bevel=.1))
        station.add_child(tube('FighterSwitch' + str(i), [(x, y, 148.8), (x + .6, y, 150.9)],
                              .35, materials['metal'], 8))
        station.add_child(tube('FighterSwitchTip' + str(i), [(x + .6, y, 150.5), (x + .8, y, 151.3)],
                              .55, materials['rubber'], 8))
    batch(panel, 'FighterGaugeHardware', ('FighterGaugeScrew', 'FighterBezel'))
    batch(panel, 'FighterGaugeSeals', ('FighterSeal',))
    batch(station, 'FighterRubberDetails', ('FighterPedalTread', 'FighterSeatStitch', 'FighterSwitchTip'))
    batch(station, 'FighterSwitchHardware', ('FighterSwitchBase', 'FighterSwitch0', 'FighterSwitch1', 'FighterSwitch2'))
    count = sum(s.data.num_triangles for s in station.tree() if isinstance(s, N.NiTriBasedGeom))
    return {'panel': PANEL, 'panel_tilt': TILT, 'dials': DIALS, 'grips': GRIPS,
            'pedals': PEDALS, 'triangles': count,
            'shapes': sum(isinstance(s, N.NiTriBasedGeom) for s in station.tree()),
            'textures': [p.name for p in sorted(TEXTURES.glob('*.dds'))]}
