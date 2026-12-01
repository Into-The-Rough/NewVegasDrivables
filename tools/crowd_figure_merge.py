#!/usr/bin/env python3
"""Collapse a race spectator's shapes that share a material into one draw each.

A figure arrives as the vanilla outfit's pieces, every one a draw in every lighting pass. Skinned
pieces are re-bound to the figure's own rest skeleton so pieces from different files can share one
skin, rigid pieces under one bone are moved into the first piece's space.
  python3 tools/crowd_figure_merge.py           merge the shipped figures in place
  python3 tools/crowd_figure_merge.py --check   fail if a shipped figure still has mergeable shapes
"""
import argparse
import sys
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
MESHES = ROOT / "mod/meshes/drivables/crowd"
#the engine's skinning shader takes this many bones a partition and weights a vertex
PARTITION_BONES, VERTEX_BONES = 18, 4
#units (70 to the metre) a merged vertex may sit from where its source shape put it. the test poses turn
#every bone up to 50 degrees at random, far past any clip, and a vanilla bind is only that exact
TOLERANCE = 0.1
POSES = 6


def rows(m44):
    return np.array(m44.as_list(), dtype=np.float64)


def geometry(root):
    out = []

    def walk(node):
        for child in getattr(node, "children", []):
            if child is None:
                continue
            if isinstance(child, (NifFormat.NiTriShape, NifFormat.NiTriStrips)):
                out.append((child, node))
            else:
                walk(child)
    walk(root)
    return out


def material(shape):
    key = [bool(shape.skin_instance), int(shape.flags)]
    for prop in shape.get_properties():
        if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
            key.append(("shader", int(prop.shader_type), tuple(getattr(prop.shader_flags, n) for n in prop.shader_flags._names),
                        tuple(t.decode().lower() for t in prop.texture_set.textures), round(float(prop.environment_map_scale), 4),
                        int(prop.texture_clamp_mode)))
        elif isinstance(prop, NifFormat.NiAlphaProperty):
            key.append(("alpha", int(prop.flags), int(prop.threshold)))
        elif isinstance(prop, NifFormat.NiStencilProperty):
            key.append(("stencil", int(prop.flags)))
        elif isinstance(prop, NifFormat.NiMaterialProperty):
            c = lambda v: (round(v.r, 4), round(v.g, 4), round(v.b, 4))
            key.append(("material", c(prop.ambient_color), c(prop.diffuse_color), c(prop.specular_color), c(prop.emissive_color),
                        round(float(prop.glossiness), 3), round(float(prop.alpha), 4)))
        else:
            key.append((type(prop).__name__,))
    return tuple(sorted(key, key=repr))


def arrays(shape):
    d = shape.data
    count = d.num_vertices
    assert d.has_normals and len(d.tangents) == count and len(d.bitangents) == count and len(d.uv_sets) == 1, shape.name
    vec = lambda items: np.array([(p.x, p.y, p.z) for p in items], dtype=np.float64).reshape(-1, 3)
    out = {"verts": vec(d.vertices), "norms": vec(d.normals), "tangents": vec(d.tangents), "bitangents": vec(d.bitangents),
           "uvs": np.array([(q.u, q.v) for q in d.uv_sets[0]], dtype=np.float64),
           "tris": np.array(d.get_triangles(), dtype=np.int64).reshape(-1, 3),
           "colours": np.array([(c.r, c.g, c.b, c.a) for c in d.vertex_colors], dtype=np.float64) if d.has_vertex_colors else None}
    return out


def bone_matrices(shape, world):
    #the engine's palette 0xE6FE30 is skin to bone times bone world: the shape's own transform and the
    #skin's overall one take no part in where a skinned vertex is drawn
    inst = shape.skin_instance
    return [rows(inst.data.bone_list[i].get_transform()) @ world[bone.name] for i, bone in enumerate(inst.bones)]


def skinned(shape, world, source=None):
    #positions and the three frame vectors where the skin puts them under the given bone transforms
    a = source or arrays(shape)
    inst = shape.skin_instance
    mats = bone_matrices(shape, world)
    count = len(a["verts"])
    homogeneous = np.concatenate([a["verts"], np.ones((count, 1))], axis=1)
    out = {k: np.zeros((count, 3)) for k in ("verts", "norms", "tangents", "bitangents")}
    total = np.zeros(count)
    for i, m in enumerate(mats):
        weights = inst.data.bone_list[i].vertex_weights
        if not len(weights):
            continue
        index = np.array([w.index for w in weights], dtype=np.int64)
        weight = np.array([w.weight for w in weights], dtype=np.float64)
        rotation = m[:3, :3] / np.linalg.norm(m[0, :3])
        out["verts"][index] += weight[:, None] * (homogeneous[index] @ m)[:, :3]
        for k in ("norms", "tangents", "bitangents"):
            out[k][index] += weight[:, None] * (a[k][index] @ rotation)
        total[index] += weight
    assert np.all(total > 0.999) and np.all(total < 1.001), (shape.name, float(total.min()), float(total.max()))
    for k in ("norms", "tangents", "bitangents"):
        out[k] /= np.maximum(np.linalg.norm(out[k], axis=1, keepdims=True), 1e-9)
    return out


def weights_by_name(shape):
    #the weights the engine draws with are the partitions' four a vertex, the skin data may list a fifth
    inst = shape.skin_instance
    out, seen = {}, set()
    for part in inst.skin_partition.skin_partition_blocks:
        for local in range(part.num_vertices):
            index = int(part.vertex_map[local])
            if index in seen:
                continue
            seen.add(index)
            for k in range(part.num_weights_per_vertex):
                weight = float(part.vertex_weights[local][k])
                if weight > 0:
                    name = inst.bones[part.bones[part.bone_indices[local][k]]].name
                    out.setdefault(name, {})[index] = out.get(name, {}).get(index, 0.0) + weight
    assert len(seen) == shape.data.num_vertices, (shape.name, len(seen), shape.data.num_vertices)
    return out


def write(shape, parts):
    d = shape.data
    count = sum(len(p["verts"]) for p in parts)
    assert count < 65536, (shape.name, count)
    colours = any(p["colours"] is not None for p in parts)
    cat = lambda k: np.concatenate([p[k] for p in parts])
    tris, base = [], 0
    for p in parts:
        tris.append(p["tris"] + base)
        base += len(p["verts"])
    d.num_vertices = count
    d.has_vertex_colors = colours
    for field in ("vertices", "normals", "tangents", "bitangents", "vertex_colors", "uv_sets"):
        getattr(d, field).update_size()
    for field, key in (("vertices", "verts"), ("normals", "norms"), ("tangents", "tangents"), ("bitangents", "bitangents")):
        target = getattr(d, field)
        for i, (x, y, z) in enumerate(cat(key)):
            target[i].x, target[i].y, target[i].z = float(x), float(y), float(z)
    for i, (u, v) in enumerate(cat("uvs")):
        d.uv_sets[0][i].u, d.uv_sets[0][i].v = float(u), float(v)
    if colours:
        white = lambda p: p["colours"] if p["colours"] is not None else np.ones((len(p["verts"]), 4))
        for i, (r, g, b, a) in enumerate(np.concatenate([white(p) for p in parts])):
            c = d.vertex_colors[i]
            c.r, c.g, c.b, c.a = float(r), float(g), float(b), float(a)
    d.set_triangles([tuple(int(v) for v in t) for t in np.concatenate(tris)])
    d.update_center_radius()


def merge_skinned(root, group, world):
    carrier = group[0]
    parts, weights, base = [], {}, 0
    for shape in group:
        source = arrays(shape)
        rest = skinned(shape, world, source)
        #the frame vectors come from the full skin, the positions from the weights the engine draws with
        rest["verts"] = drawn(shape, world)
        parts.append(dict(source, **rest))
        for bone, entries in weights_by_name(shape).items():
            weights.setdefault(bone, {}).update({index + base: w for index, w in entries.items()})
        base += len(source["verts"])
    bones = {}

    def walk(node):
        if isinstance(node, NifFormat.NiNode):
            bones[node.name] = node
            for child in node.children:
                if child is not None:
                    walk(child)
    walk(root)
    write(carrier, parts)
    #the rest positions are in the figure's space, so the carrier sits on the root untransformed
    assert carrier in list(root.children), carrier.name
    carrier.set_transform(identity())
    inst = NifFormat.NiSkinInstance()
    inst.skeleton_root = root
    inst.data = NifFormat.NiSkinData()
    inst.data.has_vertex_weights = True
    inst.data.set_transform(identity())
    carrier.skin_instance = inst
    #bones in skeleton order, so the same figure always writes the same file
    order = [name for name in bones if name in weights]
    for name in order:
        carrier.add_bone(bones[name], weights[name])
    carrier.update_bind_position()
    #the engine bounds and culls a skinned shape by the spheres its bones carry
    carrier.update_skin_center_radius()
    #a bone holding a single vertex comes out as a point, give it room so its sphere still counts
    for bone in carrier.skin_instance.data.bone_list:
        bone.bounding_sphere_radius = max(float(bone.bounding_sphere_radius), 0.5)
    carrier.update_skin_partition(maxbonesperpartition=PARTITION_BONES, maxbonespervertex=VERTEX_BONES, stripify=False,
                                  stitchstrips=False, padbones=False)
    return carrier


def drawn(shape, world):
    #where the partitions the engine draws from put each vertex, and which vertices they cover
    inst = shape.skin_instance
    mats = bone_matrices(shape, world)
    verts = arrays(shape)["verts"]
    out = np.full((len(verts), 3), np.nan)
    blocks = inst.skin_partition.skin_partition_blocks
    for part in blocks:
        assert 0 < part.num_bones <= PARTITION_BONES and part.num_weights_per_vertex <= VERTEX_BONES, (shape.name, part.num_bones)
        assert part.has_vertex_map and part.has_vertex_weights and part.has_bone_indices and part.has_faces, shape.name
        for local in range(part.num_vertices):
            index = part.vertex_map[local]
            at = np.zeros(4)
            total = 0.0
            for k in range(part.num_weights_per_vertex):
                weight = part.vertex_weights[local][k]
                if weight > 0:
                    at += weight * (np.append(verts[index], 1.0) @ mats[part.bones[part.bone_indices[local][k]]])
                    total += weight
            assert abs(total - 1.0) < 1e-3, (shape.name, index, total)
            out[index] = at[:3]
    assert not np.isnan(out).any(), (shape.name, "a vertex no partition draws")
    return out


def sound(shape, root):
    #what the engine needs of a merged skin: a partition for every triangle and a bound on every bone
    inst = shape.skin_instance
    assert type(inst) is NifFormat.NiSkinInstance and inst.skeleton_root is root and inst.data.num_bones == inst.num_bones
    assert all(b.bounding_sphere_radius > 0 for b in inst.data.bone_list), shape.name
    triangles = sum(part.num_triangles for part in inst.skin_partition.skin_partition_blocks)
    assert triangles == shape.data.num_triangles, (shape.name, triangles, shape.data.num_triangles)


def identity():
    m = NifFormat.Matrix44()
    m.set_identity()
    return m


def merge_rigid(group, parent):
    carrier = group[0]
    home = np.linalg.inv(rows(carrier.get_transform(parent)))
    parts = []
    for shape in group:
        a = arrays(shape)
        m = rows(shape.get_transform(parent)) @ home
        rotation = m[:3, :3] / np.linalg.norm(m[0, :3])
        a["verts"] = (np.concatenate([a["verts"], np.ones((len(a["verts"]), 1))], axis=1) @ m)[:, :3]
        for k in ("norms", "tangents", "bitangents"):
            a[k] = a[k] @ rotation
        parts.append(a)
    write(carrier, parts)
    return carrier


def random_world(root, seed):
    #every bone turned a random way, far outside any clip, so a wrong bind cannot hide
    rng = np.random.default_rng(seed)
    world = {}

    def walk(node, parent):
        local = rows(node.get_transform())
        if node is not root:
            axis = rng.normal(size=3)
            axis /= np.linalg.norm(axis)
            angle = rng.uniform(-0.9, 0.9)
            k = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
            turn = np.eye(4)
            turn[:3, :3] = np.eye(3) + np.sin(angle) * k + (1 - np.cos(angle)) * (k @ k)
            local = turn @ local
        here = local @ parent
        world[node.name] = here
        for child in node.children:
            if isinstance(child, NifFormat.NiNode):
                walk(child, here)
    walk(root, np.eye(4))
    return world


def rest_world(root):
    world = {}

    def walk(node, parent):
        here = rows(node.get_transform()) @ parent
        world[node.name] = here
        for child in node.children:
            if isinstance(child, NifFormat.NiNode):
                walk(child, here)
    walk(root, np.eye(4))
    return world


def placed(shape, parent, root, world):
    #where the engine draws a shape's vertices in the figure's space under a pose
    if shape.skin_instance:
        return drawn(shape, world)
    a = arrays(shape)
    m = rows(shape.get_transform(parent)) @ world[parent.name]
    return (np.concatenate([a["verts"], np.ones((len(a["verts"]), 1))], axis=1) @ m)[:, :3]


def merge(root):
    """Merge in place. Returns shapes before, shapes after and the worst vertex error over the test poses."""
    found = geometry(root)
    groups = {}
    for shape, parent in found:
        groups.setdefault((material(shape), id(parent)), []).append((shape, parent))
    world = rest_world(root)
    poses = [random_world(root, seed) for seed in range(POSES)]
    worst, removed = 0.0, []
    for members in groups.values():
        if len(members) < 2:
            continue
        shapes = [s for s, _ in members]
        parent = members[0][1]
        expected = [np.concatenate([placed(s, parent, root, pose) for s in shapes]) for pose in poses]
        carrier = merge_skinned(root, shapes, world) if shapes[0].skin_instance else merge_rigid(shapes, parent)
        if carrier.skin_instance:
            sound(carrier, root)
        for pose, want in zip(poses, expected):
            error = float(np.abs(placed(carrier, parent, root, pose) - want).max())
            worst = max(worst, error)
            assert error < TOLERANCE, (carrier.name, error)
        removed += [(s, parent) for s in shapes[1:]]
    for shape, parent in removed:
        kids = [c for c in parent.children if c is not shape]
        parent.num_children = len(kids)
        parent.children.update_size()
        for i, c in enumerate(kids):
            parent.children[i] = c
    return len(found), len(found) - len(removed), worst


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    before = after = 0
    for path in sorted(MESHES.glob("figure_*.nif")):
        data = NifFormat.Data()
        with open(path, "rb") as stream:
            data.read(stream)
        had, has, worst = merge(data.roots[0])
        before += had
        after += has
        print(f"{path.name}: {had} shapes to {has}, worst vertex error {worst:.5f}", flush=True)
        if args.check:
            assert had == has, f"{path.name} still has shapes that share a material"
        elif had != has:
            with open(path, "wb") as stream:
                data.write(stream)
    print(f"{before} shapes to {after}")


if __name__ == "__main__":
    sys.exit(main())
