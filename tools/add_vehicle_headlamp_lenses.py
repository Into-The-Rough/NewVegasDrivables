#!/usr/bin/env python3
"""author HeadlampDeadL/R and HeadlampGlowL/R discs on the headlight anchors.

intact lamps stay pure vanilla, nothing is added over the modelled lamp faces.
the dead disc is a smashed-glass face that ships hidden and is revealed by the
runtime when that lamp is shot out, so the damage reads parked and in daylight.
the glow disc is a warm vertex-faded halo revealed while the lights are on.
the death car keeps its factory-smashed lamps and gets neither. dead chain
shared from the hotrod glass donor with the smashed texture, glow chain from
the rear lamp glow with a fresh warm material.
"""
import math
import sys
from pyffi.formats.nif import NifFormat

HOTROD = "mod/meshes/drivables/hotrod/hotrod_onebody.nif"
DIFFUSE = "textures\\drivables\\headlamp_dead_d.dds"
NORMAL = "textures\\drivables\\vehicle_windshield_n.dds"

DISC_RADIUS = {
    "old_rusty_car": 11.0,
    "patrol_car": 10.0,
    "truck_flatbed": 16.0,
    "truck_army": 16.0,
    "truck_fire": 16.0,
    "hotrod": 10.0,
    "buggy": 6.5,
    "corvega": 11.0,
    "buggy_736": 9.0,
    "highwayman": 7.0,
    "motor_chariot": 6.0,
}
SEGMENTS = 12

#the highwayman's original anchors sat between its quad pods, move them onto the outer pods
ANCHOR_MOVE = {
    "highwayman": ((68.0, 66.0), (-68.0, 66.0)),
}

#the donor cone was authored for the highwayman's lamps, small trumpets shrink it
CONE_SCALE = {
    "motor_chariot": 0.6,
    "truck_flatbed": 1.25,
    "truck_army": 1.25,
    "truck_fire": 1.25,
    "buggy": 0.6,
    "buggy_736": 0.75,
}


def find_block(root, name, kinds):
    for b in root.tree():
        if type(b).__name__ in kinds and b.name and b.name.decode() == name:
            return b
    return None


def add_child(parent, node):
    n = parent.num_children
    parent.num_children = n + 1
    parent.children.update_size()
    parent.children[n] = node


def build_disc(radius):
    data = NifFormat.NiTriShapeData()
    verts = [(0.0, 0.0, 0.0)]
    uvs = [(0.5, 0.5)]
    for i in range(SEGMENTS):
        a = 2.0 * math.pi * i / SEGMENTS
        verts.append((0.0, radius * math.cos(a), radius * math.sin(a)))
        uvs.append((0.5 + 0.5 * math.cos(a), 0.5 - 0.5 * math.sin(a)))
    tris = [(0, 1 + i, 1 + (i + 1) % SEGMENTS) for i in range(SEGMENTS)]
    data.num_vertices = len(verts)
    data.has_vertices = True
    data.vertices.update_size()
    for v, src in zip(data.vertices, verts):
        v.x, v.y, v.z = src
    data.has_normals = True
    data.normals.update_size()
    for v in data.normals:
        v.x, v.y, v.z = 1.0, 0.0, 0.0
    data.num_uv_sets = 1
    data.uv_sets.update_size()
    for v, src in zip(data.uv_sets[0], uvs):
        v.u, v.v = src
    data.num_triangles = len(tris)
    data.num_triangle_points = len(tris) * 3
    data.has_triangles = True
    data.triangles.update_size()
    for t, src in zip(data.triangles, tris):
        t.v_1, t.v_2, t.v_3 = src
    data.consistency_flags = 16384
    data.update_center_radius()
    return data


def build_glow_disc(radius):
    data = NifFormat.NiTriShapeData()
    verts = [(0.0, 0.0, 0.0)]
    uvs = [(0.5, 0.5)]
    cols = [(1.0, 1.0, 1.0, 1.0)]
    for ring, (r, alpha) in enumerate(((0.55, 1.0), (1.0, 0.0))):
        for i in range(SEGMENTS):
            a = 2.0 * math.pi * i / SEGMENTS
            verts.append((0.0, radius * r * math.cos(a), radius * r * math.sin(a)))
            uvs.append((0.5 + 0.5 * r * math.cos(a), 0.5 - 0.5 * r * math.sin(a)))
            cols.append((1.0, 1.0, 1.0, alpha))
    tris = [(0, 1 + i, 1 + (i + 1) % SEGMENTS) for i in range(SEGMENTS)]
    for i in range(SEGMENTS):
        j = (i + 1) % SEGMENTS
        tris.append((1 + i, 13 + i, 1 + j))
        tris.append((1 + j, 13 + i, 13 + j))
    data.num_vertices = len(verts)
    data.has_vertices = True
    data.vertices.update_size()
    for v, s in zip(data.vertices, verts):
        v.x, v.y, v.z = s
    data.has_normals = True
    data.normals.update_size()
    for v in data.normals:
        v.x, v.y, v.z = 1.0, 0.0, 0.0
    data.has_vertex_colors = True
    data.vertex_colors.update_size()
    for c, s in zip(data.vertex_colors, cols):
        c.r, c.g, c.b, c.a = s
    data.num_uv_sets = 1
    data.uv_sets.update_size()
    for v, s in zip(data.uv_sets[0], uvs):
        v.u, v.v = s
    data.num_triangles = len(tris)
    data.num_triangle_points = len(tris) * 3
    data.has_triangles = True
    data.triangles.update_size()
    for t, s in zip(data.triangles, tris):
        t.v_1, t.v_2, t.v_3 = s
    data.consistency_flags = 16384
    data.update_center_radius()
    return data


HIGHWAYMAN = "mod/meshes/drivables/highwayman/highwayman_onebody.nif"


def fresh_dead_props():
    #fnv shader properties carry their geometry's render passes, every shape
    #needs private property instances, a fresh parse guarantees that
    data = NifFormat.Data()
    with open(HOTROD, "rb") as f:
        data.read(f)
    donor = find_block(data.roots[0], "HotrodGlass", ("NiTriShape",))
    assert donor is not None
    textures = NifFormat.BSShaderTextureSet()
    textures.num_textures = 6
    textures.textures.update_size()
    textures.textures[0] = DIFFUSE.encode()
    textures.textures[1] = NORMAL.encode()
    props = []
    for p in donor.properties:
        if type(p).__name__ == "BSShaderPPLightingProperty":
            p.texture_set = textures
        props.append(p)
    return props


def fresh_glow_props():
    data = NifFormat.Data()
    with open(HIGHWAYMAN, "rb") as f:
        data.read(f)
    #the fleet rear light pass split the donor glow per side, either name carries the glow chain
    donor = find_block(data.roots[0], "RearLampBrakeGlow", ("NiTriShape",)) \
        or find_block(data.roots[0], "RearLampBrakeGlowL", ("NiTriShape",))
    assert donor is not None
    material = NifFormat.NiMaterialProperty()
    material.name = b"headlamp_glow"
    for channel in (material.ambient_color, material.diffuse_color):
        channel.r = channel.g = channel.b = 0.0
    material.specular_color.r = material.specular_color.g = \
        material.specular_color.b = 0.0
    material.emissive_color.r = 1.0
    material.emissive_color.g = 0.93
    material.emissive_color.b = 0.72
    material.glossiness = 10.0
    material.alpha = 1.0
    return [material if type(p).__name__ == "NiMaterialProperty" else p
            for p in donor.properties]


def fresh_cone_props():
    data = NifFormat.Data()
    with open(HIGHWAYMAN, "rb") as f:
        data.read(f)
    donor = find_block(data.roots[0], "HeadlightConeL", ("NiTriShape",))
    assert donor is not None
    return list(donor.properties)


def main():
    wanted = sys.argv[1:]
    for vehicle, radius in DISC_RADIUS.items():
        if wanted and vehicle not in wanted:
            continue
        path = f"mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif"
        model = NifFormat.Data()
        with open(path, "rb") as f:
            model.read(f)
        root = model.roots[0]
        assert find_block(root, "HeadlampDeadL", ("NiTriShape",)) is None, vehicle
        cone_scale = CONE_SCALE.get(vehicle, 1.0)
        move = ANCHOR_MOVE.get(vehicle)
        for k, side in enumerate(("L", "R")):
            anchor = find_block(root, f"Headlight{side}", ("NiNode",))
            assert anchor is not None, f"{vehicle} missing Headlight{side}"
            if move:
                anchor.translation.y, anchor.translation.z = move[k]
            cone = find_block(root, f"HeadlightCone{side}", ("NiTriShape",))
            if cone is not None:
                cone.scale = cone_scale
                if vehicle == "highwayman":
                    #its original pair shared one shader chain, split it
                    fresh = fresh_cone_props()
                    cone.num_properties = len(fresh)
                    cone.properties.update_size()
                    for i, p in enumerate(fresh):
                        cone.properties[i] = p
            dead = NifFormat.NiTriShape()
            dead.name = f"HeadlampDead{side}".encode()
            dead.flags = 15
            dead.rotation.set_identity()
            dead.scale = 1.0
            dead.translation.x = 2.5
            dead.data = build_disc(radius)
            dead_props = fresh_dead_props()
            dead.num_properties = len(dead_props)
            dead.properties.update_size()
            for i, p in enumerate(dead_props):
                dead.properties[i] = p
            add_child(anchor, dead)
            glow = NifFormat.NiTriShape()
            glow.name = f"HeadlampGlow{side}".encode()
            glow.flags = 15
            glow.rotation.set_identity()
            glow.scale = 1.0
            glow.translation.x = 3.0
            glow.data = build_glow_disc(radius + 3.0)
            glow_props = fresh_glow_props()
            glow.num_properties = len(glow_props)
            glow.properties.update_size()
            for i, p in enumerate(glow_props):
                glow.properties[i] = p
            add_child(anchor, glow)
        with open(path, "wb") as f:
            model.write(f)
        print(f"{vehicle:14s} dead+glow r{radius}")

    for vehicle in DISC_RADIUS:
        if wanted and vehicle not in wanted:
            continue
        path = f"mod/meshes/drivables/{vehicle}/{vehicle}_onebody.nif"
        check = NifFormat.Data()
        with open(path, "rb") as f:
            check.read(f)
        assert find_block(check.roots[0], "HeadlampDeadL", ("NiTriShape",))
        assert find_block(check.roots[0], "HeadlampDeadR", ("NiTriShape",))
        assert find_block(check.roots[0], "HeadlampGlowL", ("NiTriShape",))
        assert find_block(check.roots[0], "HeadlampGlowR", ("NiTriShape",))
    print("ok")


if __name__ == "__main__":
    sys.exit(main())
