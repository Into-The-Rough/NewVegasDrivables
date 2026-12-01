#!/usr/bin/env python3
"""carve the corvega's hood out of the welded body onto its own hinge bone.

the body is rigid-skinned, so the hood becomes a new shape skinned to a new
Hood bone placed on the hinge line (rear hood edge). runtime bone writes then
swing it, flutter it, and scale it away when it tears off. also emits the
unskinned dynamic hood prop that spawns when it tears.
"""
import sys
from pyffi.formats.nif import NifFormat

BASE = "mod/meshes/drivables/corvega/"
MODEL = BASE + "corvega.nif"
SKEL = BASE + "skeleton.nif"
PROP = BASE + "corvega_hoodprop.nif"
PHYSPROXY = BASE + "corvega_physproxy.nif"
BHK_SCALE = 0.1428
BODY_COPY = ("motion_system", "quality_type", "solver_deactivation", "deactivator_type",
             "linear_damping", "angular_damping", "restitution",
             "max_linear_velocity", "max_angular_velocity", "penetration_depth")


def find_node(root, name):
    out = []

    def walk(n):
        if hasattr(n, "children"):
            if n.name.decode() == name and type(n).__name__ == "NiNode":
                out.append(n)
            for c in n.children:
                if c is not None:
                    walk(c)

    walk(root)
    return out[0] if out else None


def add_child(parent, node):
    n = parent.num_children
    parent.num_children = n + 1
    parent.children.update_size()
    parent.children[n] = node


def make_node(name, t=(0.0, 0.0, 0.0)):
    node = NifFormat.NiNode()
    node.name = name.encode()
    node.translation.x, node.translation.y, node.translation.z = t
    node.rotation.set_identity()
    node.scale = 1.0
    node.flags = 14
    return node


def build_partition(num_verts, tris):
    sp = NifFormat.NiSkinPartition()
    sp.num_skin_partition_blocks = 1
    sp.skin_partition_blocks.update_size()
    p = sp.skin_partition_blocks[0]
    p.num_vertices = num_verts
    p.num_triangles = len(tris)
    p.num_bones = 1
    p.num_strips = 0
    p.num_weights_per_vertex = 4
    p.bones.update_size()
    p.bones[0] = 0
    p.has_vertex_map = True
    p.vertex_map.update_size()
    for i in range(num_verts):
        p.vertex_map[i] = i
    p.has_vertex_weights = True
    p.vertex_weights.update_size()
    for i in range(num_verts):
        p.vertex_weights[i][0] = 1.0
        p.vertex_weights[i][1] = 0.0
        p.vertex_weights[i][2] = 0.0
        p.vertex_weights[i][3] = 0.0
    p.has_faces = True
    p.strip_lengths.update_size()
    p.triangles.update_size()
    for i, t in enumerate(tris):
        p.triangles[i].v_1, p.triangles[i].v_2, p.triangles[i].v_3 = t
    p.has_bone_indices = True
    p.bone_indices.update_size()
    for i in range(num_verts):
        for j in range(4):
            p.bone_indices[i][j] = 0
    return sp


def set_bound(data):
    vs = data.vertices
    cx = sum(v.x for v in vs) / len(vs)
    cy = sum(v.y for v in vs) / len(vs)
    cz = sum(v.z for v in vs) / len(vs)
    r = max(((v.x - cx) ** 2 + (v.y - cy) ** 2 + (v.z - cz) ** 2) ** 0.5 for v in vs)
    data.center.x, data.center.y, data.center.z = cx, cy, cz
    data.radius = r


def main():
    model = NifFormat.Data()
    with open(MODEL, "rb") as f:
        model.read(f)
    root = model.roots[0]
    body = next(b for b in model.blocks if type(b).__name__ == "NiTriShape"
                and b.name.decode() == "CorvegaBodyBody")
    bd = body.data
    vs = bd.vertices
    tris = bd.get_triangles()

    def cen(t):
        a, b, c = vs[t[0]], vs[t[1]], vs[t[2]]
        return ((a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3, (a.z + b.z + c.z) / 3)

    hood_tris, rest_tris = [], []
    for t in tris:
        cx, cy, cz = cen(t)
        if 132.0 < cx < 205.0 and abs(cy) < 72.0 and cz > 63.0:
            hood_tris.append(t)
        else:
            rest_tris.append(t)
    assert 250 < len(hood_tris) < 600, len(hood_tris)

    used = sorted({i for t in hood_tris for i in t})
    remap = {old: new for new, old in enumerate(used)}
    n_one = len(used)

    #hinge on the rear hood edge, mid width, at the surface height there
    hx = min(vs[i].x for i in used)
    edge = [i for i in used if vs[i].x < hx + 8.0]
    hz = sum(vs[i].z for i in edge) / len(edge)
    hinge = (hx + 2.0, 0.0, hz)
    print(f"hood tris {len(hood_tris)}, verts {n_one}, hinge ({hinge[0]:.1f},0,{hinge[2]:.1f})")

    #seam split: verts shared with body triangles get hood-owned duplicates so the
    #hinge bone moves only the hood, plus flipped duplicates for the underside
    n_all = len(vs)
    used_set = set(used)
    rest_used = {i for t in rest_tris for i in t}
    boundary = sorted(used_set & rest_used)
    interior = sorted(used_set - rest_used)
    dup_front = {v: n_all + i for i, v in enumerate(boundary)}
    off_back = n_all + len(boundary)
    dup_back = {v: off_back + i for i, v in enumerate(used)}
    #engine bay under the aperture: tray, walls and block masses so the open hood
    #shows machinery instead of the bare shell, textured from a dark atlas region
    hx0 = min(vs[i].x for i in used); hx1 = max(vs[i].x for i in used)
    hy0 = min(vs[i].y for i in used); hy1 = max(vs[i].y for i in used)
    hz0 = min(vs[i].z for i in used)
    ADD_BAY = False	#parked: bay geometry needs another pass, hood works without it
    tray_z = hz0 - 14.0
    #tucked under the shell where it is solid, shy of the open grille at the front
    bx0, bx1 = hx0 - 6.0, hx1 - 2.0
    by0, by1 = hy0 - 8.0, hy1 + 8.0
    bay_verts = []
    bay_tris = []

    def bay_quad(p1, p2, p3, p4, nrm):
        base = off_back + n_one + len(bay_verts)
        for p in (p1, p2, p3, p4):
            bay_verts.append((p, nrm))
        bay_tris.append((base, base + 1, base + 2))
        bay_tris.append((base, base + 2, base + 3))
        bay_tris.append((base, base + 2, base + 1))
        bay_tris.append((base, base + 3, base + 2))

    wall_top = hz0 - 1.0
    if ADD_BAY:
        bay_quad((bx0, by0, tray_z), (bx1, by0, tray_z), (bx1, by1, tray_z), (bx0, by1, tray_z), (0, 0, 1))
        bay_quad((bx0, by0, tray_z), (bx0, by1, tray_z), (bx0, by1, wall_top), (bx0, by0, wall_top), (1, 0, 0))
        bay_quad((bx1, by1, tray_z), (bx1, by0, tray_z), (bx1, by0, wall_top), (bx1, by1, wall_top), (-1, 0, 0))
        bay_quad((bx1, by0, tray_z), (bx0, by0, tray_z), (bx0, by0, wall_top), (bx1, by0, wall_top), (0, 1, 0))
        bay_quad((bx0, by1, tray_z), (bx1, by1, tray_z), (bx1, by1, wall_top), (bx0, by1, wall_top), (0, -1, 0))

    def bay_box(x0, y0, z0, x1, y1, z1):
        bay_quad((x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1), (0, 0, 1))
        bay_quad((x0, y0, z0), (x0, y1, z0), (x0, y1, z1), (x0, y0, z1), (-1, 0, 0))
        bay_quad((x1, y1, z0), (x1, y0, z0), (x1, y0, z1), (x1, y1, z1), (1, 0, 0))
        bay_quad((x1, y0, z0), (x0, y0, z0), (x0, y0, z1), (x1, y0, z1), (0, -1, 0))
        bay_quad((x0, y1, z0), (x1, y1, z0), (x1, y1, z1), (x0, y1, z1), (0, 1, 0))

    if ADD_BAY:
        mx, my = (bx0 + bx1) / 2, (by0 + by1) / 2
        bay_box(mx - 16, my - 18, tray_z, mx + 16, my + 18, tray_z + 11)
        bay_box(mx - 7, my - 8, tray_z + 11, mx + 7, my + 8, tray_z + 16)
    else:
        bay_verts.clear()
        bay_tris.clear()
    n_bay = len(bay_verts)
    bd.num_vertices = off_back + n_one + n_bay
    bd.vertices.update_size()
    bd.normals.update_size()
    bd.tangents.update_size()
    bd.bitangents.update_size()
    bd.uv_sets.update_size()
    def copy_vert(dst, src_i, flip):
        #the underside skin sits below the surface or it z-fights the top faces
        off = 0.7 if flip else 0.0
        bd.vertices[dst].x = vs[src_i].x - bd.normals[src_i].x * off
        bd.vertices[dst].y = vs[src_i].y - bd.normals[src_i].y * off
        bd.vertices[dst].z = vs[src_i].z - bd.normals[src_i].z * off
        s = -1.0 if flip else 1.0
        bd.normals[dst].x = bd.normals[src_i].x * s
        bd.normals[dst].y = bd.normals[src_i].y * s
        bd.normals[dst].z = bd.normals[src_i].z * s
        bd.tangents[dst].x, bd.tangents[dst].y, bd.tangents[dst].z = \
            bd.tangents[src_i].x, bd.tangents[src_i].y, bd.tangents[src_i].z
        bd.bitangents[dst].x = bd.bitangents[src_i].x * s
        bd.bitangents[dst].y = bd.bitangents[src_i].y * s
        bd.bitangents[dst].z = bd.bitangents[src_i].z * s
        bd.uv_sets[0][dst].u = bd.uv_sets[0][src_i].u
        bd.uv_sets[0][dst].v = bd.uv_sets[0][src_i].v
    for v, dst in dup_front.items():
        copy_vert(dst, v, False)
    for v, dst in dup_back.items():
        copy_vert(dst, v, True)
    uvr = (0.69, 0.74, 0.77, 0.85)
    for k, (p, nrm) in enumerate(bay_verts):
        i = off_back + n_one + k
        bd.vertices[i].x, bd.vertices[i].y, bd.vertices[i].z = p
        bd.normals[i].x, bd.normals[i].y, bd.normals[i].z = nrm
        tx = (0.0, 1.0, 0.0) if abs(nrm[0]) > 0.5 else (1.0, 0.0, 0.0)
        bd.tangents[i].x, bd.tangents[i].y, bd.tangents[i].z = tx
        bd.bitangents[i].x = nrm[1] * tx[2] - nrm[2] * tx[1]
        bd.bitangents[i].y = nrm[2] * tx[0] - nrm[0] * tx[2]
        bd.bitangents[i].z = nrm[0] * tx[1] - nrm[1] * tx[0]
        corner = k % 4
        bd.uv_sets[0][i].u = uvr[0] if corner in (0, 3) else uvr[1]
        bd.uv_sets[0][i].v = uvr[2] if corner in (0, 1) else uvr[3]
    def g(v):
        return dup_front.get(v, v)
    front_tris = [(g(a), g(b), g(c)) for a, b, c in hood_tris]
    back_tris = [(dup_back[a], dup_back[c], dup_back[b]) for a, b, c in hood_tris]
    all_tris = rest_tris + front_tris + back_tris + bay_tris
    bd.num_triangles = len(all_tris)
    bd.num_triangle_points = len(all_tris) * 3
    bd.triangles.update_size()
    for i, t in enumerate(all_tris):
        bd.triangles[i].v_1, bd.triangles[i].v_2, bd.triangles[i].v_3 = t

    marker = make_node("Hood", hinge)
    add_child(root, marker)

    #the hood verts move from the Body bone to a new Hood bone on the same skin
    osi = body.skin_instance
    sd = osi.data
    osi.num_bones = 2
    osi.bones.update_size()
    osi.bones[1] = marker
    hood_verts = set(interior) | set(dup_front.values()) | set(dup_back.values())
    body_weights = [(w.index, w.weight) for w in sd.bone_list[0].vertex_weights
                    if w.index not in hood_verts]
    body_weights += [(off_back + n_one + k, 1.0) for k in range(n_bay)]
    sd.num_bones = 2
    sd.bone_list.update_size()
    b0 = sd.bone_list[0]
    b0.num_vertices = len(body_weights)
    b0.vertex_weights.update_size()
    for i, (idx, wt) in enumerate(body_weights):
        b0.vertex_weights[i].index = idx
        b0.vertex_weights[i].weight = wt
    b1 = sd.bone_list[1]
    b1.skin_transform.rotation.set_identity()
    b1.skin_transform.scale = 1.0
    b1.skin_transform.translation.x = -hinge[0]
    b1.skin_transform.translation.y = -hinge[1]
    b1.skin_transform.translation.z = -hinge[2]
    hcx = sum(vs[i].x for i in used) / n_one
    hcy = sum(vs[i].y for i in used) / n_one
    hcz = sum(vs[i].z for i in used) / n_one
    b1.bounding_sphere_offset.x = hcx - hinge[0]
    b1.bounding_sphere_offset.y = hcy - hinge[1]
    b1.bounding_sphere_offset.z = hcz - hinge[2]
    b1.bounding_sphere_radius = max(((vs[i].x - hcx) ** 2 + (vs[i].y - hcy) ** 2
        + (vs[i].z - hcz) ** 2) ** 0.5 for i in used) + 1.0
    hv = sorted(hood_verts)
    b1.num_vertices = len(hv)
    b1.vertex_weights.update_size()
    for i, idx in enumerate(hv):
        b1.vertex_weights[i].index = idx
        b1.vertex_weights[i].weight = 1.0

    nsp = build_partition(bd.num_vertices, all_tris)
    p = nsp.skin_partition_blocks[0]
    p.num_bones = 2
    p.bones.update_size()
    p.bones[0] = 0
    p.bones[1] = 1
    for idx in hv:
        p.bone_indices[idx][0] = 1
    osi.skin_partition = nsp
    osi.data.skin_partition = nsp
    set_bound(bd)

    with open(MODEL, "wb") as f:
        model.write(f)

    skel = NifFormat.Data()
    with open(SKEL, "rb") as f:
        skel.read(f)
    bodybone = find_node(skel.roots[0], "Body")
    assert bodybone is not None and find_node(skel.roots[0], "Hood") is None
    add_child(bodybone, make_node("Hood", hinge))
    with open(SKEL, "wb") as f:
        skel.write(f)

    #the dynamic prop: same geometry recentred to its centroid, thin box hull
    #a loaded file donates a valid header, from-scratch Data writes a broken one
    prop = NifFormat.Data()
    with open(PHYSPROXY, "rb") as f:
        prop.read(f)
    proot = make_node("CorvegaHoodProp")
    prop.roots = [proot]
    pshape = NifFormat.NiTriShape()
    pshape.name = b"HoodProp"
    pshape.flags = body.flags
    pshape.rotation.set_identity()
    pshape.scale = 1.0
    pd = NifFormat.NiTriShapeData()
    pshape.data = pd
    cx, cy, cz = hcx, hcy, hcz
    prop_src = sorted(used) + list(range(off_back, off_back + n_one))
    prop_map = {old: new for new, old in enumerate(prop_src)}
    pd.num_vertices = len(prop_src)
    pd.has_vertices = True
    pd.vertices.update_size()
    pd.has_normals = True
    pd.normals.update_size()
    pd.num_uv_sets = 1
    pd.has_uv = True
    pd.uv_sets.update_size()
    pd.extra_vectors_flags = bd.extra_vectors_flags
    pd.consistency_flags = bd.consistency_flags
    pd.tangents.update_size()
    pd.bitangents.update_size()
    for new, old in enumerate(prop_src):
        pd.vertices[new].x = bd.vertices[old].x - cx
        pd.vertices[new].y = bd.vertices[old].y - cy
        pd.vertices[new].z = bd.vertices[old].z - cz
        pd.normals[new].x, pd.normals[new].y, pd.normals[new].z = \
            bd.normals[old].x, bd.normals[old].y, bd.normals[old].z
        pd.tangents[new].x, pd.tangents[new].y, pd.tangents[new].z = \
            bd.tangents[old].x, bd.tangents[old].y, bd.tangents[old].z
        pd.bitangents[new].x, pd.bitangents[new].y, pd.bitangents[new].z = \
            bd.bitangents[old].x, bd.bitangents[old].y, bd.bitangents[old].z
        pd.uv_sets[0][new].u = bd.uv_sets[0][old].u
        pd.uv_sets[0][new].v = bd.uv_sets[0][old].v
    prop_tris = [(prop_map[a], prop_map[b], prop_map[c]) for a, b, c in hood_tris] \
        + [(prop_map[a], prop_map[b], prop_map[c]) for a, b, c in back_tris]
    pd.num_triangles = len(prop_tris)
    pd.num_triangle_points = len(prop_tris) * 3
    pd.has_triangles = True
    pd.triangles.update_size()
    for i, t in enumerate(prop_tris):
        pd.triangles[i].v_1, pd.triangles[i].v_2, pd.triangles[i].v_3 = t
    set_bound(pd)
    pshape.num_properties = body.num_properties
    pshape.properties.update_size()
    for i in range(body.num_properties):
        pshape.properties[i] = body.properties[i]
    add_child(proot, pshape)

    phys = NifFormat.Data()
    with open(PHYSPROXY, "rb") as f:
        phys.read(f)
    pbody = phys.roots[0].collision_object.body
    rb = NifFormat.bhkRigidBodyT()
    for fld in BODY_COPY:
        setattr(rb, fld, getattr(pbody, fld))
    rb.havok_col_filter.layer = pbody.havok_col_filter.layer
    rb.friction = 0.5
    rb.mass = 25.0
    xs = [abs(v.x) for v in pd.vertices]
    ys = [abs(v.y) for v in pd.vertices]
    box = NifFormat.bhkBoxShape()
    box.radius = 0.05
    box.dimensions.x = max(xs) * BHK_SCALE
    box.dimensions.y = max(ys) * BHK_SCALE
    box.dimensions.z = max(6.0 * BHK_SCALE, 0.4)
    rb.shape = box
    rb.rotation.x = rb.rotation.y = rb.rotation.z = 0.0
    rb.rotation.w = 1.0
    s = rb.mass / float(pbody.mass)
    for r in (1, 2, 3):
        for c in (1, 2, 3, 4):
            setattr(rb.inertia, f"m_{r}{c}", getattr(pbody.inertia, f"m_{r}{c}") * s)
    co = NifFormat.bhkCollisionObject()
    co.target = proot
    co.flags = 1
    co.body = rb
    proot.collision_object = co
    with open(PROP, "wb") as f:
        prop.write(f)

    for path in (MODEL, SKEL, PROP):
        check = NifFormat.Data()
        with open(path, "rb") as f:
            check.read(f)
        names = [b.name.decode() for b in check.blocks
                 if hasattr(b, "name") and b.name and b"Hood" in b.name]
        print(f"{path.split('/')[-1]}: hood blocks {names}")
        for b in check.blocks:
            if type(b).__name__ == "NiTriShape" and hasattr(b, "name") and b.name and b.name == b"CorvegaBodyBody":
                print(f"  body verts {b.data.num_vertices} tris {b.data.num_triangles} "
                      f"skin bones {[x.name.decode() for x in b.skin_instance.bones]}")
    print("ok")


if __name__ == "__main__":
    sys.exit(main())
