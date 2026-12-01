#!/usr/bin/env python3
#bakes cheering race spectators into a front-half sprite atlas: python3 tools/bake_spectator_sprites.py
import argparse
import io
import json
import math
import os
import time
from multiprocessing import Pool
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from pyffi.formats.nif import NifFormat
from scipy.interpolate import BSpline

import bake_ghoul_impostors as poser
import bake_ghoul_sprites as sprites
from bsa_archive import BSAReader

ROOT = poser.ROOT
DATA = poser.DATA
FRAMES = 28
ANGLES = 9
FRONT_ANGLE = 4
CELL = 128
ATLAS = 4096
COLUMNS = ATLAS // CELL
GUTTER = 4
MARGIN = 1.0
UNITS_PER_PX_STEP = 0.01
LOOP_MIN_S, LOOP_MAX_S = 1.0, 3.0
LOOP_GRID_FPS = 30
SKELETON = r"meshes\characters\_male\skeleton.nif"
IDLES = "meshes\\characters\\_male\\idleanims\\"
TEXTURE_OUT = ROOT / "mod/textures/drivables/crowd/spectator_sprites.dds"
NORMAL_OUT = ROOT / "mod/textures/drivables/crowd/spectator_sprites_n.dds"
LAYOUT_OUT = ROOT / "tools/spectator_sprites_layout.json"
PREVIEW_OUT = ROOT.parent / "_specs/DrivablesNVSE/race_crowd/spectator_sprites_preview.png"
HEAD_BONE = b"Bip01 Head"
LOOP_BONES = (b"Bip01 L Hand", b"Bip01 R Hand", b"Bip01 L Forearm", b"Bip01 R Forearm", b"Bip01 Head",
              b"Bip01 Spine2", b"Bip01 L Foot", b"Bip01 R Foot", b"Bip01 Pelvis")
FLT_INVALID = poser.FLT_INVALID

VARIANTS = [
    {"sex": "male", "clip": "cheeringbotharmsup.kf", "npc": "0002a7e5",
     "outfit": r"meshes\armor\ncr_civillian\ncr_civ_01_m.nif",
     "hair": r"meshes\characters\hair\hairafricanamericanbase.nif", "hair_colour": (28, 24, 22),
     "hat": None},
    {"sex": "male", "clip": "cheeringclapping.kf", "npc": "00099d05",
     "outfit": r"meshes\armor\wastelandsettler02\m\outfit.nif",
     "hair": r"meshes\characters\hair\hairbase.nif", "hair_colour": (150, 110, 60),
     "hat": r"meshes\armor\headgear\cowboyhat\cowboyhat.nif"},
    {"sex": "female", "clip": "cheeringonearmup.kf", "npc": "0015f92c",
     "outfit": r"meshes\armor\1950stylecasual01\f\outfit.nif",
     "hair": r"meshes\characters\hair\hairwastelandf.nif", "hair_colour": (95, 45, 25),
     "hat": None},
    {"sex": "male", "clip": "bdayclapcheera.kf", "npc": "0014e83c",
     "outfit": r"meshes\armor\ncr_civillian\ncr_civ_02_m.nif",
     "hair": r"meshes\characters\hair\hairmessy01.nif", "hair_colour": (60, 40, 25),
     "hat": r"meshes\armor\headgear\ncr_civillian\ncr_civ_h1.nif"},
]
BODY_PARTS = {
    "male": {"head": r"meshes\characters\head\headhuman.nif",
             "eyes": (r"meshes\characters\head\eyelefthuman.nif", r"meshes\characters\head\eyerighthuman.nif"),
             "brow": r"meshes\characters\hair\eyebrowm.nif",
             "hands": (r"meshes\characters\_male\lefthand.nif", r"meshes\characters\_male\righthand.nif")},
    "female": {"head": r"meshes\characters\head\headfemale.nif",
               "eyes": (r"meshes\characters\head\eyelefthumanfemale.nif", r"meshes\characters\head\eyerighthumanfemale.nif"),
               "brow": r"meshes\characters\hair\eyebrowf.nif",
               "hands": (r"meshes\characters\_male\femalelefthand.nif", r"meshes\characters\_male\femalerighthand.nif")},
}
SKIN_TEXTURES = ("upperbodymale.dds", "upperbodyfemale.dds", "handmale.dds", "handfemale.dds")
HEAD_TEXTURE = "headhuman.dds"
FACEMODS = "textures\\characters\\facemods\\falloutnv.esm\\"
BODYMODS = "textures\\characters\\bodymods\\falloutnv.esm\\"

assert (sprites.CELL_W, sprites.CELL_H, sprites.GUTTER, sprites.ATLAS) == (CELL, CELL, GUTTER, ATLAS)
assert len(VARIANTS) * FRAMES * ANGLES <= COLUMNS * (ATLAS // CELL)


class Archives:
    def __init__(self):
        self.meshes = BSAReader(str(DATA / "Fallout - Meshes.bsa"))
        self.textures = [BSAReader(str(DATA / n)) for n in ("Fallout - Textures.bsa", "Fallout - Textures2.bsa")]
        self.cache = {}

    def nif(self, path):
        data = NifFormat.Data()
        data.read(io.BytesIO(self.meshes.extract(path)))
        return data

    def image(self, path):
        key = path.lower()
        if key not in self.cache:
            found = [a for a in self.textures if a.has_file(key)]
            if not found:
                raise FileNotFoundError(path)
            image = Image.open(io.BytesIO(found[0].extract(key))).convert("RGBA")
            self.cache[key] = np.asarray(image, dtype=np.float32) / 255.0
        return self.cache[key]


def matrix(m44):
    return np.array(m44.as_list(), dtype=np.float64)


#gamebryo splines are clamped uniform cubics over num_control_points - 3 spans
_SPLINES = {}


def spline_channel(ip, name, points):
    key = (id(ip), name)
    if key not in _SPLINES:
        cps = np.array([list(p) if hasattr(p, "__len__") else [p] for p in points], dtype=np.float64)
        if len(cps) < 4:
            _SPLINES[key] = None
        else:
            n = len(cps)
            knots = np.concatenate([[0.0] * 3, np.arange(n - 2, dtype=np.float64), [n - 3.0] * 3])
            _SPLINES[key] = (BSpline(knots, cps, 3), n)
    return _SPLINES[key]


def sample_bspline(ip, t):
    span = ip.stop_time - ip.start_time
    out = []
    for name, points, static, valid in (
            ("t", ip.get_translations, lambda: [ip.translation.x, ip.translation.y, ip.translation.z], ip.translation.x > FLT_INVALID),
            ("r", ip.get_rotations, lambda: [ip.rotation.w, ip.rotation.x, ip.rotation.y, ip.rotation.z], ip.rotation.w > FLT_INVALID),
            ("s", ip.get_scales, lambda: ip.scale, ip.scale > FLT_INVALID)):
        curve = spline_channel(ip, name, list(points()))
        if curve is None:
            out.append(static() if valid else None)
            continue
        spline, n = curve
        u = min(max((t - ip.start_time) / span, 0.0), 1.0) * (n - 3) if span > 0 else 0.0
        value = spline(u)
        out.append(float(value[0]) if name == "s" else list(value))
    if out[1] is not None:
        q = np.array(out[1])
        out[1] = list(q / (np.linalg.norm(q) or 1.0))
    return out


def sample(ip, t):
    if isinstance(ip, NifFormat.NiBSplineCompTransformInterpolator):
        return sample_bspline(ip, t)
    return poser.sample_interpolator(ip, t)


def pose_skeleton(skeleton, seq, t):
    nodes = {b.name: b for b in skeleton.blocks if isinstance(b, NifFormat.NiNode)}
    #the engine renders an actor's Bip01 as identity, only a clip's own Bip01 keys move it
    bip = nodes[b"Bip01"]
    bip.translation.x = bip.translation.y = bip.translation.z = 0.0
    poser.set_matrix(bip.rotation, [[1, 0, 0], [0, 1, 0], [0, 0, 1]])
    for cb in seq.controlled_blocks:
        node = nodes.get(cb.get_node_name())
        if node is None or cb.interpolator is None:
            continue
        tr, ro, sc = sample(cb.interpolator, t)
        if tr is not None:
            node.translation.x, node.translation.y, node.translation.z = tr
        if ro is not None:
            poser.set_matrix(node.rotation, poser.quat_to_matrix(*ro))
        if sc is not None:
            node.scale = sc
    root = skeleton.roots[0]
    return {name: node.get_transform(root) for name, node in nodes.items()}


def load_clip(archives, name):
    clip = archives.nif(IDLES + name)
    seq = [b for b in clip.blocks if isinstance(b, NifFormat.NiControllerSequence)][0]
    keys = {k.value.decode().lower(): k.time for b in clip.blocks if isinstance(b, NifFormat.NiTextKeyExtraData)
            for k in b.text_keys}
    return seq, keys


def joint_track(archives, seq, times):
    skeleton = archives.nif(SKELETON)
    track = []
    for t in times:
        world = pose_skeleton(skeleton, seq, t)
        track.append([[world[b].m_41, world[b].m_42, world[b].m_43] for b in LOOP_BONES])
    return np.array(track)


#the loop window with the smallest pose jump between its ends, inside the authored loop region when there is one
def loop_window(archives, seq, keys):
    lo = keys.get("startloop", seq.start_time)
    hi = keys.get("endloop", seq.stop_time)
    times = np.arange(lo, hi + 1e-6, 1.0 / LOOP_GRID_FPS)
    track = joint_track(archives, seq, times)
    best = None
    for i in range(len(times)):
        for j in range(i + 1, len(times)):
            period = times[j] - times[i]
            if period < LOOP_MIN_S or period > LOOP_MAX_S + 1e-6:
                continue
            jump = float(np.linalg.norm(track[i] - track[j], axis=1).max())
            if best is None or jump < best[0] - 1e-6 or (abs(jump - best[0]) <= 1e-6 and period > best[2]):
                best = (jump, float(times[i]), float(period))
    motion = float(np.linalg.norm(track - track.mean(axis=0), axis=2).max())
    return {"region": [float(lo), float(hi)], "start": best[1], "period": best[2], "end_jump_units": best[0],
            "max_joint_excursion_units": motion}


def material_key(shape):
    diffuse = normal = ""
    alpha_ref, double = -1, False
    hair = False
    for prop in shape.get_properties():
        if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
            diffuse = prop.texture_set.textures[0].decode().lower()
            normal = prop.texture_set.textures[1].decode().lower()
            hair = bool(prop.shader_flags.sf_hair)
        if isinstance(prop, NifFormat.NiAlphaProperty):
            flags = int(prop.flags)
            if flags & 0x200:
                assert (flags >> 10) & 7 == sprites.ALPHA_GREATER, flags
                alpha_ref = int(prop.threshold)
            elif flags & 0x1:
                alpha_ref = 127
        if isinstance(prop, NifFormat.NiStencilProperty):
            double = (int(prop.flags) >> 10) & 3 == 3
    return diffuse, normal, alpha_ref, double, hair


def shown(shape, diffuse, hat):
    name = shape.name.decode().lower()
    if not diffuse or "meatcap" in diffuse or name.startswith("pipboyon"):
        return False
    if name in ("hat", "nohat"):
        return name == ("hat" if hat else "nohat")
    return True


class Figure:
    def __init__(self, archives, variant):
        parts = BODY_PARTS[variant["sex"]]
        self.variant = variant
        self.shapes = []
        self.nifs = []
        self.materials = []
        self.material_index = {}
        self.paths = {"outfit": variant["outfit"], "head": parts["head"], "hands": list(parts["hands"]),
                      "eyes": list(parts["eyes"]), "brow": parts["brow"], "hair": variant["hair"], "hat": variant["hat"]}
        self.archives = archives
        skeleton = archives.nif(SKELETON)
        self.head_bind = matrix([b for b in skeleton.blocks if isinstance(b, NifFormat.NiNode) and b.name == HEAD_BONE][0]
                                .get_transform(skeleton.roots[0]))
        hat = variant["hat"] is not None
        for path in [variant["outfit"], parts["head"], *parts["hands"]]:
            self.add(archives.nif(path), path, hat, rigid=False)
        for path in [*parts["eyes"], parts["brow"], variant["hair"]] + ([variant["hat"]] if hat else []):
            self.add(archives.nif(path), path, hat, rigid=True)

    def add(self, data, path, hat, rigid):
        #skin bones are weak pointers in pyffi, the file object has to outlive its shapes
        self.nifs.append(data)
        root = data.roots[0]
        for shape in data.blocks:
            if not isinstance(shape, (NifFormat.NiTriShape, NifFormat.NiTriStrips)):
                continue
            key = material_key(shape)
            if not shown(shape, key[0], hat):
                continue
            assert rigid == (shape.skin_instance is None), (path, shape.name)
            if key not in self.material_index:
                self.material_index[key] = len(self.materials)
                self.materials.append(self.build_material(key))
            #facegen head parts (an egm beside the nif) are authored in head space, their file transforms cancel or compensate
            if rigid and self.archives.meshes.has_file(path[:-4] + ".egm"):
                local = np.eye(4)
            else:
                local = matrix(shape.get_transform(root)) @ matrix(root.get_transform())
            assert rigid or np.allclose(matrix(root.get_transform()), np.eye(4)), (path, "skinned file with a root transform")
            self.shapes.append({"shape": shape, "rigid": rigid, "local": local, "material": self.material_index[key],
                                "path": path, "name": shape.name.decode()})

    def build_material(self, key):
        diffuse_path, normal_path, alpha_ref, double, hair = key
        diffuse = self.archives.image(diffuse_path).copy()
        leaf = diffuse_path.rsplit("\\", 1)[-1]
        npc, variant = self.variant["npc"], self.variant
        kind = None
        if leaf in SKIN_TEXTURES:
            kind = "hands" if leaf.startswith("hand") else "body"
            tint = self.archives.image(f"{BODYMODS}{npc}modbody{variant['sex']}.dds")[..., :3].reshape(-1, 3).mean(axis=0)
            diffuse[..., :3] = np.clip(diffuse[..., :3] * 2.0 * tint, 0, 1)
        elif leaf == HEAD_TEXTURE:
            kind = "head"
            mod = Image.fromarray((self.archives.image(f"{FACEMODS}{npc}_0.dds") * 255).astype(np.uint8))
            mod = np.asarray(mod.resize(diffuse.shape[1::-1], Image.BILINEAR), dtype=np.float32) / 255.0
            diffuse[..., :3] = np.clip(diffuse[..., :3] * 2.0 * mod[..., :3], 0, 1)
        elif hair:
            kind = "brow" if leaf == "eyebrow.dds" else "hair"
            diffuse[..., :3] = np.clip(diffuse[..., :3] * 2.0 * np.array(variant["hair_colour"]) / 255.0, 0, 1)
        try:
            spec = self.archives.image(normal_path)[..., 3:] if normal_path else np.zeros((1, 1, 1), np.float32)
        except FileNotFoundError:
            spec = np.zeros((1, 1, 1), np.float32)
        return {"diffuse": diffuse, "spec": spec, "alpha_ref": alpha_ref, "double_sided": double,
                "diffuse_path": diffuse_path, "normal_path": normal_path, "tint": kind}

    def head_attach(self, bone_world):
        head = matrix(bone_world[HEAD_BONE])
        attach = np.linalg.inv(self.head_bind) @ head
        offset = np.eye(4)
        offset[3, :3] = self.head_bind[3, :3]
        return offset, attach

    def mesh(self, bone_world):
        offset, attach = self.head_attach(bone_world)
        verts, norms, uvs, tris, mats, spans = [], [], [], [], [], {}
        for item in self.shapes:
            shape = item["shape"]
            data = shape.data
            if item["rigid"]:
                m = item["local"] @ offset @ attach
                v = np.array([(p.x, p.y, p.z, 1.0) for p in data.vertices]) @ m
                v = v[:, :3]
                n = np.array([(p.x, p.y, p.z) for p in data.normals]) @ m[:3, :3]
            else:
                #skinning lands in the shape's own space, its node transform places it on the skeleton
                sv, sn = poser.skin_with_skeleton(shape, bone_world)
                local = item["local"]
                v = np.array([(p.x, p.y, p.z, 1.0) for p in sv]) @ local
                v = v[:, :3]
                n = np.array([(p.x, p.y, p.z) for p in sn]) @ local[:3, :3]
            base = sum(len(x) for x in verts)
            spans.setdefault(item["path"], []).append((base, base + len(v)))
            verts.append(v)
            norms.append(n)
            uvs.append(np.array([(q.u, q.v) for q in data.uv_sets[0]]))
            t = np.array(data.get_triangles(), dtype=np.int64) + base
            tris.append(t)
            mats.append(np.full(len(t), item["material"], dtype=np.int64))
        norms = np.concatenate(norms)
        norms /= np.maximum(np.linalg.norm(norms, axis=1, keepdims=True), 1e-9)
        return {"verts": np.concatenate(verts), "norms": norms, "uvs": np.concatenate(uvs),
                "tris": np.concatenate(tris), "material": np.concatenate(mats), "spans": spans}


def cell_origin(variant, frame, angle):
    index = (variant * FRAMES + frame) * ANGLES + angle
    return (index // COLUMNS) * CELL, (index % COLUMNS) * CELL


def axes(angle):
    return sprites.camera(angle - FRONT_ANGLE)


def angle_check(figure, mesh):
    eyes = np.concatenate([mesh["verts"][a:b] for p in figure.paths["eyes"] for a, b in mesh["spans"][p]])
    body = np.concatenate([mesh["verts"][a:b] for a, b in mesh["spans"][figure.paths["outfit"]]])
    delta = eyes.mean(axis=0) - body.mean(axis=0)
    delta[2] = 0.0
    result = {}
    for a in (0, FRONT_ANGLE, 8):
        right, _, toward = axes(a)
        result[a] = (round(float(delta @ right), 2), round(float(delta @ toward), 2))
    assert result[FRONT_ANGLE][1] > 0 and result[8][0] > 0 and result[0][0] < 0, result
    return result


_WORK = {}


def render_job(job):
    v, frame = job
    w = _WORK
    mesh = w["meshes"][v][frame]
    return job, [sprites.render_cell(mesh, axes(a), w["scale"], w["pivot_px"], w["materials"][v]) for a in range(ANGLES)]


def preview(albedo_img, normal_img, pivot_px, path):
    albedo = np.asarray(albedo_img.convert("RGBA"), dtype=np.float32) / 255.0
    normal = np.asarray(normal_img.convert("RGBA"), dtype=np.float32) / 255.0
    n = normal[..., :3] * 2 - 1
    light = np.array([-0.4, 0.6, 0.7])
    light /= np.linalg.norm(light)
    lit = albedo[..., :3] * np.clip(0.35 + 0.75 * (n @ light), 0, 1.5)[..., None]
    backdrop = np.array([0.42, 0.44, 0.47])

    def over(rgb, a):
        return np.clip(rgb * a[..., None] + backdrop * (1 - a[..., None]), 0, 1)

    views = {"albedo": over(albedo[..., :3], albedo[..., 3]), "normal": over(normal[..., :3], albedo[..., 3]),
             "specular": over(np.repeat(normal[..., 3:], 3, axis=2), albedo[..., 3]), "lit": over(lit, albedo[..., 3])}
    angles = lambda v, f: [(v, f, a, f"a{a}") for a in range(ANGLES)]
    rows = []
    for v in range(len(VARIANTS)):
        rows.append((f"v{v} f0 albedo, angles 0-8 (a4 = front)", "albedo", angles(v, 0)))
        rows.append((f"v{v} lit, angle 4, frames 0-27", "lit", [(v, f, FRONT_ANGLE, f"f{f}") for f in range(FRAMES)]))
    rows.insert(1, ("v0 f0 normals", "normal", angles(0, 0)))
    rows.insert(2, ("v0 f0 specular (normal map alpha)", "specular", angles(0, 0)))
    width, label_h = 2048, 18
    sides = [min(CELL * 2, width // len(cells)) for _, _, cells in rows]
    sheet = Image.new("RGB", (width, sum(s + label_h for s in sides)), (32, 32, 36))
    draw = ImageDraw.Draw(sheet)
    top = 0
    for (title, view, cells), side in zip(rows, sides):
        draw.text((4, top + 3), title, fill=(230, 230, 230))
        for c, (v, f, a, label) in enumerate(cells):
            y, x = cell_origin(v, f, a)
            tile = Image.fromarray((views[view][y:y + CELL, x:x + CELL] * 255).astype(np.uint8))
            tile = tile.resize((side, side), Image.LANCZOS if side < CELL else Image.NEAREST)
            sheet.paste(tile, (c * side, top + label_h))
            ground = top + label_h + round((CELL - pivot_px) * side / CELL)
            draw.line([(c * side, ground), ((c + 1) * side - 1, ground)], fill=(90, 160, 90))
            draw.text((c * side + 3, top + label_h + 2), label, fill=(255, 235, 120))
        top += side + label_h
    path.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--jobs", type=int, default=os.cpu_count())
    args = parser.parse_args()
    began = time.time()
    archives = Archives()
    figures, meshes, clips = [], [], []
    for v, variant in enumerate(VARIANTS):
        figure = Figure(archives, variant)
        seq, keys = load_clip(archives, variant["clip"])
        loop = loop_window(archives, seq, keys)
        skeleton = archives.nif(SKELETON)
        frames = [figure.mesh(pose_skeleton(skeleton, seq, loop["start"] + loop["period"] * f / FRAMES))
                  for f in range(FRAMES)]
        loop.update({"clip": IDLES + variant["clip"], "clip_seconds": float(seq.stop_time - seq.start_time),
                     "authored_loop_keys": {k: float(t) for k, t in keys.items() if "loop" in k}})
        figures.append(figure)
        meshes.append(frames)
        clips.append(loop)
        print(f"v{v}", variant["clip"], {k: (round(x, 3) if isinstance(x, float) else x) for k, x in loop.items()})
    faces = [angle_check(f, m[0]) for f, m in zip(figures, meshes)]

    half_w = above = below = 0.0
    for frames in meshes:
        for mesh in frames:
            for a in range(ANGLES):
                right, up, _ = axes(a)
                x, y = mesh["verts"] @ right, mesh["verts"] @ up
                half_w = max(half_w, np.abs(x).max())
                above, below = max(above, y.max()), max(below, -y.min())
    inner = CELL - 2 * GUTTER - 2 * MARGIN
    scale = math.ceil(max(2 * half_w / inner, (above + below) / inner) / UNITS_PER_PX_STEP) * UNITS_PER_PX_STEP
    pivot_px = float(math.ceil(GUTTER + MARGIN + below / scale))
    assert 2 * half_w / scale <= inner and pivot_px + above / scale <= CELL - GUTTER, (scale, pivot_px)

    _WORK.update(meshes=meshes, scale=scale, pivot_px=pivot_px, materials=[f.materials for f in figures])
    albedo = np.zeros((ATLAS, ATLAS, 3), np.float32)
    normal = np.zeros((ATLAS, ATLAS, 4), np.float32)
    normal[..., 2] = 1.0
    alpha = np.zeros((ATLAS, ATLAS), np.float32)
    with Pool(args.jobs) as pool:
        for (v, frame), cells in pool.imap_unordered(render_job, [(v, f) for v in range(len(VARIANTS)) for f in range(FRAMES)]):
            for a, (rgb, nrm, cov) in enumerate(cells):
                y, x = cell_origin(v, frame, a)
                albedo[y:y + CELL, x:x + CELL] = rgb
                normal[y:y + CELL, x:x + CELL] = nrm
                alpha[y:y + CELL, x:x + CELL] = cov
    rendered = time.time()

    sprites.write_dds(TEXTURE_OUT, [np.clip(np.rint(np.dstack([v, a]) * 255), 0, 255).astype(np.uint8)
                                    for v, a in sprites.mip_chain(albedo, alpha, False)])
    sprites.write_dds(NORMAL_OUT, [np.clip(np.rint(np.dstack([0.5 * v[..., :3] + 0.5, v[..., 3:]]) * 255), 0, 255).astype(np.uint8)
                                   for v, _ in sprites.mip_chain(normal, alpha, True)])
    checks = {p.name: sprites.check_dds(p, ATLAS) for p in (TEXTURE_OUT, NORMAL_OUT)}
    shipped = Image.open(TEXTURE_OUT)
    rmse = float(np.sqrt(((np.asarray(shipped.convert("RGBA"), dtype=np.float64) - np.dstack([albedo * 255, alpha * 255])) ** 2).mean()))
    preview(shipped, Image.open(NORMAL_OUT), pivot_px, PREVIEW_OUT)

    layout = {
        "texture": r"textures\drivables\crowd\spectator_sprites.dds",
        "normal_texture": r"textures\drivables\crowd\spectator_sprites_n.dds",
        "format": "DXT5", "mip_count": checks[TEXTURE_OUT.name]["mip_count"],
        "atlas_width": ATLAS, "atlas_height": ATLAS, "cell_width_px": CELL, "cell_height_px": CELL,
        "columns": COLUMNS, "rows": ATLAS // CELL, "gutter_px": GUTTER, "mips_with_intact_gutter": int(math.log2(GUTTER)) + 1,
        "uv_origin": "top-left, v grows down",
        "variants": len(VARIANTS), "frames_per_variant": FRAMES, "angles": ANGLES,
        "cells_used": len(VARIANTS) * FRAMES * ANGLES, "cells_empty_from": len(VARIANTS) * FRAMES * ANGLES,
        "cell_index": "(variant * frames_per_variant + frame) * angles + angle",
        "cell_column": "cell_index % columns", "cell_row": "cell_index / columns (integer division), row 0 at the top",
        "frame_phase": "frame / frames_per_variant of the variant's loop period, starting at loop_start_seconds of the clip",
        "loops": [{"variant": v, "clip": c["clip"], "clip_seconds": round(c["clip_seconds"], 4),
                   "loop_start_seconds": round(c["start"], 4), "loop_period_seconds": round(c["period"], 4),
                   "authored_loop_keys": {k: round(t, 4) for k, t in c["authored_loop_keys"].items()},
                   "end_jump_units": round(c["end_jump_units"], 3),
                   "max_joint_excursion_units": round(c["max_joint_excursion_units"], 2)} for v, c in enumerate(clips)],
        "projection": "orthographic", "camera_elevation_deg": sprites.ELEVATION_DEG,
        "world_units_per_px": round(scale, 4),
        "cell_world_width": round(CELL * scale, 4), "cell_world_height": round(CELL * scale, 4),
        "pivot_u": 0.5, "pivot_v": pivot_px / CELL, "pivot_px_from_bottom": pivot_px,
        "pivot": "ground point under the actor reference position (skeleton origin, z = 0)",
        "extents_units": {"half_width": round(float(half_w), 2), "above_pivot": round(float(above), 2),
                          "below_pivot": round(float(below), 2)},
        "angle_step_deg": 22.5,
        "angle_convention": ("front half only. angle a shows the viewer at bearing (a - 4) * 22.5 deg from the figure's facing, "
                             "clockwise seen from above (+z up, headings clockwise from +y like rotation.z). a = 4: straight in "
                             "front, seeing the face. a = 8: viewer at the figure's right, face on the sprite right. a = 0: "
                             "viewer at the figure's left, face on the sprite left."),
        "angle_from_world": ("bearing_deg = wrap_180(atan2(viewer.x - ref.x, viewer.y - ref.y) in degrees - heading_deg), "
                             "a = clamp(round(bearing_deg / 22.5) + 4, 0, 8)"),
        "sprite_axes_creature_space": {"right": "(-cos b, sin b, 0)", "up": "(-sin e sin b, -sin e cos b, cos e)",
                                       "toward_viewer": "(sin b cos e, cos b cos e, sin e)",
                                       "b": "(a - 4) * angle_step_deg", "e": "camera_elevation_deg"},
        "albedo": "unlit diffuse with facegen skin, body tint and hair tint applied, alpha = coverage, not premultiplied, rgb dilated by nearest fill across each cell",
        "normal_encoding": "rgb = 0.5 * n + 0.5, x = sprite right, y = sprite up, z = toward the viewer",
        "normal_alpha": "specular mask from each material's vanilla normal map alpha, averaged over covered samples, dilated like rgb",
        "supersample": sprites.SUPERSAMPLE,
        "figures": [{"variant": v, **{k: x for k, x in f.variant.items() if k not in ("hair_colour",)},
                     "hair_colour_rgb": list(f.variant["hair_colour"]),
                     "facegen_head_modulation": f"{FACEMODS}{f.variant['npc']}_0.dds",
                     "body_tint": f"{BODYMODS}{f.variant['npc']}modbody{f.variant['sex']}.dds",
                     "parts": f.paths, "skeleton": SKELETON,
                     "shapes": [f"{s['path'].rsplit(chr(92), 1)[-1]}:{s['name']}" for s in f.shapes],
                     "textures": sorted({m["diffuse_path"] for m in f.materials})} for v, f in enumerate(figures)],
    }
    LAYOUT_OUT.write_text(json.dumps(layout, indent=2) + "\n")
    print("faces", faces)
    print("scale", scale, "pivot_px", pivot_px, "extents", round(half_w, 2), round(above, 2), round(below, 2))
    print("dds", checks, "top level rmse", round(rmse, 2))
    print("render %.1fs, total %.1fs" % (rendered - began, time.time() - began))


if __name__ == "__main__":
    main()
