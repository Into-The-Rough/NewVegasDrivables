#!/usr/bin/env python3
"""author SirenGlowL/R over a vehicle's roof beacons.
each glow is the beacon's own triangles lifted clear of the lens plus a faint
outer halo shell, on the patrol car's rear lamp glow chain with a fresh tinted
material. the glows ship hidden under a SirenLights node and the runtime
alternates them while the siren runs. the patrol car's vanilla body models a
pair on a plinth over the windscreen, red on the left and blue on the right,
each a known triangle count inside the roof box. the fire engine's roof carries
one dome over the cab, every roof box triangle, which blinks red alone.
"""
import sys
from collections import defaultdict
from pathlib import Path

from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
DONOR_MODEL = ROOT / "mod/meshes/drivables/patrol_car/patrol_car_onebody.nif"
VEHICLES = {
    "patrol_car": dict(model="mod/meshes/drivables/patrol_car/patrol_car_onebody.nif",
        body="PatrolCarBody", parent="Body", box=((-25, 25), (-40, 40), (126, 1e9)),
        beacon_triangles=84, sides="LR"),
    "truck_fire": dict(model="mod/meshes/drivables/truck_fire/truck_fire_onebody.nif",
        body="Body_CabBed", parent=None, box=((84, 113), (-14, 15), (247, 258)),
        beacon_triangles=None, sides="L"),
}
LIFT = 0.25
HALO_SCALE = 1.3
HALO_ALPHA = 0.3
TINT = {"L": (1.0, 0.06, 0.02), "R": (0.1, 0.3, 1.0)}


def find_block(root, name, kind=NifFormat.NiAVObject):
    for b in root.tree():
        if isinstance(b, kind) and b.name == name.encode():
            return b
    return None


def add_child(parent, node):
    n = parent.num_children
    parent.num_children = n + 1
    parent.children.update_size()
    parent.children[n] = node


def beacons(body, spec):
    data = body.data
    v = data.vertices
    tris = list(data.get_triangles())
    (x0, x1), (y0, y1), (z0, z1) = spec["box"]
    roof = [t for t in tris if all(x0 <= v[i].x <= x1 and y0 <= v[i].y <= y1 and z0 <= v[i].z <= z1 for i in t)]
    if spec["beacon_triangles"] is None:
        assert roof, "no roof triangles in the beacon box"
        return [roof]
    #the beacon faces are split by uv seams, join them by position
    parent = {}

    def find(a):
        while parent.setdefault(a, a) != a:
            a = parent[a]
        return a

    key = lambda i: (round(v[i].x, 2), round(v[i].y, 2), round(v[i].z, 2))
    for t in roof:
        k = [key(i) for i in t]
        for other in k[1:]:
            parent[find(other)] = find(k[0])
    groups = defaultdict(list)
    for t in roof:
        groups[find(key(t[0]))].append(t)
    found = [g for g in groups.values() if len(g) == spec["beacon_triangles"]]
    assert len(found) == len(spec["sides"]), [len(g) for g in groups.values()]
    side_y = lambda g: sum(v[i].y for t in g for i in t)
    found.sort(key=side_y, reverse=True)
    return found


def shell_data(body, triangles):
    data = body.data
    used = sorted({i for t in triangles for i in t})
    centre = [sum(getattr(data.vertices[i], a) for i in used) / len(used) for a in "xyz"]
    remap = {old: new for new, old in enumerate(used)}
    positions, normals, colours = [], [], []
    for scale, alpha in ((1.0, 1.0), (HALO_SCALE, HALO_ALPHA)):
        for i in used:
            p, n = data.vertices[i], data.normals[i]
            offset = [getattr(p, a) - c for a, c in zip("xyz", centre)]
            positions.append([o * scale + getattr(n, a) * LIFT for o, a in zip(offset, "xyz")])
            normals.append([n.x, n.y, n.z])
            colours.append((1.0, 1.0, 1.0, alpha))
    count = len(used)
    tris = [tuple(remap[i] for i in t) for t in triangles]
    tris += [tuple(i + count for i in t) for t in tris]
    out = NifFormat.NiTriShapeData()
    out.num_vertices = len(positions)
    out.has_vertices = True
    out.vertices.update_size()
    for dst, src in zip(out.vertices, positions):
        dst.x, dst.y, dst.z = src
    out.has_normals = True
    out.normals.update_size()
    for dst, src in zip(out.normals, normals):
        dst.x, dst.y, dst.z = src
    out.has_vertex_colors = True
    out.vertex_colors.update_size()
    for dst, src in zip(out.vertex_colors, colours):
        dst.r, dst.g, dst.b, dst.a = src
    out.num_uv_sets = 1
    out.uv_sets.update_size()
    for uv in out.uv_sets[0]:
        uv.u = uv.v = 0.5
    out.num_triangles = len(tris)
    out.num_triangle_points = len(tris) * 3
    out.has_triangles = True
    out.triangles.update_size()
    for dst, src in zip(out.triangles, tris):
        dst.v_1, dst.v_2, dst.v_3 = src
    out.consistency_flags = 16384
    out.update_center_radius()
    return out, centre


def glow_props(side):
    #fnv shader properties carry their geometry's render passes, every shape
    #needs private property instances, a fresh parse guarantees that
    donor_model = NifFormat.Data()
    with DONOR_MODEL.open("rb") as f:
        donor_model.read(f)
    donor = find_block(donor_model.roots[0], "RearLampBrakeGlowL", NifFormat.NiTriShape)
    assert donor is not None
    material = NifFormat.NiMaterialProperty()
    material.name = b"siren_glow"
    for channel in (material.ambient_color, material.diffuse_color, material.specular_color):
        channel.r = channel.g = channel.b = 0.0
    material.emissive_color.r, material.emissive_color.g, material.emissive_color.b = TINT[side]
    material.emit_multi = 1.0
    material.glossiness = 10.0
    material.alpha = 1.0
    return [material if isinstance(p, NifFormat.NiMaterialProperty) else p for p in donor.properties]


def fingerprint(root):
    shapes = {}
    for b in root.tree():
        if isinstance(b, NifFormat.NiAVObject):
            entry = [b.flags, b.translation.as_tuple(), b.rotation.as_tuple(), b.scale]
            if isinstance(b, NifFormat.NiTriShape):
                entry.append(b.data.get_hash())
            shapes[(b.name, len([s for s in shapes if s[0] == b.name]))] = entry
    return shapes, root.collision_object.get_hash() if root.collision_object else None


def main():
    spec = VEHICLES[sys.argv[1]]
    model_path = ROOT / spec["model"]
    model = NifFormat.Data()
    with model_path.open("rb") as f:
        model.read(f)
    root = model.roots[0]
    assert find_block(root, "SirenLights") is None, "siren lamps already authored"
    before = fingerprint(root)
    body_node = find_block(root, spec["parent"], NifFormat.NiNode) if spec["parent"] else root
    body = find_block(root, spec["body"], NifFormat.NiTriShape)
    assert body_node is not None and body is not None
    #the beacon shells are placed in the body mesh's frame, which is the parent node's
    identity = ((1, 0, 0), (0, 1, 0), (0, 0, 1))
    assert all(abs(a - b) < 1e-5 for r, s in zip(body.rotation.as_list(), identity) for a, b in zip(r, s))
    assert all(abs(c) < 1e-3 for c in body.translation.as_list()) and abs(body.scale - 1) < 1e-6
    lights = NifFormat.NiNode()
    lights.name = b"SirenLights"
    lights.flags = 14
    lights.rotation.set_identity()
    lights.scale = 1.0
    for side, triangles in zip(spec["sides"], beacons(body, spec)):
        data, centre = shell_data(body, triangles)
        glow = NifFormat.NiTriShape()
        glow.name = f"SirenGlow{side}".encode()
        glow.flags = 15
        glow.rotation.set_identity()
        glow.scale = 1.0
        glow.translation.x, glow.translation.y, glow.translation.z = centre
        glow.data = data
        props = glow_props(side)
        glow.num_properties = len(props)
        glow.properties.update_size()
        for i, p in enumerate(props):
            glow.properties[i] = p
        add_child(lights, glow)
        print(f"SirenGlow{side} centre {centre[0]:.2f} {centre[1]:.2f} {centre[2]:.2f} verts {data.num_vertices}")
    add_child(body_node, lights)
    with model_path.open("wb") as f:
        model.write(f)

    check = NifFormat.Data()
    with model_path.open("rb") as f:
        check.read(f)
    after = fingerprint(check.roots[0])
    added = {k for k in after[0] if k not in before[0]}
    assert added == {(b"SirenLights", 0), *((f"SirenGlow{side}".encode(), 0) for side in spec["sides"])}, added
    assert all(after[0][k] == v for k, v in before[0].items()), "an existing node changed"
    assert after[1] == before[1], "collision changed"
    for side in spec["sides"]:
        glow = find_block(check.roots[0], f"SirenGlow{side}", NifFormat.NiTriShape)
        assert glow.flags & 1 and glow.data.num_vertices > 0
    print("ok")


if __name__ == "__main__":
    sys.exit(main())
