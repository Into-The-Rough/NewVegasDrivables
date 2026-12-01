"""Open a bay door in the vanilla Vertibird's left flank and line the bay behind it.

The donor hull paints its doors on a closed skin. The skin triangles the opening
crosses leave the hull and return as VertibirdBayFlank with the opening clipped out
and VertibirdBayDoorPanel filling it, their shading, colours and uvs interpolated, so
the closed door looks as the donor's did. The panel and the door's handle hang under
the node VertibirdBayDoor, which the plugin hides while the door seat is taken.

Runs last, on both liveries: the livery repaint addresses the donor hull's faces by index."""
import argparse
from pathlib import Path
import numpy as np
from build_boat02 import geometry, private_shader
from build_vertibird_onebody import load, find, make_node, NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
MODELS = [ROOT / 'mod/meshes/drivables/vertibird' / name
          for name in ('vertibird_onebody.nif', 'vertibird_brotherhood.nif')]
#the painted door's frame in the frame of RotControl: aft of the main gear leg, under the wing root
X0, X1, Z0, Z1 = -92.0, -42.0, 100.0, 187.0
#the bay ends short of the centreline, where the retracted gear folds up through the belly
FAR = 6.0
#the room behind the door: aft of it the tail gear folds from x -110, forward the cockpit's rear wall stands at x -24
#and the left main gear leg lies folded from x -30, y 7 to 67 and up to z 122, its end under a ledge
ROOM_X0, ROOM_X1 = -106.0, -26.0
#the flank stands upright about the door and runs in towards the tail: the room's wall keeps this far inboard of it
INNER_AT_X0, INNER_RUN = 76.0, 0.124
FLOOR, CEILING = Z0, Z1 + 5.0
LOCKER_X, LOCKER_Z = -34.0, 127.0
BEAMS = (-79.3, -52.7)
BEAM, BEAM_DEPTH = 4.0, 6.0
LINING = ('VertibirdBayShell', 'VertibirdBayFittings')
#the game's own vertibird interior sheet: tread plate, three pressed wall panels, plain painted plate and a strip of
#lightening holes, round and slotted. regions in pixels as left, top, right, bottom
SHEET = 'textures\\dlc03\\vehicles\\vertibirdinterior\\dlc03vertibirdinterior01.dds'
ATLAS = 1024.0
TREAD = (4, 4, 506, 506)
PANELS = [(516 + 168 * i, 2, 682 + 168 * i, 506) for i in range(3)]
PLAIN = (8, 530, 512, 950)
NARROW = (40, 530, 120, 950)
LINTEL = (8, 900, 300, 930)
SILL = (300, 600, 345, 632)
JAMB = (200, 560, 232, 640)
LID = (4, 4, 64, 506)
SLOTS = (522, 800, 1016, 1020)
HOLES = (6, 966, 506, 1020)
EDGE = (8, 930, 506, 950)
#the door's own furniture stands this far off the skin
FURNITURE = 3.0
HULLS = ('ModelSwapNode:0', 'ModelSwapNode:1')
SAMPLES = 12


def clip(polygon, points, axis, bound, keep_below):
    """sutherland-hodgman on barycentric weights, the position decides the side"""
    def value(weights):
        return float(weights @ points[:, axis]) - bound
    result = []
    for index, current in enumerate(polygon):
        following = polygon[(index + 1) % len(polygon)]
        a, b = value(current), value(following)
        inside_a = a <= 0 if keep_below else a >= 0
        inside_b = b <= 0 if keep_below else b >= 0
        if inside_a:
            result.append(current)
        if inside_a != inside_b:
            result.append(current + (following - current) * (a / (a - b)))
    return result


def area(polygon, points):
    if len(polygon) < 3:
        return 0.0
    flat = np.array([[w @ points[:, 0], w @ points[:, 2]] for w in polygon])
    x, z = flat[:, 0], flat[:, 1]
    return abs(float(np.dot(x, np.roll(z, -1)) - np.dot(z, np.roll(x, -1)))) / 2


def remainder(points):
    """the triangle less the opening as convex pieces, and its part within the opening,
    none when the opening misses it"""
    whole = [np.array(w, dtype=float) for w in ((1, 0, 0), (0, 1, 0), (0, 0, 1))]
    middle = clip(clip(whole, points, 0, X0, False), points, 0, X1, True)
    inside = clip(clip(middle, points, 2, Z0, False), points, 2, Z1, True)
    if area(inside, points) < 1e-3:
        return None
    pieces = [clip(whole, points, 0, X0, True), clip(whole, points, 0, X1, False),
              clip(middle, points, 2, Z0, True), clip(middle, points, 2, Z1, False)]
    return [p for p in pieces if area(p, points) > 1e-3], inside


class Patch:
    """faces carried over from a hull shape with its shading, colours and uvs"""
    def __init__(self):
        self.vertices, self.faces, self.attributes = [], [], []

    def add(self, polygon, corner, normals, uvs, colours):
        start = len(self.vertices)
        for weights in polygon:
            self.vertices.append(weights @ corner)
            normal = weights @ normals
            self.attributes.append((normal / np.linalg.norm(normal), weights @ uvs, weights @ colours))
        self.faces.extend((start, start + i, start + i + 1) for i in range(1, len(polygon) - 1))

    def shape(self, name, properties):
        built = geometry(name, self.vertices, self.faces, properties)
        data = built.data
        data.has_vertex_colors = True
        data.vertex_colors.update_size()
        for normal, uv, colour, (n, t, c) in zip(data.normals, data.uv_sets[0], data.vertex_colors, self.attributes):
            normal.x, normal.y, normal.z = map(float, n)
            uv.u, uv.v = map(float, t)
            colour.r, colour.g, colour.b, colour.a = map(float, c)
        built.update_tangent_space()
        return built


def skin(shape, frame):
    matrix = np.array(shape.get_transform(frame).as_list())
    data = shape.data
    points = (np.array([v.as_list() + [1] for v in data.vertices]) @ matrix)[:, :3]
    normals = np.array([n.as_list() for n in data.normals]) @ matrix[:3, :3]
    uvs = np.array([uv.as_list() for uv in data.uv_sets[0]])
    colours = (np.array([[c.r, c.g, c.b, c.a] for c in data.vertex_colors])
               if data.has_vertex_colors else np.ones((len(points), 4)))
    return points, normals, uvs, colours, [tuple(t) for t in data.get_triangles()]


def flank_face(points):
    """a triangle of the left flank's outer skin"""
    normal = np.cross(points[1] - points[0], points[2] - points[0])
    length = np.linalg.norm(normal)
    return (length > 0 and normal[1] / length > 0.5
            and points[:, 1].min() > 60 and points[:, 1].max() < 100)


def door_furniture(points):
    """a face of the closed door's handle, wholly within the opening"""
    low = np.array([X0 - FURNITURE, 60.0, Z0 - FURNITURE])
    high = np.array([X1 + FURNITURE, 100.0, Z1 + FURNITURE])
    return bool(np.all(points > low) and np.all(points < high))


def skin_y(faces, x, z):
    for points in faces:
        (ax, _, az), (bx, _, bz), (cx, _, cz) = points
        det = (bz - cz) * (ax - cx) + (cx - bx) * (az - cz)
        if abs(det) < 1e-9:
            continue
        u = ((bz - cz) * (x - cx) + (cx - bx) * (z - cz)) / det
        v = ((cz - az) * (x - cx) + (ax - cx) * (z - cz)) / det
        w = 1 - u - v
        if min(u, v, w) >= -1e-4:
            return float(u * points[0, 1] + v * points[1, 1] + w * points[2, 1])
    raise SystemExit(f'the flank skin has no face over {x:.1f}/{z:.1f}')


def cut(root, frame, bay, door):
    """returns the flank faces the opening lies in, before the cut"""
    faces = []
    whole = np.eye(3)
    for name in HULLS:
        shape = find(root, name)
        assert shape, 'hull shape missing: ' + name
        points, normals, uvs, colours, triangles = skin(shape, frame)
        keep, flank, panel, reopened = [], Patch(), Patch(), 0
        for triangle in triangles:
            index = list(triangle)
            corner = points[index]
            carried = (corner, normals[index], uvs[index], colours[index])
            parts = remainder(corner) if flank_face(corner) else None
            if parts is None:
                if door_furniture(corner):
                    panel.add(whole, *carried)
                else:
                    keep.append(triangle)
                continue
            faces.append(corner)
            reopened += 1
            for polygon in parts[0]:
                flank.add(polygon, *carried)
            panel.add(parts[1], *carried)
        if len(keep) == len(triangles):
            continue
        shape.data.set_triangles(keep)
        bay.add_child(flank.shape('VertibirdBayFlank' + name[-1], list(shape.properties)))
        door.add_child(panel.shape('VertibirdBayDoorPanel' + name[-1], list(shape.properties)))
        print(f'{name}: {reopened} flank faces reopened as {len(flank.faces)}, '
              f'the door panel and its furniture carry {len(panel.faces)}')
    assert faces, 'the opening missed the flank'
    return faces


def inner(x):
    """the room's wall beside the door, y at this x"""
    return INNER_AT_X0 + INNER_RUN * (x - X0)


def quad(mesh, corners, region, facing):
    """a face seen from the room: bottom left, bottom right, top right, top left, the atlas region upright on it"""
    left, top, right, bottom = (value / ATLAS for value in region)
    points = [np.array(c, dtype=float) for c in corners]
    assert np.dot(np.cross(points[1] - points[0], points[3] - points[0]), facing) > 0, corners
    start = len(mesh[0])
    mesh[0].extend(points)
    mesh[1].extend(((left, bottom), (right, bottom), (right, top), (left, top)))
    mesh[2].extend(((start, start + 1, start + 2), (start, start + 2, start + 3)))


def wall(mesh, origin, across, height, facing, regions):
    """a wall in upright panels, one atlas region to each, origin its bottom left corner seen from the room"""
    origin, across = np.array(origin, dtype=float), np.array(across, dtype=float)
    up = np.array((0, 0, height), dtype=float)
    for index, region in enumerate(regions):
        low = origin + across * index / len(regions)
        high = origin + across * (index + 1) / len(regions)
        quad(mesh, (low, high, high + up, low + up), region, facing)


def shaped(name, mesh, props):
    built = geometry(name, mesh[0], mesh[2], props)
    for uv, (u, v) in zip(built.data.uv_sets[0], mesh[1]):
        uv.u, uv.v = float(u), float(v)
    built.update_tangent_space()
    return built


def interior(faces, props):
    """the room behind the door: wider than the opening so its walls stand off the gunner, the inboard side of the
    flank beside the door, the door's reveal out to the skin, a ledge over the folded main gear and beams overhead"""
    room, fittings = ([], [], []), ([], [], [])
    panels = [PANELS[i % len(PANELS)] for i in range(8)]
    height = CEILING - FLOOR

    def side(x, z):
        return (x, inner(x), z)

    wall(room, (ROOM_X1, FAR, FLOOR), (ROOM_X0 - ROOM_X1, 0, 0), height, (0, 1, 0), panels[:3])
    wall(room, (ROOM_X0, FAR, FLOOR), (0, inner(ROOM_X0) - FAR, 0), height, (1, 0, 0), panels[1:3])
    wall(room, side(ROOM_X1, FLOOR), (0, FAR - inner(ROOM_X1), 0), height, (-1, 0, 0), panels[:2])
    wall(room, side(X1, FLOOR), (ROOM_X1 - X1, inner(ROOM_X1) - inner(X1), 0), height, (0, -1, 0), [NARROW])
    wall(room, side(ROOM_X0, FLOOR), (X0 - ROOM_X0, inner(X0) - inner(ROOM_X0), 0), height, (0, -1, 0), [NARROW])
    wall(room, side(X0, Z1), (X1 - X0, inner(X1) - inner(X0), 0), CEILING - Z1, (0, -1, 0), [LINTEL])
    quad(room, ((ROOM_X0, FAR, FLOOR), (ROOM_X1, FAR, FLOOR), side(ROOM_X1, FLOOR), side(ROOM_X0, FLOOR)), TREAD, (0, 0, 1))
    quad(room, (side(ROOM_X0, CEILING), side(ROOM_X1, CEILING), (ROOM_X1, FAR, CEILING), (ROOM_X0, FAR, CEILING)),
         PLAIN, (0, 0, -1))
    #the reveal: the opening's four sides from the room's wall out to the skin
    along = np.linspace(X0, X1, SAMPLES)
    up = np.linspace(Z0, Z1, SAMPLES)
    for a, b in zip(along, along[1:]):
        quad(room, (side(a, Z0), side(b, Z0), (b, skin_y(faces, b, Z0), Z0), (a, skin_y(faces, a, Z0), Z0)), SILL, (0, 0, 1))
        quad(room, ((a, skin_y(faces, a, Z1), Z1), (b, skin_y(faces, b, Z1), Z1), side(b, Z1), side(a, Z1)), SILL, (0, 0, -1))
    for a, b in zip(up, up[1:]):
        quad(room, (side(X0, a), (X0, skin_y(faces, X0, a), a), (X0, skin_y(faces, X0, b), b), side(X0, b)), JAMB, (1, 0, 0))
        quad(room, ((X1, skin_y(faces, X1, a), a), side(X1, a), side(X1, b), (X1, skin_y(faces, X1, b), b)), JAMB, (-1, 0, 0))
    #the ledge stands over the end of the main gear leg, which folds up through the floor forward of the door
    quad(fittings, ((LOCKER_X, FAR, LOCKER_Z), (ROOM_X1, FAR, LOCKER_Z), side(ROOM_X1, LOCKER_Z), side(LOCKER_X, LOCKER_Z)),
         LID, (0, 0, 1))
    quad(fittings, (side(LOCKER_X, FLOOR), (LOCKER_X, FAR, FLOOR), (LOCKER_X, FAR, LOCKER_Z), side(LOCKER_X, LOCKER_Z)),
         SLOTS, (-1, 0, 0))
    for x in BEAMS:
        low, high, under = x - BEAM / 2, x + BEAM / 2, CEILING - BEAM_DEPTH
        quad(fittings, (side(low, under), (low, FAR, under), (low, FAR, CEILING), side(low, CEILING)), HOLES, (-1, 0, 0))
        quad(fittings, ((high, FAR, under), side(high, under), side(high, CEILING), (high, FAR, CEILING)), HOLES, (1, 0, 0))
        quad(fittings, (side(low, under), side(high, under), (high, FAR, under), (low, FAR, under)), EDGE, (0, 0, -1))
    return [shaped('VertibirdBayShell', room, props), shaped('VertibirdBayFittings', fittings, props)]


def lined(shell):
    """the cabin shell's material under the game's own vertibird interior sheet"""
    props = [p for p in shell.properties if not isinstance(p, N.BSShaderPPLightingProperty)]
    shader = private_shader(next(p for p in shell.properties if isinstance(p, N.BSShaderPPLightingProperty)))
    shader.texture_set = N.BSShaderTextureSet()
    shader.texture_set.num_textures = 6
    shader.texture_set.textures.update_size()
    shader.texture_set.textures[0] = SHEET.encode()
    shader.texture_set.textures[1] = SHEET.replace('.dds', '_n.dds').encode()
    return props + [shader]


def opening(root, frame):
    """the flank about a cut opening and the door panel that fills it, as the skin stood before the cut"""
    faces = []
    for shape in root.tree():
        if isinstance(shape, N.NiTriShape) and shape.name.decode().startswith(('VertibirdBayFlank', 'VertibirdBayDoorPanel')):
            points, _, _, _, triangles = skin(shape, frame)
            faces.extend(corner for corner in points[np.array(triangles)] if flank_face(corner))
    return faces


def install(data):
    root = data.roots[0]
    frame = find(root, 'RotControl')
    shell = find(root, 'VertibirdCabinShell')
    assert frame and shell, 'the cockpit goes in before the bay'
    bay = find(root, 'VertibirdBay')
    if bay:
        #a cut hull is relined where it stands, the cut is made once from the uncut skin
        faces = opening(root, frame)
        for name in LINING:
            old = find(root, name)
            if old:
                bay.remove_child(old)
    else:
        bay = make_node('VertibirdBay', (0, 0, 0))
        door = make_node('VertibirdBayDoor', (0, 0, 0))
        faces = cut(root, frame, bay, door)
        bay.add_child(door)
        frame.add_child(bay)
    for shape in interior(faces, lined(shell)):
        bay.add_child(shape)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('models', nargs='*', type=Path, default=MODELS)
    parser.add_argument('--output', type=Path, help='write one model here, the source stays as it was')
    args = parser.parse_args()
    assert not args.output or len(args.models) == 1
    for model in args.models:
        data = load(model)
        install(data)
        with (args.output or model).open('wb') as stream:
            data.write(stream)


if __name__ == '__main__':
    main()
