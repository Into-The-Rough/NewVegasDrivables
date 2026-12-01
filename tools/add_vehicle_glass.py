#!/usr/bin/env python3
"""author front windscreen panes for the four glassless one-body vehicles.

old rusty, death car, patrol car and flatbed model their windscreens as open
apertures. the first three use raked bilinear grids fitted to the measured aperture
(ray scans against the cab shell), slightly overfilled so its edges bury in
the opaque frame. panes parent to the Body node exactly like HotrodGlass and
share its alpha/stencil/material chain, with a dedicated windshield texture
pair instead of the hotrod atlas. the flatbed follows its original glass-border
vertices as three islands in one shatterable shape.
"""
import sys
from pyffi.formats.nif import NifFormat
from fit_flatbed_glass import build_data as flatbed_data

HOTROD = "mod/meshes/drivables/hotrod/hotrod_onebody.nif"
DIFFUSE = "textures\\drivables\\vehicle_windshield_d.dds"
NORMAL = "textures\\drivables\\vehicle_windshield_n.dds"

#each island is a measured profile in Body space, not a flat quad: the bottom row
#is a lip buried in the sill, the middle rows ride a plane recessed 1.3 behind the
#measured pillar front-face rake (glass proud of the frame was visible in game),
#and the top row lands on the roof underside per column (up-ray seal points), which
#closes the see-through slot between glass top and header.
#lip=(x,z), plane=(x_ref,z_ref,dx_per_z), y=(bottom_left,bottom_right,top_left,top_right),
#top=list of 9 (x,z) seal points left to right, or ('plane', z) for a straight on-plane edge
PANES = {
    "mod/meshes/drivables/old_rusty_car/old_rusty_car_onebody.nif": ("OldRustyGlass", [
        dict(lip=(56.6, 97.0), plane=(49.4, 101.0, -0.968), y=(-55, 55, -45, 45),
             top=[(33.0, 121.3), (33.0, 122.7), (33.0, 123.6), (33.0, 124.2), (33.0, 124.4),
                  (33.0, 124.1), (33.0, 123.5), (33.0, 122.7), (33.0, 121.3)]),
    ]),
    "mod/meshes/drivables/death_car/death_car_onebody.nif": ("DeathCarGlass", [
        dict(lip=(44.2, 121.8), plane=(44.0, 122.0, -0.52), y=(-53, 53, -43, 43),
             top=[(32.3, 156.2), (32.3, 157.4), (32.3, 158.6), (32.3, 159.1), (32.3, 159.4),
                  (32.3, 159.1), (32.3, 158.6), (32.3, 157.4), (32.3, 156.2)]),
    ]),
    "mod/meshes/drivables/patrol_car/patrol_car_onebody.nif": ("PatrolCarGlass", [
        #the wreck's frame is bent, the plane splits the skewed pillar rakes and the
        #top row follows the crushed roof line, lower on the right
        dict(lip=(57.8, 103.2), plane=(53.0, 105.0, -1.2), y=(-54, 50, -48, 45),
             top=[(47.1, 118.1), (46.8, 121.7), (46.6, 123.5), (46.8, 123.8), (49.1, 122.9),
                  (45.1, 123.5), (44.8, 121.9), (45.6, 119.9), (44.8, 117.8)]),
    ]),
    "mod/meshes/drivables/truck_flatbed/truck_flatbed_onebody.nif": ("FlatbedGlass", None),
}

COLS, ROWS = 8, 4


def find_node(root, name):
    for b in root.tree():
        if type(b).__name__ == "NiNode" and b.name and b.name.decode() == name:
            return b
    return None


def find_shape(root, name):
    for b in root.tree():
        if type(b).__name__ in ("NiTriShape", "NiTriStrips") and b.name \
                and b.name.decode() == name:
            return b
    return None


def add_child(parent, node):
    n = parent.num_children
    parent.num_children = n + 1
    parent.children.update_size()
    parent.children[n] = node


def lerp(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(3))


def build_data(islands):
    data = NifFormat.NiTriShapeData()
    verts, norms, uvs, tris = [], [], [], []
    for island in islands:
        lip_x, lip_z = island["lip"]
        px, pz, slope = island["plane"]
        ybl, ybr, ytl, ytr = island["y"]
        top = island["top"]
        plane_x = lambda z: px + slope * (z - pz)
        base = len(verts)
        for c in range(COLS + 1):
            s = c / COLS
            if top[0] == "plane":
                top_x, top_z = plane_x(top[1]), top[1]
            else:
                top_x, top_z = top[c]
            for r in range(ROWS + 1):
                t = r / ROWS
                z = lip_z + (top_z - lip_z) * t
                if r == 0:
                    x = lip_x
                elif r == ROWS:
                    x = top_x
                else:
                    x = plane_x(z)
                y = (ybl + (ybr - ybl) * s) * (1 - t) + (ytl + (ytr - ytl) * s) * t
                verts.append((x, y, z))
                uvs.append((s, 1.0 - t))
        #plane normal in xz faces forward, shared by the whole island
        ln = (1.0 + slope * slope) ** 0.5
        n = (1.0 / ln, 0.0, -slope / ln)
        norms.extend([n] * ((ROWS + 1) * (COLS + 1)))
        for c in range(COLS):
            for r in range(ROWS):
                a = base + c * (ROWS + 1) + r
                b = a + ROWS + 1
                d = a + 1
                e = b + 1
                tris.append((a, b, d))
                tris.append((d, b, e))
    data.num_vertices = len(verts)
    data.has_vertices = True
    data.vertices.update_size()
    for v, src in zip(data.vertices, verts):
        v.x, v.y, v.z = src
    data.has_normals = True
    data.normals.update_size()
    for v, src in zip(data.normals, norms):
        v.x, v.y, v.z = src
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


def main():
    hotrod = NifFormat.Data()
    with open(HOTROD, "rb") as f:
        hotrod.read(f)
    donor = find_shape(hotrod.roots[0], "HotrodGlass")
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
        if type(p).__name__ == "NiMaterialProperty":
            p.name = b"windshield"
        props.append(p)

    for path, (name, islands) in PANES.items():
        model = NifFormat.Data()
        with open(path, "rb") as f:
            model.read(f)
        root = model.roots[0]
        assert find_shape(root, name) is None, f"{name} already added"
        body = find_node(root, "Body")
        assert body is not None, path
        shape = NifFormat.NiTriShape()
        shape.name = name.encode()
        shape.flags = donor.flags
        shape.rotation.set_identity()
        shape.scale = 1.0
        if name == 'FlatbedGlass':
            shape.data = flatbed_data()
        else:
            shape.data = build_data(islands)
        shape.num_properties = len(props)
        shape.properties.update_size()
        for i, p in enumerate(props):
            shape.properties[i] = p
        add_child(body, shape)
        with open(path, "wb") as f:
            model.write(f)

    for path, (name, islands) in PANES.items():
        check = NifFormat.Data()
        with open(path, "rb") as f:
            check.read(f)
        shape = find_shape(check.roots[0], name)
        assert shape is not None and shape.data.num_vertices
        texset = None
        for p in shape.properties:
            if type(p).__name__ == "BSShaderPPLightingProperty":
                texset = p.texture_set.textures[0].decode()
        print(f"{name}: {shape.data.num_vertices}v/{shape.data.num_triangles}t"
              f" radius {shape.data.radius:.1f} tex {texset}")
    print("ok")


if __name__ == "__main__":
    sys.exit(main())
