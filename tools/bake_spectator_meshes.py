#!/usr/bin/env python3
#bakes the race spectators into rigid pose meshes matching the sprite frames: python3 tools/bake_spectator_meshes.py
import argparse
import json
import os
import time
from multiprocessing import Pool
from pathlib import Path

import numpy as np
from PIL import Image
from pyffi.formats.nif import NifFormat

import bake_ghoul_impostors as poser
import bake_ghoul_sprites as sprites
import bake_spectator_sprites as crowd

ROOT = crowd.ROOT
MESH_OUT = ROOT / "mod/meshes/drivables/crowd"
TEXTURE_OUT = ROOT / "mod/textures/drivables/crowd"
TEXTURE_GAME = "textures\\drivables\\crowd\\"
COMPARE_OUT = ROOT.parent / "_specs/DrivablesNVSE/race_crowd/spectator_mesh_vs_sprite.png"
LOD_RATIO = 0.35
LOD_MIN_TRIANGLES = 8
HIDDEN_REACH = 3.0
LOD_MAX_FOLDED = 0.01
LOD_TARGET_STEP = 1.2
NIF_VERSION = (0x14020007, 11, 34)
CT_STATIC = 0x4000
SHADER_DEFAULT, SHADER_SKIN = 1, 14
ACTOR_FLAGS = ("sf_skinned", "sf_face_gen", "sf_hair", "sf_environment_mapping", "sf_eye_environment_mapping")
COMPARE_FRAMES = (0, 14)
COMPARE_ANGLES = (4, 6)


def copy_fields(dst, src, data):
    for attr in src._get_filtered_attribute_list(data):
        value = getattr(src, attr.name)
        if isinstance(value, NifFormat.NiObject) or value is None:
            continue
        if hasattr(value, "_names"):
            for bit in value._names:
                setattr(getattr(dst, attr.name), bit, getattr(value, bit))
        elif hasattr(value, "_get_filtered_attribute_list"):
            copy_fields(getattr(dst, attr.name), value, data)
        elif isinstance(value, (int, float, bytes, str)):
            setattr(dst, attr.name, value)


def fields(block, data):
    out = []
    for attr in block._get_filtered_attribute_list(data):
        value = getattr(block, attr.name)
        if isinstance(value, NifFormat.NiObject) or value is None:
            continue
        if hasattr(value, "_names"):
            out.append((attr.name, tuple(getattr(value, b) for b in value._names)))
        elif hasattr(value, "_get_filtered_attribute_list"):
            out.append((attr.name, tuple(fields(value, data))))
        elif isinstance(value, (int, float, bytes, str)):
            out.append((attr.name, value))
    return tuple(out)


def tangent_frames(verts, norms, uvs, tris):
    #fnv stores dP/dv in the tangents array and dP/du in the bitangents array
    e1, e2 = verts[tris[:, 1]] - verts[tris[:, 0]], verts[tris[:, 2]] - verts[tris[:, 0]]
    d1, d2 = uvs[tris[:, 1]] - uvs[tris[:, 0]], uvs[tris[:, 2]] - uvs[tris[:, 0]]
    det = d1[:, 0] * d2[:, 1] - d2[:, 0] * d1[:, 1]
    det = np.where(np.abs(det) < 1e-12, 1e-12, det)
    du = (e1 * d2[:, 1:2] - e2 * d1[:, 1:2]) / det[:, None]
    dv = (e2 * d1[:, 0:1] - e1 * d2[:, 0:1]) / det[:, None]
    acc_u, acc_v = np.zeros_like(verts), np.zeros_like(verts)
    for k in range(3):
        np.add.at(acc_u, tris[:, k], du)
        np.add.at(acc_v, tris[:, k], dv)

    def ortho(a):
        a = a - norms * (a * norms).sum(1, keepdims=True)
        return a / np.maximum(np.linalg.norm(a, axis=1, keepdims=True), 1e-9)
    return ortho(acc_v), ortho(acc_u)


class Part:
    def __init__(self, item):
        shape = item["shape"]
        d = shape.data
        self.item = item
        self.verts = np.array([(p.x, p.y, p.z) for p in d.vertices])
        self.norms = np.array([(p.x, p.y, p.z) for p in d.normals])
        self.uvs = np.array([(q.u, q.v) for q in d.uv_sets[0]])
        self.tris = np.array(d.get_triangles(), dtype=np.int64)
        if d.extra_vectors_flags & 16 and len(d.tangents) == d.num_vertices:
            self.tans = np.array([(p.x, p.y, p.z) for p in d.tangents])
            self.bitans = np.array([(p.x, p.y, p.z) for p in d.bitangents])
            self.generated_tangents = False
        else:
            self.tans, self.bitans = tangent_frames(self.verts, self.norms, self.uvs, self.tris)
            self.generated_tangents = True
        self.skin = None
        if shape.skin_instance:
            inst, sd = shape.skin_instance, shape.skin_instance.data
            bones = []
            for i, bone in enumerate(inst.bones):
                bd = sd.bone_list[i]
                bones.append((bone.name, bd.get_transform(), np.array([w.index for w in bd.vertex_weights], dtype=np.int64),
                              np.array([w.weight for w in bd.vertex_weights])))
            self.skin = (sd.get_transform(), bones)

    def matrices(self, bone_world, head):
        if self.skin is None:
            offset, attach = head
            return np.broadcast_to(self.item["local"] @ offset @ attach, (len(self.verts), 4, 4))
        offset, bones = self.skin
        m = np.zeros((len(self.verts), 4, 4))
        for name, bind, idx, weight in bones:
            m[idx] += weight[:, None, None] * crowd.matrix(bind * bone_world[name] * offset)
        return m @ self.item["local"]


def transform(verts, vectors, m):
    pos = np.einsum("vi,vij->vj", np.c_[verts, np.ones(len(verts))], m)[:, :3]
    out = []
    for vec in vectors:
        r = np.einsum("vi,vij->vj", vec, m[:, :3, :3])
        out.append(r / np.maximum(np.linalg.norm(r, axis=1, keepdims=True), 1e-9))
    return pos, out


class Group:
    def __init__(self, name, parts, spec):
        self.name, self.parts, self.spec = name, parts, spec
        base = np.cumsum([0] + [len(p.verts) for p in parts])
        self.verts = np.concatenate([p.verts for p in parts])
        self.norms = np.concatenate([p.norms for p in parts])
        self.tans = np.concatenate([p.tans for p in parts])
        self.bitans = np.concatenate([p.bitans for p in parts])
        self.uvs = np.concatenate([p.uvs for p in parts])
        self.tris = np.concatenate([p.tris + base[i] for i, p in enumerate(parts)])
        self.lod = None

    def matrices(self, bone_world, head):
        return np.concatenate([p.matrices(bone_world, head) for p in self.parts])

    def posed(self, bone_world, head):
        m = self.matrices(bone_world, head)
        pos, (n, t, b) = transform(self.verts, (self.norms, self.tans, self.bitans), m)
        return m, pos, n, t, b


def decimate(rest, norms, uvs, tris, target):
    import pymeshlab
    ms = pymeshlab.MeshSet()
    ms.add_mesh(pymeshlab.Mesh(vertex_matrix=rest, face_matrix=tris.astype(np.int32), v_tex_coords_matrix=uvs))
    ms.compute_texcoord_transfer_vertex_to_wedge()
    #collapsing onto an existing endpoint keeps thin layered shells (vests, hair) from sinking into the body
    ms.meshing_decimation_quadric_edge_collapse_with_texture(targetfacenum=int(target), preserveboundary=True,
                                                             planarquadric=True, optimalplacement=False,
                                                             preservenormal=True)
    mesh = ms.current_mesh()
    lv, lf, wedge = mesh.vertex_matrix(), mesh.face_matrix(), mesh.wedge_tex_coord_matrix()
    split, out_v, out_uv, out_t = {}, [], [], []
    for f, face in enumerate(lf):
        corners = []
        for c in range(3):
            key = (int(face[c]), round(float(wedge[f * 3 + c][0]), 5), round(float(wedge[f * 3 + c][1]), 5))
            if key not in split:
                split[key] = len(out_v)
                out_v.append(lv[face[c]])
                out_uv.append((key[1], key[2]))
            corners.append(split[key])
        out_t.append(corners)
    out_v, out_uv, out_t = np.array(out_v), np.array(out_uv), np.array(out_t, dtype=np.int64)
    #double shells share positions with opposite normals, the source vertex must match the lod face side and uv
    facing = np.zeros_like(out_v)
    face_n = np.cross(out_v[out_t[:, 1]] - out_v[out_t[:, 0]], out_v[out_t[:, 2]] - out_v[out_t[:, 0]])
    for k in range(3):
        np.add.at(facing, out_t[:, k], face_n)
    nearest = np.zeros(len(out_v), dtype=np.int64)
    for i, v in enumerate(out_v):
        d2 = ((rest - v) ** 2).sum(1)
        cand = np.where(d2 <= d2.min() + 1e-8)[0]
        score = -np.abs(uvs[cand] - out_uv[i]).sum(1) * 1e3 + norms[cand] @ facing[i] / (np.linalg.norm(facing[i]) or 1.0)
        nearest[i] = cand[int(score.argmax())]
    assert np.abs(rest[nearest] - out_v).max() < 1e-3, "lod vertex off the source surface"
    folded = int(((face_n * norms[nearest][out_t].sum(1)).sum(1) < 0).sum())
    return out_v, out_uv, out_t, nearest, folded


#the budget is a floor, a group whose collapse folds faces over gets more triangles until the folds stop
def decimate_unfolded(rest, norms, uvs, tris, target):
    while True:
        lv, luv, ltris, nearest, folded = decimate(rest, norms, uvs, tris, target)
        if folded <= LOD_MAX_FOLDED * len(ltris):
            return lv, luv, ltris, nearest, folded
        target = round(target * LOD_TARGET_STEP)
        if target >= len(tris):
            return rest, uvs, tris, np.arange(len(rest)), 0


def ray_hits(points, dirs, a, b, c, reach):
    hit = np.zeros(len(points), dtype=bool)
    e1, e2 = b - a, c - a
    for i in range(0, len(points), 128):
        p, d = points[i:i + 128, None, :], dirs[i:i + 128, None, :]
        h = np.cross(d, e2[None])
        det = (e1[None] * h).sum(2)
        ok = np.abs(det) > 1e-9
        inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
        sv = p - a[None]
        u = inv * (sv * h).sum(2)
        q = np.cross(sv, e1[None])
        v = inv * (d * q).sum(2)
        t = inv * (e2[None] * q).sum(2)
        hit[i:i + 128] = (ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (t > 1e-4) & (t < reach)).any(1)
    return hit


#a triangle is hidden when rays along its normal from its centroid and inset corners all hit another opaque group
def hidden_triangles(rest, norms, tris, occluders):
    if not len(occluders):
        return np.zeros(len(tris), dtype=bool)
    a, b, c = (np.concatenate([o[0][o[1][:, k]] for o in occluders]) for k in range(3))
    corners = rest[tris]
    centroid = corners.mean(1)
    dirs = norms[tris].sum(1)
    dirs /= np.maximum(np.linalg.norm(dirs, axis=1, keepdims=True), 1e-9)
    hidden = ray_hits(centroid, dirs, a, b, c, HIDDEN_REACH)
    for k in range(3):
        todo = np.where(hidden)[0]
        pts = 0.8 * corners[todo, k] + 0.2 * centroid[todo]
        hidden[todo] = ray_hits(pts, dirs[todo], a, b, c, HIDDEN_REACH)
    return hidden


class Variant:
    def __init__(self, archives, index):
        self.index = index
        self.figure = crowd.Figure(archives, crowd.VARIANTS[index])
        self.textures = {}
        self.flag_report = {}
        groups, order = {}, []
        for item in self.figure.shapes:
            spec = self.spec(item)
            key = spec["signature"]
            if key not in groups:
                groups[key] = []
                order.append(key)
            groups[key].append(Part(item))
        self.groups = []
        for n, key in enumerate(order):
            spec = self.spec(groups[key][0].item)
            label = spec["textures"][0].decode().rsplit("\\", 1)[-1].rsplit(".", 1)[0]
            self.groups.append(Group(f"V{index}_{n:02d}_{label}", groups[key], spec))

    def spec(self, item):
        shape = item["shape"]
        data = self.figure.nifs[[i for i, d in enumerate(self.figure.nifs) if shape in d.blocks][0]]
        material = self.figure.materials[item["material"]]
        kind = material["tint"]
        props, textures = [], None
        for prop in shape.get_properties():
            if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
                before = [n for n in prop.shader_flags._names if getattr(prop.shader_flags, n)]
                textures = [t for t in prop.texture_set.textures]
                if kind:
                    textures[0] = f"{TEXTURE_GAME}v{self.index}_{kind}.dds".encode()
                    self.textures[kind] = material
                shader_type = SHADER_DEFAULT if prop.shader_type == SHADER_SKIN else prop.shader_type
                cleared = [n for n in before if n not in ACTOR_FLAGS]
                self.flag_report.setdefault(shape_type(item, kind), {"before": before, "after": cleared,
                                                                     "shader_type": [int(prop.shader_type), shader_type]})
                props.append(("ppl", prop, data, shader_type, tuple(cleared), tuple(textures)))
            elif isinstance(prop, NifFormat.NiAlphaProperty):
                flags = (int(prop.flags) & 0xE1FE) | 0x1200
                props.append(("alpha", prop, data, flags, int(material["alpha_ref"])))
            elif isinstance(prop, (NifFormat.NiMaterialProperty, NifFormat.NiStencilProperty)):
                props.append(("copy", prop, data))
        order = {"ppl": 0, "copy": 1, "alpha": 2}
        props.sort(key=lambda p: (order[p[0]], type(p[1]).__name__))
        signature = tuple((p[0], type(p[1]).__name__, fields(p[1], p[2]) if p[0] == "copy" else p[3:]) for p in props)
        signature += (fields([p for p in props if p[0] == "ppl"][0][1], data),)
        return {"props": props, "signature": signature, "textures": textures,
                "alpha": any(p[0] == "alpha" for p in props)}


def shape_type(item, kind):
    path = item["path"].lower()
    if kind:
        return {"head": "skin head", "body": "skin body", "hands": "skin hands", "hair": "hair", "brow": "eyebrows"}[kind]
    if "\\eye" in path:
        return "eyes"
    if "headgear" in path:
        return "hat"
    return "outfit"


def build_props(spec):
    out = []
    for entry in spec["props"]:
        kind, src, data = entry[:3]
        block = type(src)()
        copy_fields(block, src, data)
        if kind == "ppl":
            shader_type, keep, textures = entry[3:]
            block.shader_type = shader_type
            for bit in block.shader_flags._names:
                setattr(block.shader_flags, bit, 1 if bit in keep else 0)
            tset = NifFormat.BSShaderTextureSet()
            tset.num_textures = len(textures)
            tset.textures.update_size()
            for i, t in enumerate(textures):
                tset.textures[i] = t
            block.texture_set = tset
        elif kind == "alpha":
            block.flags, block.threshold = entry[3], entry[4]
        out.append(block)
    return out


def set_vectors(array, values):
    for dst, (x, y, z) in zip(array, values):
        dst.x, dst.y, dst.z = float(x), float(y), float(z)


def write_nif(path, variant, geometry, archives):
    #a fresh pyffi header lacks the bethesda export block, a vanilla file supplies it
    data = archives.nif(variant.figure.paths["outfit"])
    assert (data.version, data.user_version, data.user_version_2) == NIF_VERSION
    root = NifFormat.NiNode()
    root.name = f"DrvCrowdSpectatorV{variant.index}".encode()
    root.flags = 14
    root.scale = 1.0
    poser.set_matrix(root.rotation, [[1, 0, 0], [0, 1, 0], [0, 0, 1]])
    root.num_children = len(variant.groups)
    root.children.update_size()
    for i, (group, (pos, n, t, b, uvs, tris)) in enumerate(zip(variant.groups, geometry)):
        shape = NifFormat.NiTriShape()
        shape.name = group.name.encode()
        shape.flags = 14
        shape.scale = 1.0
        poser.set_matrix(shape.rotation, [[1, 0, 0], [0, 1, 0], [0, 0, 1]])
        props = build_props(group.spec)
        shape.num_properties = len(props)
        shape.properties.update_size()
        for k, prop in enumerate(props):
            shape.properties[k] = prop
        d = NifFormat.NiTriShapeData()
        d.num_vertices = len(pos)
        d.has_vertices = True
        d.num_uv_sets = 1
        d.extra_vectors_flags = 16
        d.has_normals = True
        d.has_vertex_colors = False
        d.consistency_flags = CT_STATIC
        for arr in (d.vertices, d.normals, d.tangents, d.bitangents, d.uv_sets):
            arr.update_size()
        set_vectors(d.vertices, pos)
        set_vectors(d.normals, n)
        set_vectors(d.tangents, t)
        set_vectors(d.bitangents, b)
        for dst, (u, v) in zip(d.uv_sets[0], uvs):
            dst.u, dst.v = float(u), float(v)
        d.set_triangles([tuple(int(x) for x in tri) for tri in tris])
        d.num_match_groups = 0
        d.match_groups.update_size()
        d.update_center_radius()
        shape.data = d
        root.children[i] = shape
    data.roots = [root]
    with open(path, "wb") as stream:
        data.write(stream)


_WORK = {}


def pose_job(job):
    v, f = job
    w = _WORK
    variant, loop = w["variants"][v], w["loops"][v]
    archives = w["archives"]
    bone_world = crowd.pose_skeleton(archives.nif(crowd.SKELETON), w["seqs"][v], loop["start"] + loop["period"] * f / crowd.FRAMES)
    head = variant.figure.head_attach(bone_world)
    full, lod = [], []
    for g, group in enumerate(variant.groups):
        m, pos, n, t, b = group.posed(bone_world, head)
        full.append((pos, n, t, b, group.uvs, group.tris))
        _, luv, ltris, nearest = group.lod
        lod.append((pos[nearest], n[nearest], t[nearest], b[nearest], luv, ltris))
    write_nif(MESH_OUT / f"spectator_v{v}_{f}.nif", variant, full, archives)
    write_nif(MESH_OUT / f"spectator_v{v}_{f}_lod.nif", variant, lod, archives)
    return job


def loop_job(v):
    archives = crowd.Archives()
    seq, keys = crowd.load_clip(archives, crowd.VARIANTS[v]["clip"])
    return v, crowd.loop_window(archives, seq, keys)


def source_fourcc(archives, path):
    raw = [a for a in archives.textures if a.has_file(path)][0].extract(path)
    return raw[84:88]


def box_mips(img):
    levels = [img]
    while max(img.shape[:2]) > 1:
        h, w = img.shape[:2]
        nh, nw = max(1, h // 2), max(1, w // 2)
        img = img.reshape(nh, h // nh, nw, w // nw, img.shape[2]).mean(axis=(1, 3))
        levels.append(img)
    return levels


def write_textures(archives, variant):
    written = {}
    for kind, material in sorted(variant.textures.items()):
        fourcc = b"DXT1" if source_fourcc(archives, material["diffuse_path"]) == b"DXT1" else b"DXT5"
        path = TEXTURE_OUT / f"v{variant.index}_{kind}.dds"
        levels = [np.clip(np.rint(l * 255), 0, 255).astype(np.uint8) for l in box_mips(material["diffuse"].astype(np.float64))]
        sprites.write_dds(path, levels, fourcc)
        h, w = material["diffuse"].shape[:2]
        written[kind] = {"path": TEXTURE_GAME + path.name, "source": material["diffuse_path"], "size": [w, h],
                         "check": sprites.check_dds(path, w, h, fourcc)}
    return written


def load_back(path, archives, cache):
    data = NifFormat.Data()
    with open(path, "rb") as stream:
        data.read(stream)
    root = data.roots[0]
    shapes = [c for c in root.children]
    verts, norms, uvs, tris, mats, materials = [], [], [], [], [], []
    for shape in shapes:
        assert isinstance(shape, NifFormat.NiTriShape) and shape.skin_instance is None
        d = shape.data
        base = sum(len(x) for x in verts)
        verts.append(np.array([(p.x, p.y, p.z) for p in d.vertices]))
        norms.append(np.array([(p.x, p.y, p.z) for p in d.normals]))
        uvs.append(np.array([(q.u, q.v) for q in d.uv_sets[0]]))
        t = np.array(d.get_triangles(), dtype=np.int64)
        tris.append(t + base)
        mats.append(np.full(len(t), len(materials), dtype=np.int64))
        diffuse = spec = None
        alpha_ref, double = -1, False
        for prop in shape.properties:
            if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
                assert not (prop.shader_flags.sf_skinned or prop.shader_flags.sf_face_gen or prop.shader_flags.sf_hair)
                dpath = prop.texture_set.textures[0].decode().lower()
                npath = prop.texture_set.textures[1].decode().lower()
                if dpath not in cache:
                    local = ROOT / "mod" / dpath.replace("\\", "/")
                    cache[dpath] = (np.asarray(Image.open(local).convert("RGBA"), dtype=np.float32) / 255.0
                                    if local.exists() else archives.image(dpath))
                diffuse = cache[dpath]
                spec = archives.image(npath)[..., 3:]
            if isinstance(prop, NifFormat.NiAlphaProperty):
                assert int(prop.flags) & 0x200 and not int(prop.flags) & 1
                alpha_ref = int(prop.threshold)
            if isinstance(prop, NifFormat.NiStencilProperty):
                double = (int(prop.flags) >> 10) & 3 == 3
        materials.append({"diffuse": diffuse, "spec": spec, "alpha_ref": alpha_ref, "double_sided": double})
    mesh = {"verts": np.concatenate(verts), "norms": np.concatenate(norms), "uvs": np.concatenate(uvs),
            "tris": np.concatenate(tris), "material": np.concatenate(mats)}
    mesh["norms"] /= np.maximum(np.linalg.norm(mesh["norms"], axis=1, keepdims=True), 1e-9)
    signature = [(c.name, tuple((type(p).__name__, fields(p, data)) for p in c.properties),
                  c.data.num_vertices, c.data.num_triangles) for c in shapes]
    return mesh, materials, signature


def verify(archives, variants, layout):
    report, tiles, metrics = {}, [], []
    sprite_img = np.asarray(Image.open(crowd.TEXTURE_OUT).convert("RGBA"), dtype=np.float32) / 255.0
    scale, pivot = layout["world_units_per_px"], layout["pivot_px_from_bottom"]
    cache = {}
    for variant in variants:
        v = variant.index
        for suffix in ("", "_lod"):
            first = None
            for f in range(crowd.FRAMES):
                _, _, sig = load_back(MESH_OUT / f"spectator_v{v}_{f}{suffix}.nif", archives, cache)
                first = sig if first is None else first
                assert sig == first, (v, f, suffix)
        for f in COMPARE_FRAMES:
            row = []
            for a in COMPARE_ANGLES:
                y, x = crowd.cell_origin(v, f, a)
                sprite = sprite_img[y:y + crowd.CELL, x:x + crowd.CELL]
                cells = [sprite]
                for suffix in ("", "_lod"):
                    mesh, materials, _ = load_back(MESH_OUT / f"spectator_v{v}_{f}{suffix}.nif", archives, cache)
                    rgb, nrm, cov = sprites.render_cell(mesh, crowd.axes(a), scale, pivot, materials)
                    cells.append(np.dstack([rgb, cov]))
                    a_mask, b_mask = sprite[..., 3] > 0.5, cov > 0.5
                    both = a_mask & b_mask
                    metrics.append({"variant": v, "frame": f, "angle": a, "mesh": "full" if not suffix else "lod",
                                    "coverage_iou": round(float(both.sum() / max(1, (a_mask | b_mask).sum())), 4),
                                    "mean_abs_rgb_255": round(float(np.abs(sprite[..., :3][both] - rgb[both]).mean() * 255), 2)})
                row += cells
            tiles.append(row)
    backdrop = np.array([0.42, 0.44, 0.47])
    rows = []
    for row in tiles:
        rows.append(np.concatenate([np.clip(c[..., :3] * c[..., 3:] + backdrop * (1 - c[..., 3:]), 0, 1) for c in row], 1))
    sheet = (np.concatenate(rows, 0) * 255).astype(np.uint8)
    COMPARE_OUT.parent.mkdir(parents=True, exist_ok=True)
    Image.fromarray(sheet).resize((sheet.shape[1] * 2, sheet.shape[0] * 2), Image.NEAREST).save(COMPARE_OUT)
    report["compare_columns"] = "per angle in (4, 6): sprite, full mesh, lod mesh. rows: v0 f0, v0 f14, v1 f0, ..."
    report["metrics"] = metrics
    return report


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--jobs", type=int, default=os.cpu_count())
    args = parser.parse_args()
    began = time.time()
    archives = crowd.Archives()
    layout = json.loads(crowd.LAYOUT_OUT.read_text())
    variants = [Variant(archives, v) for v in range(len(crowd.VARIANTS))]
    with Pool(len(variants)) as pool:
        loops = dict(pool.map(loop_job, range(len(variants))))
    for v, loop in loops.items():
        stored = layout["loops"][v]
        assert abs(loop["start"] - stored["loop_start_seconds"]) < 1e-3 and abs(loop["period"] - stored["loop_period_seconds"]) < 1e-3
    MESH_OUT.mkdir(parents=True, exist_ok=True)
    rest_world = {b.name: b.get_transform(sk.roots[0]) for sk in [archives.nif(crowd.SKELETON)]
                  for b in sk.blocks if isinstance(b, NifFormat.NiNode)}
    textures, summary = {}, []
    for variant in variants:
        textures[variant.index] = write_textures(archives, variant)
        head = variant.figure.head_attach(rest_world)
        rests = [group.posed(rest_world, head) for group in variant.groups]
        for g, group in enumerate(variant.groups):
            _, rest, norms, _, _ = rests[g]
            occluders = [(rests[o][1], other.tris) for o, other in enumerate(variant.groups)
                         if o != g and not other.spec["alpha"]]
            hidden = hidden_triangles(rest, norms, group.tris, occluders)
            used = np.unique(group.tris[~hidden])
            remap = np.full(len(rest), -1, dtype=np.int64)
            remap[used] = np.arange(len(used))
            visible = remap[group.tris[~hidden]]
            target = max(LOD_MIN_TRIANGLES, round(len(group.tris) * LOD_RATIO))
            if not len(visible):
                #fully covered, the child slot stays with one zero-area triangle so every lod keeps the same shape order
                j = int(group.tris[0][0])
                lv, luv, ltris, used, nearest = rest[[j] * 3], group.uvs[[j] * 3], np.array([[0, 1, 2]]), np.array([j] * 3), np.arange(3)
            elif len(visible) <= target:
                lv, luv, ltris, nearest = rest[used], group.uvs[used], visible, np.arange(len(used))
            else:
                lv, luv, ltris, nearest, group.folded = decimate_unfolded(rest[used], norms[used], group.uvs[used], visible, target)
            group.lod = (lv, luv, ltris, used[nearest])
            group.hidden = int(hidden.sum())
            group.folded = getattr(group, "folded", 0)
        summary.append({"variant": variant.index, "shapes": len(variant.groups),
                        "groups": [{"name": g.name, "parts": [p.item["name"] for p in g.parts],
                                    "vertices": len(g.verts), "triangles": len(g.tris),
                                    "lod_vertices": len(g.lod[0]), "lod_triangles": len(g.lod[2]),
                                    "lod_hidden_triangles_dropped": g.hidden, "lod_folded_faces": g.folded,
                                    "generated_tangents": [p.item["name"] for p in g.parts if p.generated_tangents]}
                                   for g in variant.groups]})
    _WORK.update(variants=variants, loops=loops, archives=archives,
                 seqs={v: crowd.load_clip(archives, crowd.VARIANTS[v]["clip"])[0] for v in range(len(variants))})
    with Pool(args.jobs) as pool:
        list(pool.imap_unordered(pose_job, [(v, f) for v in range(len(variants)) for f in range(crowd.FRAMES)]))
    written = time.time()
    check = verify(archives, variants, layout)
    for s in summary:
        s["vertices"] = sum(g["vertices"] for g in s["groups"])
        s["triangles"] = sum(g["triangles"] for g in s["groups"])
        s["lod_vertices"] = sum(g["lod_vertices"] for g in s["groups"])
        s["lod_triangles"] = sum(g["lod_triangles"] for g in s["groups"])
    report = {"summary": summary, "textures": textures,
              "flags": {v.index: v.flag_report for v in variants}, "verify": check,
              "seconds": {"bake": round(written - began, 1), "total": round(time.time() - began, 1)}}
    print(json.dumps(report, indent=1, default=str))


if __name__ == "__main__":
    main()
