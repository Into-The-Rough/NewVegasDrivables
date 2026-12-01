#!/usr/bin/env python3
#python3 tools/bake_ghoul_sprites.py
import argparse
import io
import json
import math
import os
import struct
import time
from multiprocessing import Pool
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw
from pyffi.formats.nif import NifFormat
from scipy import ndimage

import bake_ghoul_impostors as poser
from bsa_archive import BSAReader

ROOT = poser.ROOT
GAITS = ("run", "walk")
FRAMES = 32
ANGLES = 16
CELL_W, CELL_H = 128, 128
ATLAS = 4096
COLUMNS, ROWS = ATLAS // CELL_W, ATLAS // CELL_H
GUTTER = 4
MARGIN = 1.0
SUPERSAMPLE = 4
ELEVATION_DEG = 8.0
FLOOR_POSES = 32
CELL_WORLD_SIZE = 148.48
PIVOT_V = 0.09375
TEXTURE_OUT = ROOT / "mod/textures/drivables/horde/ghoul_sprites.dds"
NORMAL_OUT = ROOT / "mod/textures/drivables/horde/ghoul_sprites_n.dds"
LAYOUT_OUT = ROOT / "tools/ghoul_sprites_layout.json"
PREVIEW_OUT = ROOT.parent / "_specs/DrivablesNVSE/horde_perf/ghoul_sprites_preview.png"
ALPHA_GREATER = 4

assert COLUMNS * ROWS == len(GAITS) * FRAMES * ANGLES


def load_nif(archive, path):
    data = NifFormat.Data()
    data.read(io.BytesIO(archive.extract(path)))
    return data


def kept_shapes(model):
    return [s for s in model.roots[0].children
            if isinstance(s, NifFormat.NiTriShape) and s.name in poser.KEEP and s.skin_instance]


def material(archive_textures, model):
    diffuse, alpha = set(), set()
    for shape in kept_shapes(model):
        for prop in shape.get_properties():
            if isinstance(prop, NifFormat.BSShaderPPLightingProperty):
                diffuse.add(tuple(prop.texture_set.textures[k].decode().lower() for k in (0, 1)))
            if isinstance(prop, NifFormat.NiAlphaProperty):
                alpha.add((int(prop.flags), int(prop.threshold)))
    assert len(diffuse) == 1 and len(alpha) == 1, (diffuse, alpha)
    paths, (flags, threshold) = diffuse.pop(), alpha.pop()
    test = bool(flags & 0x200)
    assert not test or (flags >> 10) & 7 == ALPHA_GREATER, flags
    images = []
    for path in paths:
        found = [a for a in archive_textures if a.has_file(path)]
        if not found:
            raise FileNotFoundError(path)
        image = Image.open(io.BytesIO(found[0].extract(path))).convert("RGBA")
        images.append(np.asarray(image, dtype=np.float32) / 255.0)
    return paths, (images[0], images[1][..., 3:]), (threshold if test else -1)


def posed_mesh(archive, model, clip, t):
    skeleton = load_nif(archive, poser.SKELETON)
    rest = {b.name: (b.translation.x, b.translation.y, b.translation.z)
            for b in skeleton.blocks if isinstance(b, NifFormat.NiNode)}
    poser.pose_model(skeleton, clip, t, rest)
    bone_world = {b.name: b.get_transform(skeleton.roots[0])
                  for b in skeleton.blocks if isinstance(b, NifFormat.NiNode)}
    verts, norms, uvs, tris, spans = [], [], [], [], {}
    for shape in kept_shapes(model):
        v, n = poser.skin_with_skeleton(shape, bone_world)
        base = len(verts)
        spans[shape.name.decode()] = (base, base + len(v))
        verts += [(p.x, p.y, p.z) for p in v]
        norms += [(p.x, p.y, p.z) for p in n]
        uvs += [(q.u, q.v) for q in shape.data.uv_sets[0]]
        tris += [(a + base, b + base, c + base) for a, b, c in shape.data.get_triangles()]
    norms = np.array(norms)
    norms /= np.maximum(np.linalg.norm(norms, axis=1, keepdims=True), 1e-9)
    return {"verts": np.array(verts), "norms": norms, "uvs": np.array(uvs),
            "tris": np.array(tris, dtype=np.int64), "spans": spans}


def gait_meshes(archive, model, gait):
    clip = load_nif(archive, poser.CLIPS[gait])
    seq = [b for b in clip.blocks if isinstance(b, NifFormat.NiControllerSequence)][0]
    start, stop = seq.start_time, seq.stop_time
    poses = [posed_mesh(archive, model, clip, start + (stop - start) * i / FLOOR_POSES)
             for i in range(FLOOR_POSES)]
    #same floor rule as the rigid pose bake so both share one ground origin
    floor = min(round(p["verts"][slice(*p["spans"]["FeralGhoul"]), 2].min()) for p in poses)
    step = FLOOR_POSES // FRAMES
    frames = []
    for p in poses[::step]:
        p["verts"] = p["verts"] - np.array([0.0, 0.0, floor])
        frames.append(p)
    return frames, {"clip": poser.CLIPS[gait], "cycle_seconds": stop - start, "floor_shift": -floor}


#a = 0 views the face, a grows clockwise seen from above, creature forward is +y, its right is +x
def camera(angle):
    bearing = 2.0 * math.pi * angle / ANGLES
    e = math.radians(ELEVATION_DEG)
    toward = np.array([math.sin(bearing) * math.cos(e), math.cos(bearing) * math.cos(e), math.sin(e)])
    right = np.array([-math.cos(bearing), math.sin(bearing), 0.0])
    up = np.cross(toward, right)
    return right, up, toward


def sample(texture, uv):
    h, w = texture.shape[:2]
    x = uv[:, 0] * w - 0.5
    y = uv[:, 1] * h - 0.5
    x0, y0 = np.floor(x), np.floor(y)
    fx, fy = (x - x0)[:, None], (y - y0)[:, None]
    x0 = x0.astype(np.int64) % w
    y0 = y0.astype(np.int64) % h
    x1, y1 = (x0 + 1) % w, (y0 + 1) % h
    top = texture[y0, x0] * (1 - fx) + texture[y0, x1] * fx
    bottom = texture[y1, x0] * (1 - fx) + texture[y1, x1] * fx
    return top * (1 - fy) + bottom * fy


def render_cell(mesh, axes, scale, pivot_px, materials):
    right, up, toward = axes
    verts, tris = mesh["verts"], mesh["tris"]
    tri_mat = mesh.get("material", np.zeros(len(tris), dtype=np.int64))
    two_sided = np.array([m["double_sided"] for m in materials])[tri_mat]
    facing = np.cross(verts[tris[:, 1]] - verts[tris[:, 0]], verts[tris[:, 2]] - verts[tris[:, 0]]) @ toward
    shown = (facing > 0) | two_sided
    tris, tri_mat, flip = tris[shown], tri_mat[shown], np.where(facing[shown] > 0, 1.0, -1.0)
    ss = SUPERSAMPLE
    sx = (CELL_W / 2 + verts @ right / scale) * ss
    sy = (CELL_H - pivot_px - verts @ up / scale) * ss
    depth = verts @ toward
    tx, ty = sx[tris], sy[tris]
    lo, hx, hy = GUTTER * ss, (CELL_W - GUTTER) * ss - 1, (CELL_H - GUTTER) * ss - 1
    x0 = np.maximum(np.ceil(tx.min(1) - 0.5), lo).astype(np.int64)
    x1 = np.minimum(np.floor(tx.max(1) - 0.5), hx).astype(np.int64)
    y0 = np.maximum(np.ceil(ty.min(1) - 0.5), lo).astype(np.int64)
    y1 = np.minimum(np.floor(ty.max(1) - 0.5), hy).astype(np.int64)
    nx, ny = x1 - x0 + 1, y1 - y0 + 1
    area = (tx[:, 1] - tx[:, 0]) * (ty[:, 2] - ty[:, 0]) - (ty[:, 1] - ty[:, 0]) * (tx[:, 2] - tx[:, 0])
    live = (nx > 0) & (ny > 0) & (np.abs(area) > 1e-9)
    tris, tx, ty, x0, y0, nx, ny, area = tris[live], tx[live], ty[live], x0[live], y0[live], nx[live], ny[live], area[live]
    tri_mat, flip = tri_mat[live], flip[live]
    counts = nx * ny
    owner = np.repeat(np.arange(len(tris)), counts)
    local = np.arange(counts.sum()) - np.repeat(np.cumsum(counts) - counts, counts)
    px = x0[owner] + local % nx[owner]
    py = y0[owner] + local // nx[owner]
    ax, ay = tx[owner, 0], ty[owner, 0]
    ex1, ey1 = tx[owner, 1] - ax, ty[owner, 1] - ay
    ex2, ey2 = tx[owner, 2] - ax, ty[owner, 2] - ay
    qx, qy = px + 0.5 - ax, py + 0.5 - ay
    l1 = (qx * ey2 - qy * ex2) / area[owner]
    l2 = (ex1 * qy - ey1 * qx) / area[owner]
    l0 = 1.0 - l1 - l2
    inside = (l0 >= 0) & (l1 >= 0) & (l2 >= 0)
    owner, px, py = owner[inside], px[inside], py[inside]
    bary = np.stack([l0[inside], l1[inside], l2[inside]], axis=1)
    corners, mat, sign = tris[owner], tri_mat[owner], flip[owner]

    def lerp(attr):
        return np.einsum("fk,fkc->fc", bary, attr[corners])

    uv = lerp(mesh["uvs"])
    texel = np.zeros((len(uv), 4))
    for m, material in enumerate(materials):
        sel = mat == m
        if sel.any():
            texel[sel] = sample(material["diffuse"], uv[sel])
    keep = texel[:, 3] * 255.0 > np.array([m["alpha_ref"] for m in materials])[mat]
    px, py, bary, corners, texel, uv = px[keep], py[keep], bary[keep], corners[keep], texel[keep], uv[keep]
    mat, sign = mat[keep], sign[keep]
    z = np.einsum("fk,fk->f", bary, depth[corners])
    pixel = py * CELL_W * ss + px
    order = np.lexsort((-z, pixel))
    pixel = pixel[order]
    first = np.ones(len(pixel), dtype=bool)
    first[1:] = pixel[1:] != pixel[:-1]
    win = order[first]
    normal = np.einsum("fk,fkc->fc", bary[win], mesh["norms"][corners[win]])
    normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-9)
    normal *= sign[win][:, None]
    normal = np.stack([normal @ right, normal @ up, normal @ toward], axis=1)
    specular = np.zeros(len(win))
    for m, material in enumerate(materials):
        sel = mat[win] == m
        if sel.any():
            specular[sel] = sample(material["spec"], uv[win][sel])[:, 0]
    count = CELL_W * CELL_H * ss * ss
    cover = np.zeros(count)
    colour = np.zeros((count, 3))
    shape = np.zeros((count, 4))
    cover[pixel[first]] = 1.0
    colour[pixel[first]] = texel[win, :3]
    shape[pixel[first], :3] = normal
    shape[pixel[first], 3] = specular

    def down(a):
        return a.reshape(CELL_H, ss, CELL_W, ss, -1).sum(axis=(1, 3))

    hits = down(cover[:, None])[..., 0]
    alpha = hits / (ss * ss)
    safe = np.maximum(hits, 1)[..., None]
    rgb = down(colour) / safe
    nrm = down(shape)
    nrm[..., :3] /= np.maximum(np.linalg.norm(nrm[..., :3], axis=2, keepdims=True), 1e-9)
    nrm[..., 3] /= np.maximum(hits, 1)
    empty = hits == 0
    if not empty.all():
        _, (iy, ix) = ndimage.distance_transform_edt(empty, return_indices=True)
        rgb, nrm = rgb[iy, ix], nrm[iy, ix]
    return rgb, nrm, alpha


_WORK = {}


def render_frame(job):
    gait, frame = job
    w = _WORK
    mesh = w["meshes"][gait][frame]
    return job, [render_cell(mesh, camera(a), w["scale"], w["pivot_px"], w["materials"]) for a in range(ANGLES)]


def cell_origin(gait, frame, angle):
    index = (gait * FRAMES + frame) * ANGLES + angle
    return (index // COLUMNS) * CELL_H, (index % COLUMNS) * CELL_W


def mip_chain(vec, alpha, renormalise):
    levels = [(vec, alpha)]
    while vec.shape[0] > 1 or vec.shape[1] > 1:
        h, w = max(1, vec.shape[0] // 2), max(1, vec.shape[1] // 2)
        fy, fx = vec.shape[0] // h, vec.shape[1] // w
        a4 = alpha.reshape(h, fy, w, fx)
        v4 = vec.reshape(h, fy, w, fx, -1)
        weight = a4.sum(axis=(1, 3))
        weighted = (v4 * a4[..., None]).sum(axis=(1, 3)) / np.maximum(weight, 1e-12)[..., None]
        plain = v4.mean(axis=(1, 3))
        vec = np.where((weight > 0)[..., None], weighted, plain)
        if renormalise:
            vec[..., :3] /= np.maximum(np.linalg.norm(vec[..., :3], axis=2, keepdims=True), 1e-9)
        alpha = a4.mean(axis=(1, 3))
        levels.append((vec, alpha))
    return levels


def to_rgb565(c):
    r = np.clip(np.rint(c[..., 0] * 31 / 255), 0, 31).astype(np.uint32)
    g = np.clip(np.rint(c[..., 1] * 63 / 255), 0, 63).astype(np.uint32)
    b = np.clip(np.rint(c[..., 2] * 31 / 255), 0, 31).astype(np.uint32)
    return (r << 11) | (g << 5) | b


def from_rgb565(p):
    r, g, b = (p >> 11) & 31, (p >> 5) & 63, p & 31
    return np.stack([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)], axis=-1).astype(np.float64)


def encode_bc3(rgba):
    h, w = rgba.shape[:2]
    if h * w > 1 << 18 and h >= 8:
        return encode_bc3(rgba[:h // 2]) + encode_bc3(rgba[h // 2:])
    ph, pw = max(4, (h + 3) // 4 * 4), max(4, (w + 3) // 4 * 4)
    if (ph, pw) != (h, w):
        rgba = np.pad(rgba, ((0, ph - h), (0, pw - w), (0, 0)), mode="edge")
    blocks = rgba.reshape(ph // 4, 4, pw // 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(-1, 16, 4).astype(np.float64)
    count = len(blocks)
    alpha = blocks[..., 3]
    a0, a1 = alpha.max(axis=1), alpha.min(axis=1)
    steps = np.arange(8)
    ramp = np.where(steps == 0, 7, np.where(steps == 1, 0, 8 - steps))
    palette_a = (a0[:, None] * ramp + a1[:, None] * (7 - ramp)) / 7.0
    a_index = np.abs(alpha[:, :, None] - palette_a[:, None, :]).argmin(axis=2).astype(np.uint64)
    a_index[a0 == a1] = 0
    a_bits = (a_index << (3 * np.arange(16, dtype=np.uint64))).sum(axis=1, dtype=np.uint64)
    colour = blocks[..., :3]
    mean = colour.mean(axis=1, keepdims=True)
    centred = colour - mean
    cov = np.einsum("nki,nkj->nij", centred, centred)
    axis = np.ones((count, 3))
    for _ in range(8):
        axis = np.einsum("nij,nj->ni", cov, axis)
        axis /= np.maximum(np.linalg.norm(axis, axis=1, keepdims=True), 1e-12)
    proj = np.einsum("nki,ni->nk", centred, axis)
    high = mean[:, 0] + axis * proj.max(axis=1, keepdims=True)
    low = mean[:, 0] + axis * proj.min(axis=1, keepdims=True)
    c0, c1 = to_rgb565(np.clip(high, 0, 255)), to_rgb565(np.clip(low, 0, 255))
    swap = c0 < c1
    c0, c1 = np.where(swap, c1, c0), np.where(swap, c0, c1)
    e0, e1 = from_rgb565(c0), from_rgb565(c1)
    palette_c = np.stack([e0, e1, (2 * e0 + e1) / 3, (e0 + 2 * e1) / 3], axis=1)
    c_index = ((colour[:, :, None, :] - palette_c[:, None, :, :]) ** 2).sum(axis=3).argmin(axis=2).astype(np.uint32)
    c_index[c0 == c1] = 0
    c_bits = (c_index << (2 * np.arange(16, dtype=np.uint32))).sum(axis=1, dtype=np.uint32)
    out = np.zeros((count, 16), dtype=np.uint8)
    out[:, 0] = a0.astype(np.uint8)
    out[:, 1] = a1.astype(np.uint8)
    for k in range(6):
        out[:, 2 + k] = ((a_bits >> np.uint64(8 * k)) & np.uint64(255)).astype(np.uint8)
    out[:, 8:10] = c0.astype("<u2").view(np.uint8).reshape(-1, 2)
    out[:, 10:12] = c1.astype("<u2").view(np.uint8).reshape(-1, 2)
    out[:, 12:16] = c_bits.astype("<u4").view(np.uint8).reshape(-1, 4)
    return out.tobytes()


def encode_bc1(rgba):
    blocks = np.frombuffer(encode_bc3(rgba), dtype=np.uint8).reshape(-1, 16)
    return blocks[:, 8:].tobytes()


def write_dds(path, levels, fourcc=b"DXT5"):
    h, w = levels[0].shape[:2]
    encode = {b"DXT5": encode_bc3, b"DXT1": encode_bc1}[fourcc]
    payload = [encode(level) for level in levels]
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000
    caps = 0x8 | 0x1000 | 0x400000
    header = struct.pack("<4s7I44s2I4s5I5I", b"DDS ", 124, flags, h, w, len(payload[0]), 0, len(levels),
                         b"\0" * 44, 32, 0x4, fourcc, 0, 0, 0, 0, 0, caps, 0, 0, 0, 0)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(header + b"".join(payload))


def check_dds(path, size, height=None, want=b"DXT5"):
    data = path.read_bytes()
    magic, hsize, flags, h, w, _, _, mips = struct.unpack_from("<4s7I", data, 0)
    fourcc = data[84:88]
    height = size if height is None else height
    block = 16 if want == b"DXT5" else 8
    expected, dw, dh = 128, size, height
    for _ in range(mips):
        expected += max(1, (dw + 3) // 4) * max(1, (dh + 3) // 4) * block
        dw, dh = max(1, dw // 2), max(1, dh // 2)
    full = int(math.log2(max(size, height))) + 1
    assert (magic, hsize, h, w, fourcc) == (b"DDS ", 124, height, size, want), (magic, h, w, fourcc)
    assert mips == full and len(data) == expected and flags & 0x20000, (mips, full, len(data), expected)
    return {"fourcc": fourcc.decode(), "width": w, "height": h, "mip_count": mips, "bytes": len(data)}


def angle_check(mesh):
    lo, hi = mesh["spans"]["Eyes"]
    body = slice(*mesh["spans"]["FeralGhoul"])
    eyes = mesh["verts"][lo:hi].mean(axis=0)
    centre = mesh["verts"][body].mean(axis=0)
    result = {}
    for a in (0, 4, 8, 12):
        right, _, toward = camera(a)
        result[a] = (float((eyes - centre) @ right), float((eyes - centre) @ toward))
    assert result[0][1] > 0 and abs(result[0][0]) < result[0][1], result
    assert result[4][0] > 0 and result[12][0] < 0 and result[8][1] < 0, result
    return result


def preview(albedo_img, normal_img, path):
    albedo = np.asarray(albedo_img.convert("RGBA"), dtype=np.float32) / 255.0
    normal = np.asarray(normal_img.convert("RGBA"), dtype=np.float32) / 255.0
    n = normal[..., :3] * 2 - 1
    spec = np.repeat(normal[..., 3:], 3, axis=2)
    light = np.array([-0.4, 0.6, 0.7])
    light /= np.linalg.norm(light)
    lit = albedo[..., :3] * np.clip(0.35 + 0.75 * (n @ light), 0, 1.5)[..., None]
    backdrop = np.array([0.42, 0.44, 0.47])

    def over(rgb, a):
        return np.clip(rgb * a[..., None] + backdrop * (1 - a[..., None]), 0, 1)

    views = {"albedo": over(albedo[..., :3], albedo[..., 3]), "normal": over(normal[..., :3], albedo[..., 3]),
             "specular": over(spec, albedo[..., 3]), "lit": over(lit, albedo[..., 3])}
    angles = [(0, a, f"a{a}") for a in range(ANGLES)]
    frames = [(f, 4, f"f{f}") for f in range(FRAMES)]
    rows = [("run f0 albedo, angles 0-15", "albedo", 0, angles),
            ("run f0 normals", "normal", 0, angles),
            ("run f0 specular mask (normal map alpha)", "specular", 0, angles),
            ("run f0 lit from normals", "lit", 0, angles),
            ("walk f0 lit, angles 0-15", "lit", 1, angles),
            ("run angle 4 lit, frames 0-31", "lit", 0, frames),
            ("walk angle 4 lit, frames 0-31", "lit", 1, frames)]
    width, label_h = 2048, 18
    heights = [round(CELL_H * width / (len(cells) * CELL_W)) + label_h for _, _, _, cells in rows]
    sheet = Image.new("RGB", (width, sum(heights)), (32, 32, 36))
    draw = ImageDraw.Draw(sheet)
    for r, (title, view, g, cells) in enumerate(rows):
        zoom = width / (len(cells) * CELL_W)
        side = round(CELL_W * zoom)
        top = sum(heights[:r])
        draw.text((4, top + 3), title, fill=(230, 230, 230))
        for c, (f, a, label) in enumerate(cells):
            y, x = cell_origin(g, f, a)
            tile = Image.fromarray((views[view][y:y + CELL_H, x:x + CELL_W] * 255).astype(np.uint8))
            tile = tile.resize((side, side), Image.NEAREST if zoom >= 1 else Image.LANCZOS)
            sheet.paste(tile, (c * side, top + label_h))
            ground = top + label_h + round((CELL_H - _WORK["pivot_px"]) * zoom)
            draw.line([(c * side, ground), ((c + 1) * side - 1, ground)], fill=(90, 160, 90))
            draw.text((c * side + 3, top + label_h + 2), label, fill=(255, 235, 120))
    path.parent.mkdir(parents=True, exist_ok=True)
    sheet.save(path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--jobs", type=int, default=os.cpu_count())
    args = parser.parse_args()
    began = time.time()
    meshes_bsa = BSAReader(str(poser.DATA / "Fallout - Meshes.bsa"))
    texture_bsas = [BSAReader(str(poser.DATA / name)) for name in ("Fallout - Textures.bsa", "Fallout - Textures2.bsa")]
    model = load_nif(meshes_bsa, poser.MODEL)
    (diffuse_path, normal_path), texture, alpha_ref = material(texture_bsas, model)
    meshes, clips = {}, {}
    for gait in GAITS:
        meshes[gait], clips[gait] = gait_meshes(meshes_bsa, model, gait)
    faces = angle_check(meshes["run"][0])

    half_w = above = below = 0.0
    for gait in GAITS:
        for mesh in meshes[gait]:
            for a in range(ANGLES):
                right, up, _ = camera(a)
                x, y = mesh["verts"] @ right, mesh["verts"] @ up
                half_w = max(half_w, np.abs(x).max())
                above, below = max(above, y.max()), max(below, -y.min())
    inner_w, inner_h = CELL_W - 2 * GUTTER - 2 * MARGIN, CELL_H - 2 * GUTTER - 2 * MARGIN
    tightest = max(2 * half_w / inner_w, (above + below) / inner_h)
    scale = CELL_WORLD_SIZE / CELL_W
    pivot_px = PIVOT_V * CELL_H
    fits = (2 * half_w / scale <= inner_w and (pivot_px - GUTTER - MARGIN) * scale >= below
            and pivot_px + above / scale <= CELL_H - GUTTER)
    assert fits, ("cell world size or pivot does not fit", tightest, half_w, above, below)

    materials = [{"diffuse": texture[0], "spec": texture[1], "alpha_ref": alpha_ref, "double_sided": False}]
    _WORK.update(meshes=meshes, scale=scale, pivot_px=pivot_px, materials=materials)
    albedo = np.zeros((ATLAS, ATLAS, 3), np.float32)
    normal = np.zeros((ATLAS, ATLAS, 4), np.float32)
    alpha = np.zeros((ATLAS, ATLAS), np.float32)
    jobs = [(g, f) for g in GAITS for f in range(FRAMES)]
    with Pool(args.jobs) as pool:
        for (gait, frame), cells in pool.imap_unordered(render_frame, jobs):
            for a, (rgb, nrm, cov) in enumerate(cells):
                y, x = cell_origin(GAITS.index(gait), frame, a)
                albedo[y:y + CELL_H, x:x + CELL_W] = rgb
                normal[y:y + CELL_H, x:x + CELL_W] = nrm
                alpha[y:y + CELL_H, x:x + CELL_W] = cov
    rendered = time.time()

    def quantise(levels, encode):
        return [np.dstack([np.clip(np.rint(encode(v) * 255), 0, 255), np.clip(np.rint(a * 255), 0, 255)]).astype(np.uint8)
                for v, a in levels]

    write_dds(TEXTURE_OUT, quantise(mip_chain(albedo, alpha, False), lambda v: v))
    write_dds(NORMAL_OUT, [np.clip(np.rint(np.dstack([0.5 * v[..., :3] + 0.5, v[..., 3:]]) * 255), 0, 255).astype(np.uint8)
                           for v, _ in mip_chain(normal, alpha, True)])
    checks = {TEXTURE_OUT.name: check_dds(TEXTURE_OUT, ATLAS), NORMAL_OUT.name: check_dds(NORMAL_OUT, ATLAS)}

    shipped = Image.open(TEXTURE_OUT)
    source = np.dstack([albedo * 255, alpha * 255])
    rmse = float(np.sqrt(((np.asarray(shipped.convert("RGBA"), dtype=np.float64) - source) ** 2).mean()))
    preview(shipped, Image.open(NORMAL_OUT), PREVIEW_OUT)

    layout = {
        "texture": r"textures\drivables\horde\ghoul_sprites.dds",
        "normal_texture": r"textures\drivables\horde\ghoul_sprites_n.dds",
        "format": "DXT5", "mip_count": checks[TEXTURE_OUT.name]["mip_count"],
        "atlas_width": ATLAS, "atlas_height": ATLAS,
        "cell_width_px": CELL_W, "cell_height_px": CELL_H, "columns": COLUMNS, "rows": ROWS,
        "gutter_px": GUTTER, "mips_with_intact_gutter": int(math.log2(GUTTER)) + 1,
        "uv_origin": "top-left, v grows down",
        "gaits": list(GAITS), "frames_per_gait": FRAMES, "angles": ANGLES,
        "cell_index": "(gait * frames_per_gait + frame) * angles + angle",
        "cell_column": "cell_index % columns", "cell_row": "cell_index / columns (integer division), row 0 at the top",
        "frame_phase": "frame / frames_per_gait of the clip cycle, frame i is the pose of ghoul_{gait}_{i}.nif",
        "clips": clips,
        "projection": "orthographic", "camera_elevation_deg": ELEVATION_DEG,
        "world_units_per_px": round(scale, 4),
        "cell_world_width": round(CELL_W * scale, 4), "cell_world_height": round(CELL_H * scale, 4),
        "pivot_u": 0.5, "pivot_v": pivot_px / CELL_H, "pivot_px_from_bottom": pivot_px,
        "pivot": "ground point under the nif root, the reference position, same origin as the rigid pose nifs after floor_shift",
        "extents_units": {"half_width": round(float(half_w), 2), "above_pivot": round(float(above), 2),
                          "below_pivot": round(float(below), 2)},
        "angle_step_deg": 360.0 / ANGLES,
        "angle_convention": ("a = 0: viewer straight ahead of the creature, seeing its face. a increases with the viewer "
                             "moving clockwise around the creature seen from above (+z up, x east, y north, headings "
                             "clockwise from +y like rotation.z). a = 4: viewer at the creature's right flank, face on the sprite right. "
                             "a = 12: left flank, face on the sprite left."),
        "angle_from_world": ("bearing_deg = atan2(viewer.x - ref.x, viewer.y - ref.y) in degrees, "
                             "a = round(wrap_0_360(bearing_deg - heading_deg) / angle_step_deg) % angles"),
        "sprite_axes_creature_space": {"right": "(-cos b, sin b, 0)", "up": "(-sin e sin b, -sin e cos b, cos e)",
                                       "toward_viewer": "(sin b cos e, cos b cos e, sin e)",
                                       "b": "a * angle_step_deg", "e": "camera_elevation_deg"},
        "albedo": "unlit diffuse from " + diffuse_path + ", alpha = coverage, not premultiplied, rgb dilated by nearest fill across each cell",
        "normal_encoding": "rgb = 0.5 * n + 0.5, x = sprite right, y = sprite up, z = toward the viewer",
        "normal_alpha": "specular mask from " + normal_path + " alpha, averaged over covered samples, dilated like rgb, coverage lives only in the albedo alpha",
        "alpha_test_source": {"ref": alpha_ref, "func": "greater"},
        "supersample": SUPERSAMPLE,
        "shapes": [k.decode() for k in poser.KEEP],
    }
    LAYOUT_OUT.write_text(json.dumps(layout, indent=2) + "\n")
    print("faces", {a: tuple(round(v, 2) for v in f) for a, f in faces.items()})
    print("scale", scale, "tightest", round(tightest, 4), "pivot_px", pivot_px, "extents", half_w, above, below)
    print("dds", checks, "top level rmse", round(rmse, 2))
    print("render %.1fs, total %.1fs" % (rendered - began, time.time() - began))


if __name__ == "__main__":
    main()
