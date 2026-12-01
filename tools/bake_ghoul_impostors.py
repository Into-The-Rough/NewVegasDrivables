#!/usr/bin/env python3
#bakes the feral ghoul run cycle into rigid pose meshes for the horde impostors: the
#skinned vanilla model is posed through pyffi at N phases of mtfastforward.kf and each
#phase is written as an unskinned nif sharing the vanilla textures.
#python3 tools/bake_ghoul_impostors.py --poses 8
import argparse
import hashlib
import json
import math
import struct
from pathlib import Path

from bsa_archive import BSAReader
from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
DATA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data")
MODEL = r"meshes\creatures\ghoul\feralghoul.nif"
SKELETON = r"meshes\creatures\ghoul\skeleton.nif"
CLIPS = {
    "run": r"meshes\creatures\ghoul\locomotion\mtfastforward.kf",
    "walk": r"meshes\creatures\ghoul\locomotion\mtforward.kf",
}
KEEP = (b"FeralGhoul", b"Eyes", b"Pants")
SF_SKINNED = 0x2
FLT_INVALID = -3.0e38


def quat_to_matrix(w, x, y, z):
    n = math.sqrt(w * w + x * x + y * y + z * z) or 1.0
    w, x, y, z = w / n, x / n, y / n, z / n
    #nif matrices rotate row vectors, the transpose of the column-vector form
    return [
        [1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)],
        [2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)],
        [2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)],
    ]


def slerp(a, b, t):
    dot = sum(p * q for p, q in zip(a, b))
    if dot < 0:
        b = [-v for v in b]
        dot = -dot
    if dot > 0.9995:
        out = [p + (q - p) * t for p, q in zip(a, b)]
    else:
        theta = math.acos(dot)
        sa, sb = math.sin((1 - t) * theta), math.sin(t * theta)
        out = [(p * sa + q * sb) / math.sin(theta) for p, q in zip(a, b)]
    n = math.sqrt(sum(v * v for v in out)) or 1.0
    return [v / n for v in out]


def keyed(keys, t, value):
    if not keys:
        return None
    if t <= keys[0].time:
        return value(keys[0])
    for i in range(1, len(keys)):
        if t <= keys[i].time:
            a, b = keys[i - 1], keys[i]
            f = (t - a.time) / (b.time - a.time) if b.time > a.time else 0.0
            return (value(a), value(b), f)
    return value(keys[-1])


def sample_keyed(keys, t, value, mix):
    hit = keyed(keys, t, value)
    if hit is None:
        return None
    if isinstance(hit, tuple) and len(hit) == 3 and isinstance(hit[2], float):
        return mix(hit[0], hit[1], hit[2])
    return hit


def sample_interpolator(ip, t):
    #returns (translation xyz or None, quaternion wxyz or None, scale or None)
    if isinstance(ip, NifFormat.NiBSplineCompTransformInterpolator):
        times = list(ip.get_times())
        trans = list(ip.get_translations())
        rots = list(ip.get_rotations())
        scales = list(ip.get_scales())
        if not times:
            return None, None, None
        span = times[-1] - times[0]
        u = (t - times[0]) / span * (len(times) - 1) if span > 0 else 0
        i = int(max(0, min(len(times) - 2, math.floor(u))))
        f = max(0.0, min(1.0, u - i))
        tr = [trans[i][k] + (trans[i + 1][k] - trans[i][k]) * f for k in range(3)] if len(trans) == len(times) else (trans[0] if trans else None)
        ro = slerp(list(rots[i]), list(rots[i + 1]), f) if len(rots) == len(times) else (list(rots[0]) if rots else None)
        sc = scales[i] + (scales[i + 1] - scales[i]) * f if len(scales) == len(times) else (scales[0] if scales else None)
        return tr, ro, sc
    if isinstance(ip, NifFormat.NiTransformInterpolator):
        tr = ro = sc = None
        if ip.translation.x > FLT_INVALID:
            tr = [ip.translation.x, ip.translation.y, ip.translation.z]
        if ip.rotation.w > FLT_INVALID:
            ro = [ip.rotation.w, ip.rotation.x, ip.rotation.y, ip.rotation.z]
        if ip.scale > FLT_INVALID:
            sc = ip.scale
        d = ip.data
        if d:
            v = sample_keyed(list(d.translations.keys), t, lambda k: [k.value.x, k.value.y, k.value.z],
                lambda a, b, f: [p + (q - p) * f for p, q in zip(a, b)])
            if v is not None:
                tr = v
            if d.rotation_type == 4:
                angles = []
                for axis in d.xyz_rotations:
                    a = sample_keyed(list(axis.keys), t, lambda k: k.value, lambda p, q, f: p + (q - p) * f)
                    angles.append(a if a is not None else 0.0)
                cx, cy, cz = [math.cos(a / 2) for a in angles]
                sx, sy, sz = [math.sin(a / 2) for a in angles]
                #xyz euler as successive rotations about x, y, z
                ro = [cx * cy * cz + sx * sy * sz, sx * cy * cz - cx * sy * sz,
                      cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz]
            else:
                q = sample_keyed(list(d.quaternion_keys), t, lambda k: [k.value.w, k.value.x, k.value.y, k.value.z], slerp)
                if q is not None:
                    ro = q
            s = sample_keyed(list(d.scales.keys), t, lambda k: k.value, lambda p, q, f: p + (q - p) * f)
            if s is not None:
                sc = s
        return tr, ro, sc
    return None, None, None


def set_matrix(m, rows):
    m.m_11, m.m_12, m.m_13 = rows[0]
    m.m_21, m.m_22, m.m_23 = rows[1]
    m.m_31, m.m_32, m.m_33 = rows[2]


def pose_model(model, clip, t, rest):
    seq = [b for b in clip.blocks if isinstance(b, NifFormat.NiControllerSequence)][0]
    nodes = {b.name: b for b in model.blocks if isinstance(b, NifFormat.NiNode)}
    applied = 0
    for cb in seq.controlled_blocks:
        name = cb.get_node_name() if hasattr(cb, "get_node_name") else cb.node_name
        node = nodes.get(name)
        if node is None or cb.interpolator is None:
            continue
        tr, ro, sc = sample_interpolator(cb.interpolator, t)
        if tr is not None:
            if name == b"Bip01":
                #the cycle carries the body forward on the root, the pose stays over the origin
                tr = [rest[name][0], rest[name][1], tr[2]]
            node.translation.x, node.translation.y, node.translation.z = tr
        if ro is not None:
            set_matrix(node.rotation, quat_to_matrix(*ro))
        if sc is not None:
            node.scale = sc
        applied += 1
    return applied


#the model file keeps its bones flat at bind pose, the parent chain only exists in the
#skeleton file, so bone matrices come from the posed skeleton and the skin is applied
#with the same formula pyffi uses
def skin_with_skeleton(shape, bone_world):
    skininst = shape.skin_instance
    skindata = skininst.data
    count = shape.data.num_vertices
    vertices = [NifFormat.Vector3() for _ in range(count)]
    normals = [NifFormat.Vector3() for _ in range(count)]
    skin_offset = skindata.get_transform()
    for i, bone_block in enumerate(skininst.bones):
        bonedata = skindata.bone_list[i]
        transform = bonedata.get_transform() * bone_world[bone_block.name] * skin_offset
        scale, rotation, translation = transform.get_scale_rotation_translation()
        for skinweight in bonedata.vertex_weights:
            index, weight = skinweight.index, skinweight.weight
            vertices[index] += weight * (shape.data.vertices[index] * transform)
            if shape.data.has_normals:
                normals[index] += weight * (shape.data.normals[index] * rotation)
    return vertices, normals if shape.data.has_normals else None


#the three kept shapes share textures, flags and layout, so they collapse into one draw
def merge_shapes(shapes):
    first = shapes[0]
    data = first.data
    offset = data.num_vertices
    verts = [(v.x, v.y, v.z) for v in data.vertices]
    norms = [(n.x, n.y, n.z) for n in data.normals]
    uvs = [(t.u, t.v) for t in data.uv_sets[0]]
    tangents = [(t.x, t.y, t.z) for t in data.tangents]
    bitangents = [(t.x, t.y, t.z) for t in data.bitangents]
    tris = [tuple(t) for t in data.get_triangles()]
    for shape in shapes[1:]:
        d = shape.data
        verts += [(v.x, v.y, v.z) for v in d.vertices]
        norms += [(n.x, n.y, n.z) for n in d.normals]
        uvs += [(t.u, t.v) for t in d.uv_sets[0]]
        tangents += [(t.x, t.y, t.z) for t in d.tangents]
        bitangents += [(t.x, t.y, t.z) for t in d.bitangents]
        tris += [(a + offset, b + offset, c + offset) for a, b, c in d.get_triangles()]
        offset += d.num_vertices
    data.num_vertices = len(verts)
    data.vertices.update_size()
    data.normals.update_size()
    data.tangents.update_size()
    data.bitangents.update_size()
    data.uv_sets.update_size()
    for i in range(len(verts)):
        data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = verts[i]
        data.normals[i].x, data.normals[i].y, data.normals[i].z = norms[i]
        data.uv_sets[0][i].u, data.uv_sets[0][i].v = uvs[i]
        data.tangents[i].x, data.tangents[i].y, data.tangents[i].z = tangents[i]
        data.bitangents[i].x, data.bitangents[i].y, data.bitangents[i].z = bitangents[i]
    data.set_triangles(tris)
    data.update_center_radius()
    return first


def strip_to_rigid(model, baked):
    root = model.roots[0]
    keep = []
    for shape in list(root.children):
        if not isinstance(shape, NifFormat.NiTriShape) or shape.name not in baked:
            continue
        verts, norms = baked[shape.name]
        data = shape.data
        for i, v in enumerate(verts):
            data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = v
        if norms is not None and data.has_normals:
            for i, n in enumerate(norms):
                data.normals[i].x, data.normals[i].y, data.normals[i].z = n
        data.update_center_radius()
        shape.skin_instance = None
        shape.translation.x = shape.translation.y = shape.translation.z = 0.0
        set_matrix(shape.rotation, [[1, 0, 0], [0, 1, 0], [0, 0, 1]])
        shape.scale = 1.0
        for prop in shape.get_properties():
            if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
                prop.shader_flags._value = int(prop.shader_flags) & ~SF_SKINNED if hasattr(prop.shader_flags, "_value") else prop.shader_flags
                try:
                    prop.shader_flags.sf_skinned = 0
                except AttributeError:
                    pass
        keep.append(shape)
    keep = [merge_shapes(keep)] if len(keep) > 1 else keep
    root.num_children = len(keep)
    root.children.update_size()
    for i, shape in enumerate(keep):
        root.children[i] = shape
    root.num_effects = 0
    root.effects.update_size()
    return keep


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--poses", type=int, default=32)
    parser.add_argument("--output", type=Path, default=ROOT / "mod/meshes/drivables/horde")
    args = parser.parse_args()
    archive = BSAReader(str(DATA / "Fallout - Meshes.bsa"))
    args.output.mkdir(parents=True, exist_ok=True)
    report = {"model": MODEL, "gaits": {}}
    for gait, clip_path in CLIPS.items():
        bake_gait(archive, args, gait, clip_path, report)
    (args.output / "poses.json").write_text(json.dumps(report, indent=2) + "\n")


def bake_gait(archive, args, gait, clip_path, full_report):
    clip = NifFormat.Data()
    clip.read(__import__("io").BytesIO(archive.extract(clip_path)))
    seq = [b for b in clip.blocks if isinstance(b, NifFormat.NiControllerSequence)][0]
    start, stop = seq.start_time, seq.stop_time
    report = {"clip": clip_path, "cycle": stop - start, "poses": []}
    full_report["gaits"][gait] = report
    for index in range(args.poses):
        t = start + (stop - start) * index / args.poses
        model = NifFormat.Data()
        model.read(__import__("io").BytesIO(archive.extract(MODEL)))
        skeleton = NifFormat.Data()
        skeleton.read(__import__("io").BytesIO(archive.extract(SKELETON)))
        rest = {b.name: (b.translation.x, b.translation.y, b.translation.z)
                for b in skeleton.blocks if isinstance(b, NifFormat.NiNode)}
        applied = pose_model(skeleton, clip, t, rest)
        skel_root = skeleton.roots[0]
        bone_world = {b.name: b.get_transform(skel_root)
                      for b in skeleton.blocks if isinstance(b, NifFormat.NiNode)}
        baked = {}
        for shape in model.roots[0].children:
            if isinstance(shape, NifFormat.NiTriShape) and shape.name in KEEP and shape.skin_instance:
                verts, norms = skin_with_skeleton(shape, bone_world)
                baked[shape.name] = ([(v.x, v.y, v.z) for v in verts], [(n.x, n.y, n.z) for n in norms] if norms else None)
        kept = strip_to_rigid(model, baked)
        #bone nodes are unreachable from the root once the shapes are rigid, so they are gone on write
        model.roots[0].name = b"DrvHordeGhoul"
        path = args.output / f"ghoul_{gait}_{index}.nif"
        with open(path, "wb") as stream:
            model.write(stream)
        xs = [v[0] for v in baked[b"FeralGhoul"][0]]
        ys = [v[1] for v in baked[b"FeralGhoul"][0]]
        zs = [v[2] for v in baked[b"FeralGhoul"][0]]
        report["poses"].append({"file": path.name, "time": round(t, 4), "controlled": applied,
            "shapes": [s.name.decode() for s in kept],
            "bounds": [round(min(xs)), round(min(ys)), round(min(zs)), round(max(xs)), round(max(ys)), round(max(zs))],
            "sha256": hashlib.sha256(path.read_bytes()).hexdigest()})
        print(path.name, "t=%.3f" % t, "blocks", applied, "bounds", report["poses"][-1]["bounds"])
    #the planted foot of the cycle defines the ground, every pose shifts by the same amount
    floor = min(pose["bounds"][2] for pose in report["poses"])
    report["floor_shift"] = -floor
    for pose in report["poses"]:
        path = args.output / pose["file"]
        model = NifFormat.Data()
        with open(path, "rb") as stream:
            model.read(stream)
        for shape in model.roots[0].children:
            if isinstance(shape, NifFormat.NiTriShape):
                for v in shape.data.vertices:
                    v.z -= floor
                shape.data.update_center_radius()
        with open(path, "wb") as stream:
            model.write(stream)
        pose["bounds"][2] -= floor
        pose["bounds"][5] -= floor
        pose["sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()




#lod: the bind mesh is decimated once with pymeshlab, each lod vertex inherits the blended
#bone transform of its nearest original vertex, and the posed normal and tangent frame of
#that vertex, so the lod follows every baked pose without its own skin
def blended_transforms(shape, bone_world):
    skininst = shape.skin_instance
    skindata = skininst.data
    count = shape.data.num_vertices
    rows = [[0.0] * 16 for _ in range(count)]
    skin_offset = skindata.get_transform()
    for i, bone_block in enumerate(skininst.bones):
        bonedata = skindata.bone_list[i]
        transform = bonedata.get_transform() * bone_world[bone_block.name] * skin_offset
        flat = [transform.m_11, transform.m_12, transform.m_13, transform.m_14,
                transform.m_21, transform.m_22, transform.m_23, transform.m_24,
                transform.m_31, transform.m_32, transform.m_33, transform.m_34,
                transform.m_41, transform.m_42, transform.m_43, transform.m_44]
        for skinweight in bonedata.vertex_weights:
            row = rows[skinweight.index]
            for k in range(16):
                row[k] += skinweight.weight * flat[k]
    return rows


def apply_row(row, v):
    x, y, z = v
    return (x * row[0] + y * row[4] + z * row[8] + row[12],
            x * row[1] + y * row[5] + z * row[9] + row[13],
            x * row[2] + y * row[6] + z * row[10] + row[14])


def decimate_bind(model, target_faces):
    import numpy as np
    import pymeshlab
    verts, uvs, tris, owner = [], [], [], []
    offset = 0
    for index, shape in enumerate(model.roots[0].children):
        if isinstance(shape, NifFormat.NiTriShape) and shape.name in KEEP and shape.skin_instance:
            d = shape.data
            verts += [(v.x, v.y, v.z) for v in d.vertices]
            uvs += [(t.u, t.v) for t in d.uv_sets[0]]
            tris += [(a + offset, b + offset, c + offset) for a, b, c in d.get_triangles()]
            owner += [(shape, j) for j in range(d.num_vertices)]
            offset += d.num_vertices
    ms = pymeshlab.MeshSet()
    ms.add_mesh(pymeshlab.Mesh(vertex_matrix=np.array(verts, dtype=np.float64),
                               face_matrix=np.array(tris, dtype=np.int32),
                               v_tex_coords_matrix=np.array(uvs, dtype=np.float64)))
    ms.compute_texcoord_transfer_vertex_to_wedge()
    ms.meshing_decimation_quadric_edge_collapse_with_texture(targetfacenum=target_faces,
        preserveboundary=True, planarquadric=True)
    mesh = ms.current_mesh()
    lod_verts = mesh.vertex_matrix()
    lod_faces = mesh.face_matrix()
    wedge = mesh.wedge_tex_coord_matrix()
    #wedge texcoords split shared vertices at seams, a nif needs one uv per vertex
    split = {}
    out_verts, out_uvs, out_tris = [], [], []
    for f, face in enumerate(lod_faces):
        corners = []
        for c in range(3):
            key = (int(face[c]), round(float(wedge[f * 3 + c][0]), 5), round(float(wedge[f * 3 + c][1]), 5))
            if key not in split:
                split[key] = len(out_verts)
                out_verts.append(tuple(float(v) for v in lod_verts[face[c]]))
                out_uvs.append((key[1], key[2]))
            corners.append(split[key])
        out_tris.append(tuple(corners))
    bind = np.array(verts)
    nearest = []
    for v in out_verts:
        d2 = ((bind - np.array(v)) ** 2).sum(axis=1)
        nearest.append(int(d2.argmin()))
    return out_verts, out_uvs, out_tris, nearest, owner


def bake_lod(archive, args, gait, clip_path, full_report, lod):
    lod_verts, lod_uvs, lod_tris, nearest, owner = lod
    clip = NifFormat.Data()
    clip.read(__import__("io").BytesIO(archive.extract(clip_path)))
    seq = [b for b in clip.blocks if isinstance(b, NifFormat.NiControllerSequence)][0]
    start, stop = seq.start_time, seq.stop_time
    report = full_report["gaits"][gait]
    report["lod"] = {"vertices": len(lod_verts), "triangles": len(lod_tris), "poses": []}
    for index in range(args.poses):
        t = start + (stop - start) * index / args.poses
        skeleton = NifFormat.Data()
        skeleton.read(__import__("io").BytesIO(archive.extract(SKELETON)))
        rest = {b.name: (b.translation.x, b.translation.y, b.translation.z)
                for b in skeleton.blocks if isinstance(b, NifFormat.NiNode)}
        pose_model(skeleton, clip, t, rest)
        skel_root = skeleton.roots[0]
        bone_world = {b.name: b.get_transform(skel_root) for b in skeleton.blocks if isinstance(b, NifFormat.NiNode)}
        model = NifFormat.Data()
        model.read(__import__("io").BytesIO(archive.extract(MODEL)))
        rows = {}
        for shape in model.roots[0].children:
            if isinstance(shape, NifFormat.NiTriShape) and shape.name in KEEP and shape.skin_instance:
                rows[shape.name] = blended_transforms(shape, bone_world)
        #the full pose of this frame supplies the posed normal and tangent frame per original vertex
        full = NifFormat.Data()
        with open(args.output / f"ghoul_{gait}_{index}.nif", "rb") as stream:
            full.read(stream)
        full_shape = [b for b in full.blocks if isinstance(b, NifFormat.NiTriShape)][0]
        fd = full_shape.data
        floor = report["floor_shift"]
        posed_normals = [(n.x, n.y, n.z) for n in fd.normals]
        posed_tangents = [(n.x, n.y, n.z) for n in fd.tangents]
        posed_bitangents = [(n.x, n.y, n.z) for n in fd.bitangents]
        d = full_shape.data
        d.num_vertices = len(lod_verts)
        d.vertices.update_size()
        d.normals.update_size()
        d.tangents.update_size()
        d.bitangents.update_size()
        d.uv_sets.update_size()
        for k, v in enumerate(lod_verts):
            shape, local = owner[nearest[k]]
            p = apply_row(rows[shape.name][local], v)
            d.vertices[k].x, d.vertices[k].y, d.vertices[k].z = p[0], p[1], p[2] + floor
            j = nearest[k]
            d.normals[k].x, d.normals[k].y, d.normals[k].z = posed_normals[j]
            d.tangents[k].x, d.tangents[k].y, d.tangents[k].z = posed_tangents[j]
            d.bitangents[k].x, d.bitangents[k].y, d.bitangents[k].z = posed_bitangents[j]
            d.uv_sets[0][k].u, d.uv_sets[0][k].v = lod_uvs[k]
        d.set_triangles(lod_tris)
        d.update_center_radius()
        path = args.output / f"ghoul_{gait}_lod_{index}.nif"
        with open(path, "wb") as stream:
            full.write(stream)
        report["lod"]["poses"].append({"file": path.name, "sha256": hashlib.sha256(path.read_bytes()).hexdigest()})
    print(f"{gait} lod: {len(lod_verts)} vertices {len(lod_tris)} triangles x {args.poses} poses")


def main_with_lod():
    parser = argparse.ArgumentParser()
    parser.add_argument("--poses", type=int, default=32)
    parser.add_argument("--lod-faces", type=int, default=1500)
    parser.add_argument("--output", type=Path, default=ROOT / "mod/meshes/drivables/horde")
    args = parser.parse_args()
    archive = BSAReader(str(DATA / "Fallout - Meshes.bsa"))
    args.output.mkdir(parents=True, exist_ok=True)
    report = {"model": MODEL, "gaits": {}}
    for gait, clip_path in CLIPS.items():
        bake_gait(archive, args, gait, clip_path, report)
    model = NifFormat.Data()
    model.read(__import__("io").BytesIO(archive.extract(MODEL)))
    lod = decimate_bind(model, args.lod_faces)
    for gait, clip_path in CLIPS.items():
        bake_lod(archive, args, gait, clip_path, report, lod)
    (args.output / "poses.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main_with_lod()
