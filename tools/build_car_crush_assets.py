#!/usr/bin/env python3
"""Bake vehicle geometry and collision from the winning NIFs.

Each visual asset carries positions, shading, colours, uvs and strip or triangle
indices, including arrays discarded by the engine after precaching. Scene paths
distinguish repeated shape names. Counts and live arrays validate mesh compatibility.
The collision sidecar carries each body's surfaces in its own shape space."""

import argparse
import configparser
import hashlib
import io
import json
import os
import re
import struct
import sys
from pathlib import Path

if os.environ.get("PYTHONHASHSEED") != "0":
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED="0"))

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsa_archive import BSAReader
from export_esp_manifest import export_manifest
from car_crush_collision import bake as bake_collision
from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "mod/meshes/drivables/effects/carcrush"
BSA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Meshes.bsa")
MAGIC = b"CCRS"
VERSION = 2
NBT = 0x1000
MAX_PARTS = int(re.search(r"\bkMaxParts\s*=\s*(\d+)", (ROOT / "drivables/CarCrush.cpp").read_text()).group(1))
DEFAULT = ["car01"]
ALL = ["car01", "car02", "car03", "car03a", "car03b", "car10", "car10hulk", "carhulk01", "carhulk02", "carhulk03",
    "truck01", "truck02", "truck03", "truck04", "truck05", "truck06", "truck08", "truckflatbed", "truckarmy02static",
    "truckhulk01", "truckhulk02", "truckhulk03", "truckhulk04", "truckhulk05", "truckhulk06", "truckhulk08",
    "trucktrailer01", "trucktrailer02", "trucktrailer03", "trucktrailer04", "trucktrailer05", "trucktrailer06",
    "trucktrailer07", "trucktrailer08", "bushulk01", "businterior03", "busdoor02", "motorcycle01", "motorcycle01hulk"]


def vec(rows, width):
    def flat(v):
        if hasattr(v, "as_list"):
            return list(v.as_list())
        if hasattr(v, "r"):
            return [v.r, v.g, v.b, v.a]
        return [v.u, v.v]
    return np.array([flat(v) for v in rows], dtype="<f4").reshape(-1, width)


def source(reader, overrides, path):
    for root in overrides:
        loose = Path(root) / path.replace("\\", "/")
        if not loose.is_file() and loose.parent.is_dir():
            loose = next((p for p in loose.parent.iterdir() if p.name.lower() == loose.name.lower()), loose)
        if loose.is_file():
            return loose.read_bytes(), str(loose)
    return reader.extract(path), "archive"


def profile_overrides(modlist):
    path = Path(modlist)
    installation = path.parent.parent.parent
    names = [line[1:] for line in path.read_text(encoding="utf-8-sig").splitlines() if line.startswith("+")]
    return [installation / "overwrite"] + [installation / "mods" / name for name in names]


def fleet_models(wrecks_only=False):
    records = {}
    def visit(group):
        for record in group.get("records", []):
            records[int(record["form_id"], 16) & 0xFFFFFF] = record
        for child in group.get("groups", []):
            visit(child)
    for group in export_manifest(ROOT / "dist/New Vegas Drivables.esm")["groups"]:
        visit(group)
    config = configparser.ConfigParser(interpolation=None, strict=False)
    config.read(ROOT / "config/NewVegasDrivables.ini")
    result = []
    for section in config.sections():
        if not section.startswith("Vehicle") or config[section].get("blivingmount") == "1":
            continue
        # an envelope lifting the craft swings and deflates, only its wreck is crushable
        floating = config[section].get("bballoon") == "1"
        ids = [] if wrecks_only or floating else [int(config[section]["sform"].split("|")[1], 16)]
        hulk = int(config[section].get("shulkid", "000ADC"), 16)
        if hulk:
            ids.append(hulk)
        for form in ids:
            record = records[form]
            model = next(item["text"].rstrip("\0") for item in record["subrecords"] if item["type"] == "MODL")
            model = "meshes\\" + model
            if model not in result:
                result.append(model)
    return result


def bake(reader, model, overrides, rigid_only=False):
    path = model.replace("/", "\\") if model.lower().endswith(".nif") else f"meshes\\vehicles\\{model}.nif"
    raw, origin = source(reader, overrides, path)
    print(f"{model}: {origin}")
    nif = NifFormat.Data()
    nif.read(io.BytesIO(raw))
    shapes = []
    def geometry(node, indices=(), hidden=False):
        hidden = hidden or bool(int(node.flags) & 1)
        if hidden or (rigid_only and node.controller and not isinstance(node.controller, NifFormat.NiControllerManager)):
            return
        if isinstance(node, (NifFormat.NiTriStrips, NifFormat.NiTriShape)):
            yield node, indices
        if isinstance(node, NifFormat.NiNode):
            for index, child in enumerate(node.children):
                if child is not None:
                    yield from geometry(child, indices + (index,), hidden)
    if len(nif.roots) != 1:
        raise SystemExit(f"{model}: expected one scene root")
    for block, indices in geometry(nif.roots[0]):
        d = block.data
        strips = isinstance(block, NifFormat.NiTriStrips)
        if not d or not d.num_triangles or not d.num_vertices:
            continue
        if len(indices) > 16:
            raise SystemExit(f"{model}: scene path too deep")
        if block.skin_instance is not None:
            if rigid_only:
                continue
            raise SystemExit(f"{model}: skinned shape {block.name}")
        if block.controller:
            continue
        tangents = len(d.tangents) == d.num_vertices and len(d.bitangents) == d.num_vertices
        positions = vec(d.vertices, 3)
        normals = vec(d.normals, 3) if d.has_normals else np.zeros((d.num_vertices, 3), "<f4")
        shading = np.concatenate((normals, vec(d.tangents, 3), vec(d.bitangents, 3))) if tangents else normals
        colors = vec(d.vertex_colors, 4) if d.has_vertex_colors else None
        uv = vec(d.uv_sets[0], 2) if len(d.uv_sets) else np.zeros((d.num_vertices, 2), "<f4")
        lengths = np.array(list(d.strip_lengths) if strips else [], dtype="<u2")
        points = np.concatenate([np.array(list(p), dtype="<u2") for p in d.points]) if strips \
            else np.array(list(d.get_triangles()), dtype="<u2").reshape(-1)
        if strips and lengths.sum() != len(points):
            raise SystemExit(f"{model}: {block.name} strip lengths do not cover the points")
        if points.max() >= d.num_vertices:
            raise SystemExit(f"{model}: {block.name} index out of range")
        flags = int(d.num_uv_sets) | (NBT if tangents else 0)
        name = block.name.decode() if isinstance(block.name, bytes) else str(block.name)
        if len(name.encode()) > 63:
            raise SystemExit(f"{model}: shape name too long: {name}")
        count = d.num_strips if strips else 0
        header = struct.pack("<64sHHHHB3x4fI", name.encode(), d.num_vertices, d.num_triangles, count, flags,
            1 if colors is not None else 0, d.center.x, d.center.y, d.center.z, d.radius, len(points))
        header += struct.pack("<I16H", len(indices), *(indices + (0,) * (16-len(indices))))
        body = positions.tobytes() + shading.tobytes() + (colors.tobytes() if colors is not None else b"") \
            + uv.tobytes() + lengths.tobytes() + points.tobytes()
        shapes.append((name, header + body, d.num_vertices, d.num_triangles, count, flags))
    if not shapes:
        raise SystemExit(f"{model}: no rigid shapes")
    if len(shapes) > MAX_PARTS:
        raise SystemExit(f"{model}: {len(shapes)} shapes exceed kMaxParts {MAX_PARTS}")
    digest = hashlib.sha256(raw).digest()
    head = struct.pack("<4sII128s32s", MAGIC, VERSION, len(shapes), path.lower().encode(), digest)
    return head + b"".join(s[1] for s in shapes), shapes, digest, bake_collision(nif, path, digest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("models", nargs="*", default=DEFAULT)
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--wrecks", action="store_true", help="bake configured replacement wrecks only")
    parser.add_argument("--fleet", action="store_true", help="include the rigid parts of non-living Drivables vehicles")
    parser.add_argument("--override", action="append", default=[],
        help="mod folder searched before the archive, highest priority first, the loose file the game actually loads")
    parser.add_argument("--modlist", type=Path, help="MO2 profile modlist, highest priority first")
    parser.add_argument("--output", type=Path, default=OUT)
    args = parser.parse_args()
    models = fleet_models(True) if args.wrecks else ALL if args.all else args.models
    if args.fleet:
        models = models + fleet_models()
    overrides = args.override + (profile_overrides(args.modlist) if args.modlist else [])
    reader = BSAReader(str(BSA))
    args.output.mkdir(parents=True, exist_ok=True)
    manifest = args.output / "manifest.json"
    report = json.loads(manifest.read_text()) if manifest.exists() else []
    for model in models:
        fleet = model.lower().endswith(".nif")
        blob, shapes, digest, collision = bake(reader, model, [ROOT / "mod"] if fleet else overrides, fleet)
        name = "drv_" + Path(model.replace("\\", "/")).stem if fleet else model
        target = args.output / f"{name}.ccrush"
        target.write_bytes(blob)
        target.with_suffix(".ccollision").write_bytes(collision)
        from build_loader_loads import build as build_load
        build_load(target.with_suffix(".ccollision"))
        _, origin = source(reader, [ROOT / "mod"] if fleet else overrides, model if fleet else f"meshes\\vehicles\\{model}.nif")
        if fleet and origin != "archive":
            origin = Path(origin).relative_to(ROOT).as_posix()
        entry = dict(model=model, source=origin, sha256=digest.hex(), shapes=len(shapes),
                     vertices=sum(s[2] for s in shapes), bytes=len(blob))
        index = next((i for i, e in enumerate(report) if e["model"].lower() == model.lower()), len(report))
        report[index:index + 1] = [entry]
        print(f"{target.name}: {len(blob)} bytes, sha256 {digest.hex()[:16]}, "
            + ", ".join(f"{n} v{v} t{t} s{s} f{f:#x}" for n, _, v, t, s, f in shapes))
    (args.output / "manifest.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
