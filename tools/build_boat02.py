"""Build the vanilla Boat02a launch with a helm, seat and inboard screw drive."""
import io
import json
import math
import time
from pathlib import Path

if not hasattr(time, "clock"):
    time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N
import numpy as np
from scipy.spatial import ConvexHull, Delaunay
from bsa_archive import BSAReader
from build_phys_proxy import convex_shape
from build_vertibird_onebody import load, find, make_node
from add_vehicle_headlamp_lenses import build_disc, build_glow_disc

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "mod/meshes/drivables/boat02"
BSA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa")
MASS = 1800.0
LIFT = 107.0
DECK_RISE = 54.0
WATERLINE = 68.0
DECK_HEIGHT = 112.0


def private_shader(source):
    shader = N.BSShaderPPLightingProperty()
    for field in ("name", "smooth", "shader_type", "environment_map_scale", "texture_clamp_mode",
                  "texture_set", "refraction_strength", "refraction_fire_period", "unknown_float_4", "unknown_float_5"):
        setattr(shader, field, getattr(source, field))
    shader.shader_flags.deepcopy(source.shader_flags)
    shader.shader_flags_2.deepcopy(source.shader_flags_2)
    shader.emissive_color.deepcopy(source.emissive_color)
    return shader


def geometry(name, vertices, triangles, properties):
    shape = N.NiTriShape()
    shape.name = name.encode()
    shape.flags = 14
    shape.scale = 1
    shape.rotation.set_identity()
    data = shape.data = N.NiTriShapeData()
    data.num_vertices = len(vertices)
    data.has_vertices = True
    data.vertices.update_size()
    for v, xyz in zip(data.vertices, vertices):
        v.x, v.y, v.z = map(float, xyz)
    data.set_triangles(triangles)
    data.has_normals = True
    data.normals.update_size()
    data.num_uv_sets = 1
    data.uv_sets.update_size()
    normals = np.zeros((len(vertices), 3))
    points = np.array(vertices, dtype=float)
    for a, b, c in triangles:
        normal = np.cross(points[b] - points[a], points[c] - points[a])
        normals[a] += normal
        normals[b] += normal
        normals[c] += normal
    normals /= np.linalg.norm(normals, axis=1)[:, None]
    for n, uv, xyz, normal in zip(data.normals, data.uv_sets[0], vertices, normals):
        n.x, n.y, n.z = map(float, normal)
        axis = int(np.argmax(np.abs(normal)))
        uv.u, uv.v = float(xyz[(axis + 1) % 3] / 64), float(xyz[(axis + 2) % 3] / 64)
    shape.num_properties = len(properties)
    shape.properties.update_size()
    for i, prop in enumerate(properties):
        #bs shader render passes cache a geometry pointer; only textures/materials may be shared
        shape.properties[i] = private_shader(prop) if isinstance(prop, N.BSShaderPPLightingProperty) else prop
    data.update_center_radius()
    shape.update_tangent_space()
    return shape


def box(name, centre, half, properties):
    verts, tris = [], []
    #separate face vertices retain hard edges and outward winding
    for axis in range(3):
        a, b = (axis + 1) % 3, (axis + 2) % 3
        for side in (-1, 1):
            start = len(verts)
            corners = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
            if side < 0: corners.reverse()
            for u, v in corners:
                p = list(centre)
                p[axis] += side * half[axis]
                p[a] += u * half[a]
                p[b] += v * half[b]
                verts.append(p)
            tris.extend([(start, start + 1, start + 2), (start, start + 2, start + 3)])
    return geometry(name, verts, tris, properties)


def wheel(properties):
    vertices, triangles = [], []
    for i in range(32):
        a = i * math.tau / 32
        for j in range(8):
            b = j * math.tau / 8
            radius = 16 + math.cos(b) * 1.8
            vertices.append((-55 + math.sin(b) * 1.8, 40 + radius * math.cos(a), 114 + DECK_RISE + radius * math.sin(a)))
    for i in range(32):
        for j in range(8):
            a = i * 8 + j
            b = ((i + 1) % 32) * 8 + j
            c = ((i + 1) % 32) * 8 + (j + 1) % 8
            d = i * 8 + (j + 1) % 8
            triangles.extend([(a, b, c), (a, c, d)])
    return geometry("BoatHelmWheel", vertices, triangles, properties)


def deck_height(x, y):
    #raised ends keep the interior above water through twelve degrees of heel/pitch
    return max(DECK_HEIGHT, 84 + math.hypot(x, y) * 0.22)


def cockpit_deck(hull, properties):
    vertices = np.array([[v.x, v.y, v.z] for v in hull.data.vertices])
    crossings = []
    for a, b, c in hull.data.get_triangles():
        for i, j in ((a, b), (b, c), (c, a)):
            low, high = vertices[i].copy(), vertices[j].copy()
            f_low = low[2] - deck_height(*low[:2])
            f_high = high[2] - deck_height(*high[:2])
            if f_low * f_high >= 0: continue
            if f_low > 0: low, high = high, low
            for _ in range(24):
                mid = (low + high) * 0.5
                if mid[2] < deck_height(*mid[:2]): low = mid
                else: high = mid
            crossings.append(((low + high) * 0.5)[:2])
    points = np.unique(np.round(crossings, 5), axis=0)
    boundary = points[ConvexHull(points).vertices]
    inner = [[120 * math.cos(a), 120 * math.sin(a)] for a in np.linspace(0, math.tau, 24, endpoint=False)]
    xy = np.concatenate((boundary, inner, [[0, 0]]))
    top = [[x, y, deck_height(x, y)] for x, y in xy]
    mesh_vertices, triangles = [], []
    def face(points):
        start = len(mesh_vertices)
        mesh_vertices.extend(points)
        triangles.append((start, start + 1, start + 2))
    for a, b, c in Delaunay(xy).simplices:
        face([top[a], top[b], top[c]])
        face([[top[i][0], top[i][1], top[i][2] - 3] for i in (c, b, a)])
    for a in range(len(boundary)):
        b = (a + 1) % len(boundary)
        low_a = [top[a][0], top[a][1], top[a][2] - 3]
        low_b = [top[b][0], top[b][1], top[b][2] - 3]
        face([top[a], low_a, low_b])
        face([top[a], low_b, top[b]])
    deck = geometry("BoatCockpitDeck", mesh_vertices, triangles, properties)
    for uv, point in zip(deck.data.uv_sets[0], mesh_vertices):
        uv.u, uv.v = point[0] / 256, point[1] / 256
    deck.update_tangent_space()
    return deck


def clip_convex(points, normal, distance):
    points = np.asarray(points)
    signed = points @ normal + distance
    result = list(points[signed <= 0])
    for triangle in ConvexHull(points).simplices:
        for a, b in zip(triangle, np.roll(triangle, -1)):
            if signed[a] * signed[b] < 0:
                result.append(points[a] + (points[b] - points[a]) * signed[a] / (signed[a] - signed[b]))
    return np.unique(np.round(result, 5), axis=0)


def walkable_collision(points, deck, body):
    shape = N.bhkListShape()
    shape.material.material = 5
    for i in range(6): shape.unknown_floats[i] = -0.0 if i in (2, 5) else 0.0
    pieces = []
    #retain the original outer shell but leave an open cockpit above the working floor
    for normal, distance in (((0, 0, 1), -(DECK_HEIGHT - 0.35)),
                             ((0, -1, 0), 118), ((0, 1, 0), 118),
                             ((1, 0, 0), 245), ((-1, 0, 0), -60)):
        pieces.append((clip_convex(points, normal, distance), 0.05))
    vertices = np.array([v.as_list() for v in deck.data.vertices])
    for face in deck.data.get_triangles():
        top = vertices[list(face)].copy()
        if np.cross(top[1] - top[0], top[2] - top[0])[2] <= 0: continue
        if top[:, 2].max() <= DECK_HEIGHT + 0.001: continue
        #thin convex prisms follow the raised deck exactly; the central flat is the base hull
        top[:, 2] -= 0.07
        bottom = top.copy()
        bottom[:, 2] = DECK_HEIGHT - 3
        pieces.append((np.concatenate((top, bottom)), 0.01))
    for name in ("BoatSeatPedestal", "BoatSeat", "BoatSeatBack", "BoatHelmStand", "BoatEngineCover"):
        fitting = find(body, name)
        pieces.append((np.array([v.as_list() for v in fitting.data.vertices]), 0.01))
    all_vertices, planes = [], 0
    for points, radius in pieces:
        child, vertices, count = convex_shape(points, 5)
        child.radius = radius
        shape.add_shape(child)
        all_vertices.extend(vertices)
        planes += count
    for i in range(shape.num_unknown_ints): shape.unknown_ints[i] = 0
    return shape, all_vertices, planes


def bow_lamps(body, properties):
    archive = BSAReader(BSA)
    anchors = []
    for side, y in (("L", 65), ("R", -65)):
        donor = N.Data()
        donor.read(io.BytesIO(archive.extract(r"meshes\clutter\spotlight\spotlightnv.nif")))
        lamp = next(n for n in donor.roots[0].tree() if isinstance(n, N.NiTriBasedGeom))
        lamp.name = f"BoatBowLamp{side}".encode()
        lamp.controller = None
        lamp.collision_object = None
        #the vanilla lamp faces +y; bake a proper rotation onto the boat's +x axis
        for vertex in lamp.data.vertices:
            x, z = vertex.x, vertex.z
            vertex.x, vertex.y, vertex.z = 210 + vertex.y * 0.3, y - x * 0.3, 154 + z * 0.3
        for array in (lamp.data.normals, lamp.data.tangents, lamp.data.bitangents):
            for normal in array:
                normal.x, normal.y = normal.y, -normal.x
        lamp.data.update_center_radius()
        body.add_child(lamp)
        body.add_child(box(f"BoatLampBracket{side}", (210, y, 147), (12, 9, 6), properties))
        anchor = make_node(f"Headlight{side}", (226, y, 165.1))
        body.add_child(anchor)
        anchors.append([226, y, 165.1])
        for kind in ("HeadlightCone", "HeadlampGlow", "HeadlampDead"):
            #fresh parses retain private render-pass caches for every effect
            car = load(ROOT / "mod/meshes/drivables/highwayman/highwayman_onebody.nif")
            effect = find(car.roots[0], kind + "L")
            effect.name = (kind + side).encode()
            effect.flags = 15
            effect.controller = None
            if kind == "HeadlightCone": effect.scale = 0.65
            if kind == "HeadlampGlow": effect.data = build_glow_disc(15)
            if kind == "HeadlampDead": effect.data = build_disc(12.5)
            anchor.add_child(effect)
    return anchors


def main():
    donor = N.Data()
    donor.read(io.BytesIO(BSAReader(BSA).extract(r"meshes\vehicles\boat02a.nif")))
    rig = load(ROOT / "mod/meshes/drivables/hoverbike/hoverbike_onebody.nif")
    root = rig.roots[0]
    root.name = b"boat02"
    rot = find(root, "RotControl")
    for child in list(rot.children): rot.remove_child(child)
    for node in root.tree():
        if isinstance(node, N.NiAVObject): node.controller = None
    body = make_node("Body", (0, 0, 0))
    body.rotation.set_identity()
    rot.add_child(body)
    donor_root = donor.roots[0]
    props = None
    hull = None
    collision_points = []
    for source in list(donor_root.tree()):
        if not isinstance(source, N.NiTriBasedGeom): continue
        matrix = source.get_transform(donor_root)
        vertices = [v * matrix for v in source.data.vertices]
        points = np.array([[-v.y, v.x, v.z + LIFT] for v in vertices])
        triangles = source.data.get_triangles()
        #bake the proper rotation (+determinant) and retain the donor uv/materials
        #the donor is consumed, so its material and geometry blocks can move intact
        shape = source
        if source.name == b"Boat02a:0": hull = shape
        shape.controller = None
        shape.collision_object = None
        shape.translation.x = shape.translation.y = shape.translation.z = 0
        shape.rotation.set_identity()
        shape.scale = 1
        shape.skin_instance = None
        for v, xyz in zip(shape.data.vertices, points): v.x, v.y, v.z = map(float, xyz)
        for array in (shape.data.normals, shape.data.tangents, shape.data.bitangents):
            for n in array:
                normal = n * matrix.get_matrix_33()
                normal.normalize()
                n.x, n.y, n.z = -normal.y, normal.x, normal.z
        shape.data.update_center_radius()
        collision_points.extend(points)
        if source.name == b"Boat02a:1":
            pivot = make_node("BoatRudder", (-260, 0, 45))
            for v in shape.data.vertices:
                v.x += 260
                v.z -= 45
            shape.data.update_center_radius()
            pivot.add_child(shape)
            body.add_child(pivot)
        else:
            body.add_child(shape)
        #the donor's alpha-tested chassis material punches holes in arbitrary new uv layouts
        if props is None:
            props = [p for p in shape.properties if not isinstance(p, (N.NiAlphaProperty, N.BSShaderPPLightingProperty))]
            donor_shader = next(p for p in shape.properties if isinstance(p, N.BSShaderPPLightingProperty))
            shader = private_shader(donor_shader)
            shader.texture_set = N.BSShaderTextureSet()
            shader.texture_set.num_textures = 6
            shader.texture_set.textures.update_size()
            shader.texture_set.textures[0] = b"textures\\dungeons\\industrial\\metalpanelbase03.dds"
            shader.texture_set.textures[1] = b"textures\\dungeons\\industrial\\metalpanelbase03_n.dds"
            props.append(shader)
    for name, centre, half in (
        ("BoatSeatPedestal", (-95, 40, 67), (9, 9, 9)),
        ("BoatSeat", (-95, 40, 77), (22, 21, 5)),
        ("BoatSeatBack", (-116, 40, 97), (4, 21, 22)),
        ("BoatHelmStand", (-40, 40, 82), (12, 18, 24)),
        ("BoatHelmHub", (-49, 40, 114), (8, 3, 3)),
        ("BoatHelmSpoke", (-55, 40, 114), (2, 15, 2)),
        ("BoatThrottleLever", (-62, 39, 91), (2, 2, 8)),
        ("BoatFootrest", (-70, 42, 62), (7, 6, 3)),
        ("BoatEngineCover", (-178, -42, 77), (40, 31, 18)),
    ):
        centre = (centre[0], centre[1], centre[2] + DECK_RISE)
        body.add_child(box(name, centre, half, props))
    deck = cockpit_deck(hull, props)
    body.add_child(deck)
    lamps = bow_lamps(body, props)
    body.add_child(make_node("BoatDeckStand", (-100, -30, DECK_HEIGHT + 3)))
    passenger_exits = [(-180, 65, 130.1), (-100, -80, 116.85), (-178, -42, 152.1)]
    for slot, position in enumerate(passenger_exits, 1):
        body.add_child(make_node(f"BoatPassengerExit{slot}", position))
    body.add_child(box("BoatDriveShaft", (-210, 0, 34), (25, 3, 3), props))
    body.add_child(wheel(props))
    mount = make_node("BoatPropMount", (-235, 0, 34))
    #propeller spins about its local z axis, aligned with the hull's x axis
    mount.rotation.m_11, mount.rotation.m_13 = 0, -1
    mount.rotation.m_31, mount.rotation.m_33 = 1, 0
    prop = make_node("BoatPropeller", (0, 0, 0))
    for name, centre, half in (("BoatPropHub", (0, 0, 0), (4, 4, 4)),
        ("BoatPropBladeA", (0, 0, 0), (2, 14, 1.5)),
        ("BoatPropBladeB", (0, 0, 0), (14, 2, 1.5))):
        prop.add_child(box(name, centre, half, props))
    mount.add_child(prop)
    body.add_child(mount)
    rigid = root.collision_object.body
    points = np.array(collision_points)
    directions = [np.array([math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), math.sin(p)])
        for y in np.linspace(0, math.tau, 16, endpoint=False)
        for p in (-math.pi / 2, -math.pi / 3, -math.pi / 6, 0, math.pi / 6, math.pi / 3, math.pi / 2)]
    selected = sorted({int(np.argmax(points @ direction)) for direction in directions})
    shape, verts, planes = walkable_collision(points[selected], deck, body)
    rigid.shape = shape
    rigid.mass = MASS
    rigid.center.x, rigid.center.y, rigid.center.z, rigid.center.w = 0, 0, 65 / 7, 0
    rigid.translation.x = rigid.translation.y = rigid.translation.z = rigid.translation.w = 0
    rigid.rotation.x = rigid.rotation.y = rigid.rotation.z = 0
    rigid.rotation.w = 1
    rigid.motion_system = 3
    rigid.quality_type = 5
    rigid.linear_damping = 0
    rigid.angular_damping = 0.05
    rigid.friction = 0.6
    rigid.restitution = 0.05
    rigid.havok_col_filter.layer = 35
    rigid.havok_col_filter_copy.layer = 35
    for row in range(1, 4):
        for col in range(1, 5): setattr(rigid.inertia, f"m_{row}{col}", 0)
    dimensions = np.ptp(np.array(collision_points), axis=0) / 7
    for i in range(3):
        value = MASS * sum(dimensions[j] ** 2 for j in range(3) if j != i) / 12
        setattr(rigid.inertia, f"m_{i+1}{i+1}", float(value))
    OUT.mkdir(parents=True, exist_ok=True)
    for name in ("boat02_onebody.nif", "boat02_hulk.nif"):
        with open(OUT / name, "wb") as stream: rig.write(stream)
    points = np.array(collision_points)
    report = {"donor": r"vehicles\boat02a.nif", "mass": MASS, "waterline": WATERLINE, "cockpit_deck": DECK_HEIGHT,
        "bounds": [*np.floor(points.min(axis=0)).astype(int).tolist(), *np.ceil(points.max(axis=0)).astype(int).tolist()],
        "collision_vertices": len(verts), "collision_planes": planes, "collision_parts": shape.num_sub_shapes,
        "deck_stand": [-100, -30, DECK_HEIGHT + 3],
        "passenger_exits": passenger_exits,
        "headlights": lamps,
        "helm": [-55, 40, 114 + DECK_RISE], "seat_cushion": [-95, 40, 82 + DECK_RISE], "propeller": [-235, 0, 34]}
    (OUT / "build_report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report))


if __name__ == "__main__": main()
