#!/usr/bin/env python3
#bakes a looping feral ghoul claw attack into rigid pose meshes laid out like the run set: python3 tools/bake_ghoul_attack.py
import argparse
import hashlib
import io
import json
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from pyffi.formats.nif import NifFormat

import bake_ghoul_impostors as poser
import bake_ghoul_sprites as sprites
import bake_spectator_sprites as crowd
from bsa_archive import BSAReader

ROOT = poser.ROOT
OUT = ROOT / "mod/meshes/drivables/horde"
PREVIEW = ROOT.parent / "_specs/DrivablesNVSE/horde_perf/ghoul_attack_preview.png"
CLIPS = [r"meshes\creatures\ghoul\h2hattackleft.kf", r"meshes\creatures\ghoul\h2hattackright.kf"]
CHAIN_KEYS = ("a:r", "a:l")
POSES = 32
BLEND = 0.2
LOD_FACES = 1500
ROOT_BONE, BODY_ROOT = b"Bip01", b"Bip01 NonAccum"
REFERENCE = "ghoul_run"


def load(archive, path):
    data = NifFormat.Data()
    data.read(io.BytesIO(archive.extract(path)))
    return data


def local_pose(seq, t):
    out = {}
    for cb in seq.controlled_blocks:
        if cb.interpolator is not None:
            out[cb.get_node_name()] = crowd.sample(cb.interpolator, t)
    return out


def blend(a, b, w):
    out = {}
    for name in set(a) | set(b):
        pa, pb = a.get(name), b.get(name)
        if pa is None or pb is None:
            out[name] = pa or pb
            continue
        tr = None if pa[0] is None or pb[0] is None else [p + (q - p) * w for p, q in zip(pa[0], pb[0])]
        ro = None if pa[1] is None or pb[1] is None else poser.slerp(list(pa[1]), list(pb[1]), w)
        sc = None if pa[2] is None or pb[2] is None else pa[2] + (pb[2] - pa[2]) * w
        out[name] = (tr or pa[0] or pb[0], ro or pa[1] or pb[1], sc if sc is not None else (pa[2] or pb[2]))
    return out


def smooth(x):
    x = min(max(x, 0.0), 1.0)
    return x * x * (3 - 2 * x)


#segment k plays clip k from its start to its chain key, each junction crossfades over BLEND seconds
def cycle(segments):
    lengths = [end - start for _, start, end in segments]
    period = sum(lengths) - BLEND * len(segments)
    starts = np.cumsum([0.0] + [l - BLEND for l in lengths[:-1]])

    def pose(tau):
        tau %= period
        for k, (seq, start, end) in enumerate(segments):
            local = tau - starts[k]
            if 0 <= local < lengths[k] - BLEND:
                here = local_pose(seq, start + local)
                if k == 0 and local < BLEND:
                    prev_seq, prev_start, _ = segments[-1]
                    prev = local_pose(prev_seq, prev_start + lengths[-1] - BLEND + local)
                    return blend(prev, here, smooth(local / BLEND))
                if k > 0 and local < BLEND:
                    prev_seq, prev_start, _ = segments[k - 1]
                    prev = local_pose(prev_seq, prev_start + lengths[k - 1] - BLEND + local)
                    return blend(prev, here, smooth(local / BLEND))
                return here
        seq, start, _ = segments[-1]
        return local_pose(seq, start + tau - starts[-1])
    return pose, period


def apply(skeleton, locals_, rest):
    nodes = {b.name: b for b in skeleton.blocks if isinstance(b, NifFormat.NiNode)}
    for name, (tr, ro, sc) in locals_.items():
        node = nodes.get(name)
        if node is None:
            continue
        if tr is not None:
            node.translation.x, node.translation.y, node.translation.z = tr
        if ro is not None:
            poser.set_matrix(node.rotation, poser.quat_to_matrix(*ro))
        if sc is not None:
            node.scale = sc
    #the engine drives bip01 as the accumulation root, identity with the run set's pinned rest xy
    root = nodes[ROOT_BONE]
    root.translation.x, root.translation.y, root.translation.z = rest[ROOT_BONE][0], rest[ROOT_BONE][1], 0.0
    poser.set_matrix(root.rotation, [[1, 0, 0], [0, 1, 0], [0, 0, 1]])
    root.scale = 1.0
    body = nodes[BODY_ROOT]
    body.translation.x, body.translation.y = rest[BODY_ROOT][0], rest[BODY_ROOT][1]
    return {b.name: b.get_transform(skeleton.roots[0]) for b in skeleton.blocks if isinstance(b, NifFormat.NiNode)}


def bone_world_at(archive, pose, tau):
    skeleton = load(archive, poser.SKELETON)
    rest = {b.name: (b.translation.x, b.translation.y, b.translation.z)
            for b in skeleton.blocks if isinstance(b, NifFormat.NiNode)}
    rest[BODY_ROOT] = (0.0, 0.0, 0.0)
    return apply(skeleton, pose(tau), rest)


def joints(bone_world, names):
    return np.array([[bone_world[n].m_41, bone_world[n].m_42, bone_world[n].m_43] for n in names])


def bake_full(archive, pose, period, report):
    worlds = []
    for i in range(POSES):
        tau = period * i / POSES
        bone_world = bone_world_at(archive, pose, tau)
        worlds.append(bone_world)
        model = load(archive, poser.MODEL)
        baked = {}
        for shape in model.roots[0].children:
            if isinstance(shape, NifFormat.NiTriShape) and shape.name in poser.KEEP and shape.skin_instance:
                verts, norms = poser.skin_with_skeleton(shape, bone_world)
                baked[shape.name] = ([(v.x, v.y, v.z) for v in verts], [(n.x, n.y, n.z) for n in norms] if norms else None)
        poser.strip_to_rigid(model, baked)
        model.roots[0].name = b"DrvHordeGhoul"
        path = OUT / f"ghoul_attack_{i}.nif"
        with open(path, "wb") as stream:
            model.write(stream)
        body = np.array(baked[b"FeralGhoul"][0])
        report["poses"].append({"file": path.name, "time": round(tau, 4),
                                "bounds": [round(x) for x in body.min(0)] + [round(x) for x in body.max(0)]})
    floor = min(p["bounds"][2] for p in report["poses"])
    report["floor_shift"] = -floor
    for pose_info in report["poses"]:
        path = OUT / pose_info["file"]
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
        pose_info["bounds"][2] -= floor
        pose_info["bounds"][5] -= floor
        pose_info["sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
    return worlds, floor


#same recipe as the run lod set: one bind decimation, each lod vertex follows its nearest original vertex
def bake_lod(archive, worlds, floor, report):
    model = load(archive, poser.MODEL)
    lod_verts, lod_uvs, lod_tris, nearest, owner = poser.decimate_bind(model, LOD_FACES)
    report["lod"] = {"vertices": len(lod_verts), "triangles": len(lod_tris), "poses": []}
    for i, bone_world in enumerate(worlds):
        model = load(archive, poser.MODEL)
        rows = {shape.name: poser.blended_transforms(shape, bone_world) for shape in model.roots[0].children
                if isinstance(shape, NifFormat.NiTriShape) and shape.name in poser.KEEP and shape.skin_instance}
        full = NifFormat.Data()
        with open(OUT / f"ghoul_attack_{i}.nif", "rb") as stream:
            full.read(stream)
        shape = [b for b in full.blocks if isinstance(b, NifFormat.NiTriShape)][0]
        d = shape.data
        normals = [(n.x, n.y, n.z) for n in d.normals]
        tangents = [(n.x, n.y, n.z) for n in d.tangents]
        bitangents = [(n.x, n.y, n.z) for n in d.bitangents]
        d.num_vertices = len(lod_verts)
        for arr in (d.vertices, d.normals, d.tangents, d.bitangents, d.uv_sets):
            arr.update_size()
        for k, v in enumerate(lod_verts):
            src, local = owner[nearest[k]]
            p = poser.apply_row(rows[src.name][local], v)
            d.vertices[k].x, d.vertices[k].y, d.vertices[k].z = p[0], p[1], p[2] - floor
            j = nearest[k]
            d.normals[k].x, d.normals[k].y, d.normals[k].z = normals[j]
            d.tangents[k].x, d.tangents[k].y, d.tangents[k].z = tangents[j]
            d.bitangents[k].x, d.bitangents[k].y, d.bitangents[k].z = bitangents[j]
            d.uv_sets[0][k].u, d.uv_sets[0][k].v = lod_uvs[k]
        d.set_triangles(lod_tris)
        d.update_center_radius()
        path = OUT / f"ghoul_attack_lod_{i}.nif"
        with open(path, "wb") as stream:
            full.write(stream)
        report["lod"]["poses"].append({"file": path.name, "sha256": hashlib.sha256(path.read_bytes()).hexdigest()})


def layout(path):
    data = NifFormat.Data()
    with open(path, "rb") as stream:
        data.read(stream)
    shapes = [b for b in data.blocks if isinstance(b, NifFormat.NiTriShape)]
    out = [type(b).__name__ for b in data.blocks]
    for s in shapes:
        d = s.data
        out.append((s.name, d.num_vertices, d.num_triangles, tuple(d.get_triangles()),
                    tuple((round(t.u, 5), round(t.v, 5)) for t in d.uv_sets[0]),
                    tuple(type(p).__name__ for p in s.get_properties())))
    verts = np.array([(v.x, v.y, v.z) for s in shapes for v in s.data.vertices])
    return out, verts, data


def verify(report):
    checks = {}
    for suffix in ("", "lod_"):
        ref, _, _ = layout(OUT / f"{REFERENCE}_{suffix}0.nif")
        for i in range(POSES):
            got, _, data = layout(OUT / f"ghoul_attack_{suffix}{i}.nif")
            assert got == ref, (suffix, i)
            assert not any(isinstance(b, NifFormat.NiSkinInstance) for b in data.blocks)
        checks["full" if not suffix else "lod"] = {"poses_matching_run_layout": POSES, "vertices": ref[-1][1],
                                                   "triangles": ref[-1][2]}
    report["layout_check"] = checks


#the merged pose mesh keeps the model's shape order, the eyes follow the body vertices
def facing(path, body=3767, eyes=172):
    _, verts, _ = layout(path)
    delta = verts[body:body + eyes].mean(0) - verts[:body].mean(0)
    return np.round(delta, 2).tolist()


def preview(report):
    tex = crowd.Archives().image(r"textures\creatures\ghoulferal\ghoulferal.dds")
    spec = np.zeros((1, 1, 1), np.float32)
    materials = [{"diffuse": tex, "spec": spec, "alpha_ref": 50, "double_sided": False}]
    rows = []
    for view in (4, 0):
        row = []
        for i in range(POSES):
            data = NifFormat.Data()
            with open(OUT / f"ghoul_attack_{i}.nif", "rb") as stream:
                data.read(stream)
            s = [b for b in data.blocks if isinstance(b, NifFormat.NiTriShape)][0]
            d = s.data
            mesh = {"verts": np.array([(v.x, v.y, v.z) for v in d.vertices]),
                    "norms": np.array([(n.x, n.y, n.z) for n in d.normals]),
                    "uvs": np.array([(t.u, t.v) for t in d.uv_sets[0]]),
                    "tris": np.array(d.get_triangles(), dtype=np.int64)}
            rgb, nrm, cov = sprites.render_cell(mesh, sprites.camera(view), 1.25, 6.0, materials)
            lit = rgb * np.clip(0.35 + 0.75 * (nrm[..., :3] @ np.array([-0.4, 0.6, 0.7])), 0, 1.5)[..., None]
            row.append(np.clip(lit * cov[..., None] + 0.42 * (1 - cov[..., None]), 0, 1))
        rows.append(np.concatenate(row[:16], 1))
        rows.append(np.concatenate(row[16:], 1))
    sheet = Image.fromarray((np.concatenate(rows, 0) * 255).astype(np.uint8))
    draw = ImageDraw.Draw(sheet)
    size = sprites.CELL_W
    for r, view in enumerate(("side (a4)", "side (a4)", "front (a0)", "front (a0)")):
        for c in range(16):
            draw.text((c * size + 3, r * size + 2), f"{(r % 2) * 16 + c}", fill=(255, 235, 120))
        draw.text((3, r * size + size - 12), view, fill=(230, 230, 230))
    PREVIEW.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(PREVIEW)


def main():
    argparse.ArgumentParser().parse_args()
    archive = BSAReader(str(poser.DATA / "Fallout - Meshes.bsa"))
    segments, clips = [], []
    for path, key in zip(CLIPS, CHAIN_KEYS):
        clip = load(archive, path)
        seq = [b for b in clip.blocks if isinstance(b, NifFormat.NiControllerSequence)][0]
        keys = {k.value.decode().strip().lower(): k.time for b in clip.blocks if isinstance(b, NifFormat.NiTextKeyExtraData)
                for k in b.text_keys}
        segments.append((seq, float(seq.start_time), float(keys[key])))
        clips.append({"clip": path, "seconds": round(float(seq.stop_time - seq.start_time), 4),
                      "segment": [round(float(seq.start_time), 4), round(float(keys[key]), 4)], "chain_key": key,
                      "hit": round(float(keys["hit"]), 4)})
    pose, period = cycle(segments)
    report = {"clips": clips, "blend_seconds": BLEND, "cycle_seconds": round(period, 4), "poses": []}
    OUT.mkdir(parents=True, exist_ok=True)
    worlds, floor = bake_full(archive, pose, period, report)
    bake_lod(archive, worlds, floor, report)
    verify(report)

    names = [b.name for b in load(archive, poser.SKELETON).blocks if isinstance(b, NifFormat.NiNode)]
    track = np.array([joints(w, names) for w in worlds])
    steps = np.linalg.norm(track - np.roll(track, 1, axis=0), axis=2).max(axis=1)
    report["max_joint_excursion_units"] = round(float(np.linalg.norm(track - track.mean(0), axis=2).max()), 2)
    report["max_step_units"] = round(float(steps.max()), 2)
    report["wrap_step_units"] = round(float(steps[0]), 2)
    fine = np.array([joints(bone_world_at(archive, pose, period * i / 256), names) for i in range(256)])
    fine_steps = np.linalg.norm(fine - np.roll(fine, 1, axis=0), axis=2).max(axis=1)
    report["fine_step_max_units_at_1_256"] = round(float(fine_steps.max()), 2)
    report["fine_step_at_wrap_units"] = round(float(fine_steps[0]), 2)

    report["facing_eyes_minus_body"] = {f"ghoul_attack_{i}": facing(OUT / f"ghoul_attack_{i}.nif") for i in (0, 8, 16, 24)}
    report["facing_eyes_minus_body"]["ghoul_run_0"] = facing(OUT / "ghoul_run_0.nif")
    report["facing_eyes_minus_body"]["ghoul_walk_0"] = facing(OUT / "ghoul_walk_0.nif")
    report["preview"] = str(PREVIEW)
    preview(report)
    (OUT / "attack_poses.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({k: v for k, v in report.items() if k not in ("poses",)}, indent=1, default=str)[:4000])


if __name__ == "__main__":
    main()
