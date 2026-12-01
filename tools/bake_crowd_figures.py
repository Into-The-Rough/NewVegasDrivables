#!/usr/bin/env python3
#bakes the twelve race spectators as skinned figures on a copy of the vanilla skeleton, plus one track
#library the plugin poses them from: python3 tools/bake_crowd_figures.py
#  meshes/drivables/crowd/figure_NN.nif     skeleton first (clone remaps skin bones only when bones clone first)
#  meshes/drivables/crowd/crowd_tracks.bin  bone names, sampled clips, per-figure role table
#  textures/drivables/crowd/fNN_<kind>.dds  the figure's tinted skin, head and hair
import argparse
import hashlib
import json
import struct
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

import bake_ghoul_impostors as poser
import bake_ghoul_sprites as sprites
import bake_spectator_meshes as meshes
import bake_spectator_sprites as crowd
import crowd_cast as cast
import crowd_figure_merge as merge

ROOT = crowd.ROOT
MESH_OUT = ROOT / "mod/meshes/drivables/crowd"
TEXTURE_OUT = ROOT / "mod/textures/drivables/crowd"
TEXTURE_GAME = "textures\\drivables\\crowd\\"
TRACKS_OUT = MESH_OUT / "crowd_tracks.bin"
REPORT_OUT = ROOT / "docs/crowd/figures_report.json"
FPS = 30
#the accumulation bones carry walk drift, a loop holds them where it starts so it can repeat in place
ROOT_BONES = (b"Bip01", b"Bip01 NonAccum")
ROLE_ORDER = ("idle", "cheer", "run", "duck", "sit", "rise", "sitdown")
NO_CLIP = 0xFFFF
#a loop may wrap where its end pose lands within SEAM_UNITS of its start, and plays as much of the clip as it can
SEAM_UNITS = 3.0
SEAM_GRID_FPS = 15
LOOP_MIN_SECONDS = 1.0


def rows(m44):
    return np.array(m44.as_list(), dtype=np.float64)


def set_local(node, m):
    #row-vector convention: rows 0-2 hold scale times rotation, row 3 the translation
    scale = float(np.linalg.norm(m[0, :3]))
    poser.set_matrix(node.rotation, (m[:3, :3] / scale).tolist())
    node.translation.x, node.translation.y, node.translation.z = (float(v) for v in m[3, :3])
    node.scale = scale


def copy_skeleton(source):
    #fresh nodes only: the source carries ragdoll collision and extra data the crowd must not have
    names = []

    def clone(src):
        node = NifFormat.NiNode()
        node.name = src.name
        node.flags = 14
        node.translation.x, node.translation.y, node.translation.z = src.translation.x, src.translation.y, src.translation.z
        poser.set_matrix(node.rotation, [[src.rotation.m_11, src.rotation.m_12, src.rotation.m_13],
                                         [src.rotation.m_21, src.rotation.m_22, src.rotation.m_23],
                                         [src.rotation.m_31, src.rotation.m_32, src.rotation.m_33]])
        node.scale = src.scale
        names.append(src.name)
        kids = [c for c in src.children if isinstance(c, NifFormat.NiNode)]
        node.num_children = len(kids)
        node.children.update_size()
        for i, c in enumerate(kids):
            node.children[i] = clone(c)
        return node

    tops = [c for c in source.roots[0].children if isinstance(c, NifFormat.NiNode) and c.name == b"Bip01"]
    assert len(tops) == 1, [c.name for c in source.roots[0].children]
    bip = clone(tops[0])
    #the engine renders an actor's Bip01 as identity, the clips carry turn and height on NonAccum
    bip.translation.x = bip.translation.y = bip.translation.z = 0.0
    poser.set_matrix(bip.rotation, [[1, 0, 0], [0, 1, 0], [0, 0, 1]])
    return bip, names


def find(node, name):
    if node.name == name:
        return node
    for c in node.children:
        if isinstance(c, NifFormat.NiNode):
            hit = find(c, name)
            if hit:
                return hit
    return None


def shader_props(figure, item, index, textures):
    material = figure.materials[item["material"]]
    source = next(d for d in figure.nifs if item["shape"] in d.blocks)
    kind = material["tint"]
    out = []
    for prop in item["shape"].get_properties():
        if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
            block = NifFormat.BSShaderPPLightingProperty()
            meshes.copy_fields(block, prop, source)
            #the shapes keep their skinning, facegen and hair tint are baked into the texture
            keep = {n for n in prop.shader_flags._names if getattr(prop.shader_flags, n)}
            keep -= {"sf_face_gen", "sf_hair", "sf_environment_mapping", "sf_eye_environment_mapping"}
            if item["rigid"]:
                keep.discard("sf_skinned")
            else:
                keep.add("sf_skinned")
            for bit in block.shader_flags._names:
                setattr(block.shader_flags, bit, 1 if bit in keep else 0)
            block.shader_type = meshes.SHADER_DEFAULT if prop.shader_type == meshes.SHADER_SKIN else prop.shader_type
            names = list(prop.texture_set.textures)
            if kind:
                names[0] = f"{TEXTURE_GAME}f{index:02d}_{kind}.dds".encode()
                textures[kind] = material
            tset = NifFormat.BSShaderTextureSet()
            tset.num_textures = len(names)
            tset.textures.update_size()
            for i, t in enumerate(names):
                tset.textures[i] = t
            block.texture_set = tset
            out.append(block)
        elif isinstance(prop, NifFormat.NiAlphaProperty):
            block = NifFormat.NiAlphaProperty()
            block.flags = (int(prop.flags) & 0xE1FE) | 0x1200
            block.threshold = int(material["alpha_ref"]) if material["alpha_ref"] >= 0 else int(prop.threshold)
            out.append(block)
        elif isinstance(prop, (NifFormat.NiMaterialProperty, NifFormat.NiStencilProperty)):
            block = type(prop)()
            meshes.copy_fields(block, prop, source)
            out.append(block)
    return out


def build_figure(archives, index, spec):
    figure = crowd.Figure(archives, dict(spec, clip=spec["cheer"]))
    skeleton = archives.nif(crowd.SKELETON)
    bip, bone_names = copy_skeleton(skeleton)
    root = NifFormat.NiNode()
    root.name = f"DrvCrowdFigure{index:02d}".encode()
    root.flags = 14
    root.scale = 1.0
    poser.set_matrix(root.rotation, [[1, 0, 0], [0, 1, 0], [0, 0, 1]])
    head = find(bip, crowd.HEAD_BONE)
    assert head is not None
    head_bind = figure.head_bind
    offset = np.eye(4)
    offset[3, :3] = head_bind[3, :3]
    to_head = offset @ np.linalg.inv(head_bind)
    skinned, rigid, textures, missing = [], [], {}, set()
    for item in figure.shapes:
        shape = item["shape"]
        props = shader_props(figure, item, index, textures)
        shape.num_properties = len(props)
        shape.properties.update_size()
        for k, p in enumerate(props):
            shape.properties[k] = p
        shape.num_extra_data_list = 0
        shape.extra_data_list.update_size()
        shape.controller = None
        shape.collision_object = None
        shape.flags = 14
        if item["rigid"]:
            set_local(shape, item["local"] @ to_head)
            rigid.append(shape)
            continue
        set_local(shape, item["local"])
        inst = shape.skin_instance
        for i, bone in enumerate(inst.bones):
            mine = find(bip, bone.name)
            if mine is None:
                missing.add(bone.name)
                continue
            inst.bones[i] = mine
        inst.skeleton_root = root
        skinned.append(shape)
    assert not missing, (index, missing)
    head.num_children += len(rigid)
    kids = list(head.children) + rigid
    head.children.update_size()
    for i, c in enumerate(kids):
        head.children[i] = c
    root.num_children = 1 + len(skinned)
    root.children.update_size()
    root.children[0] = bip
    for i, s in enumerate(skinned):
        root.children[1 + i] = s
    #every shape is a draw in every lighting pass, the pieces that share a material go out as one
    pieces, drawn, drift = merge.merge(root)
    data = archives.nif(spec["outfit"])
    assert (data.version, data.user_version, data.user_version_2) == meshes.NIF_VERSION
    data.roots = [root]
    path = MESH_OUT / f"figure_{index:02d}.nif"
    with open(path, "wb") as stream:
        data.write(stream)
    written = {}
    for kind, material in sorted(textures.items()):
        fourcc = b"DXT1" if meshes.source_fourcc(archives, material["diffuse_path"]) == b"DXT1" else b"DXT5"
        out = TEXTURE_OUT / f"f{index:02d}_{kind}.dds"
        levels = [np.clip(np.rint(l * 255), 0, 255).astype(np.uint8)
                  for l in meshes.box_mips(material["diffuse"].astype(np.float64))]
        sprites.write_dds(out, levels, fourcc)
        written[kind] = out.name
    return path, bone_names, {"skinned": len(skinned), "rigid": len(rigid), "pieces": pieces, "drawn": drawn,
                              "merge_drift": round(drift, 5), "textures": written}


def verify_figure(path, bone_names):
    data = NifFormat.Data()
    with open(path, "rb") as stream:
        data.read(stream)
    root = data.roots[0]
    assert isinstance(root.children[0], NifFormat.NiNode) and root.children[0].name == b"Bip01", "skeleton is not first"
    tree = set()

    def walk(node):
        tree.add(id(node))
        for c in getattr(node, "children", []):
            if c is not None:
                walk(c)
    walk(root)
    bones = 0
    for block in data.blocks:
        if isinstance(block, NifFormat.NiTriShape) and block.skin_instance:
            inst = block.skin_instance
            assert inst.skeleton_root is root
            for b in inst.bones:
                assert id(b) in tree and b.name in bone_names, (path, b.name)
                bones += 1
            assert inst.data.num_bones == inst.num_bones
    return bones


def long_window(archives, seq, keys):
    #the whole clip when it joins itself, else its longest stretch that does, else the closest join
    times = np.arange(seq.start_time, seq.stop_time + 1e-6, 1.0 / SEAM_GRID_FPS)
    track = crowd.joint_track(archives, seq, times)
    jump = lambda i, j: float(np.linalg.norm(track[i] - track[j], axis=1).max())
    last = len(times) - 1
    if jump(0, last) < SEAM_UNITS:
        return float(times[0]), float(times[last] - times[0])
    shortest = int(np.ceil(LOOP_MIN_SECONDS * SEAM_GRID_FPS))
    for span in range(last, shortest - 1, -1):
        for i in range(0, last - span + 1):
            if jump(i, i + span) < SEAM_UNITS:
                return float(times[i]), float(times[i + span] - times[i])
    window = crowd.loop_window(archives, seq, keys)
    return window["start"], window["period"]


def sample_clip(archives, path, role, rest, bone_index):
    #the spline cache is keyed by object id, a freed clip's ids come back on the next one
    crowd._SPLINES.clear()
    clip = archives.nif(path)
    seq = [b for b in clip.blocks if isinstance(b, NifFormat.NiControllerSequence)][0]
    keys = {k.value.decode().lower(): k.time for b in clip.blocks if isinstance(b, NifFormat.NiTextKeyExtraData)
            for k in b.text_keys}
    loop = role in cast.LOOP_ROLES
    if loop and role != "run":
        start, length = long_window(archives, seq, keys)
    else:
        start, length = seq.start_time, seq.stop_time - seq.start_time
    count = max(2, int(round(length * FPS)) + (0 if loop else 1))
    times = [start + length * f / (count if loop else count - 1) for f in range(count)]
    tracks = []
    for cb in seq.controlled_blocks:
        name = cb.get_node_name()
        if name not in bone_index or cb.interpolator is None:
            continue
        rest_t, rest_q = rest[name]
        frames = []
        for t in times:
            tr, ro, sc = crowd.sample(cb.interpolator, t)
            q = np.array(ro if ro is not None else rest_q, dtype=np.float64)
            q /= np.linalg.norm(q) or 1.0
            p = np.array(tr if tr is not None else rest_t, dtype=np.float64)
            frames.append((q, p))
        if loop and name in ROOT_BONES:
            x, y = frames[0][1][0], frames[0][1][1]
            frames = [(q, np.array([x, y, p[2]])) for q, p in frames]
        #neighbouring keys take the short way round, so interpolation never spins a joint
        for i in range(1, len(frames)):
            if np.dot(frames[i][0], frames[i - 1][0]) < 0:
                frames[i] = (-frames[i][0], frames[i][1])
        tracks.append((bone_index[name], frames))
    return {"path": path, "loop": loop, "fps": count / length if length > 0 else FPS, "frames": count, "tracks": tracks}


def quat_from_matrix(m):
    #pyffi rows are the transposed rotation, the same convention poser.quat_to_matrix produces
    r = np.array(m, dtype=np.float64).T
    w = np.sqrt(max(0.0, 1 + r[0, 0] + r[1, 1] + r[2, 2])) / 2
    x = np.sqrt(max(0.0, 1 + r[0, 0] - r[1, 1] - r[2, 2])) / 2
    y = np.sqrt(max(0.0, 1 - r[0, 0] + r[1, 1] - r[2, 2])) / 2
    z = np.sqrt(max(0.0, 1 - r[0, 0] - r[1, 1] + r[2, 2])) / 2
    x = np.copysign(x, r[2, 1] - r[1, 2])
    y = np.copysign(y, r[0, 2] - r[2, 0])
    z = np.copysign(z, r[1, 0] - r[0, 1])
    q = np.array([w, x, y, z])
    return q / np.linalg.norm(q)


def rest_pose(archives):
    skeleton = archives.nif(crowd.SKELETON)
    out = {}
    for b in skeleton.blocks:
        if isinstance(b, NifFormat.NiNode):
            r = b.rotation
            m = [[r.m_11, r.m_12, r.m_13], [r.m_21, r.m_22, r.m_23], [r.m_31, r.m_32, r.m_33]]
            out[b.name] = ((b.translation.x, b.translation.y, b.translation.z), quat_from_matrix(m))
    out[b"Bip01"] = ((0.0, 0.0, 0.0), np.array([1.0, 0.0, 0.0, 0.0]))
    return out


def write_tracks(bone_names, clips, roles):
    out = bytearray(b"DCT1")
    out += struct.pack("<I", len(bone_names))
    for n in bone_names:
        out += struct.pack("<B", len(n)) + n
    out += struct.pack("<I", len(clips))
    for c in clips:
        name = c["path"].rsplit("\\", 1)[-1].encode()
        out += struct.pack("<B", len(name)) + name
        out += struct.pack("<fIII", c["fps"], c["frames"], 1 if c["loop"] else 0, len(c["tracks"]))
        for bone, frames in c["tracks"]:
            out += struct.pack("<H", bone)
            for q, p in frames:
                out += struct.pack("<7f", *q, *p)
    out += struct.pack("<II", len(roles), len(ROLE_ORDER))
    for r in roles:
        out += struct.pack(f"<{len(ROLE_ORDER)}H", *r)
    TRACKS_OUT.write_bytes(bytes(out))
    return hashlib.sha256(bytes(out)).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--figures", type=int, nargs="*")
    args = parser.parse_args()
    MESH_OUT.mkdir(parents=True, exist_ok=True)
    TEXTURE_OUT.mkdir(parents=True, exist_ok=True)
    REPORT_OUT.parent.mkdir(parents=True, exist_ok=True)
    archives = crowd.Archives()
    report = {"figures": {}, "clips": {}}
    names = None
    for index, spec in enumerate(cast.FIGURES):
        if args.figures and index not in args.figures:
            continue
        path, bone_names, info = build_figure(crowd.Archives(), index, spec)
        assert names is None or names == bone_names
        names = bone_names
        info["skin_bones"] = verify_figure(path, set(bone_names))
        info["bytes"] = path.stat().st_size
        report["figures"][path.name] = info
        print(path.name, info, flush=True)
    if names is None:
        names = copy_skeleton(archives.nif(crowd.SKELETON))[1]
    bone_index = {n: i for i, n in enumerate(names)}
    rest = rest_pose(archives)
    clip_index, clips, roles = {}, [], []
    for spec in cast.FIGURES:
        row = []
        for role in ROLE_ORDER:
            path = cast.roles(spec).get(role)
            if path is None:
                row.append(NO_CLIP)
                continue
            key = (path.lower(), role in cast.LOOP_ROLES)
            if key not in clip_index:
                clip_index[key] = len(clips)
                clips.append(sample_clip(archives, path, role, rest, bone_index))
                c = clips[-1]
                report["clips"][path.rsplit("\\", 1)[-1]] = {"role": role, "loop": c["loop"], "frames": c["frames"],
                                                             "fps": round(c["fps"], 3), "bones": len(c["tracks"])}
                print("clip", path.rsplit("\\", 1)[-1], role, c["frames"], len(c["tracks"]), flush=True)
            row.append(clip_index[key])
        roles.append(row)
    report["tracks_sha256"] = write_tracks(names, clips, roles)
    report["tracks_bytes"] = TRACKS_OUT.stat().st_size
    report["bones"] = len(names)
    REPORT_OUT.write_text(json.dumps(report, indent=1) + "\n")
    print(json.dumps({k: v for k, v in report.items() if k != "clips"}, indent=1))


if __name__ == "__main__":
    main()
