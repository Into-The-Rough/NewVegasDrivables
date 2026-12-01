#!/usr/bin/env python3
import argparse
import hashlib
import io
import json
import math
import re
import struct
from collections import Counter
from pathlib import Path

import build_ivanpah_copy as build
from bsa_archive import BSAReader
from export_esp_manifest import export_manifest


def require(condition, message):
    if not condition:
        raise ValueError(message)


def check_groups(source):
    raw = source.raw
    records = set()
    groups = 0

    def walk(start, end, world=None, block=None, subblock=None, cell=None):
        nonlocal groups
        while start < end:
            signature = raw[start:start + 4]
            size = struct.unpack_from("<I", raw, start + 4)[0]
            if signature == b"GRUP":
                groups += 1
                label = raw[start + 8:start + 12]
                kind = struct.unpack_from("<I", raw, start + 12)[0]
                context = dict(world=world, block=block, subblock=subblock, cell=cell)
                if kind == 1:
                    context["world"] = struct.unpack("<I", label)[0]
                    require(context["world"] == build.NEW_WORLD, "group references original world")
                elif kind == 4:
                    context["block"] = struct.unpack("<hh", label)
                elif kind == 5:
                    context["subblock"] = struct.unpack("<hh", label)
                elif kind in (6, 8, 9, 10):
                    context["cell"] = struct.unpack("<I", label)[0]
                    require(context["cell"] in source.plugin.records, "unresolved cell group")
                    if cell is not None:
                        require(context["cell"] == cell, "mixed cell child groups")
                walk(start + 24, start + size, **context)
                start += size
            else:
                fid = struct.unpack_from("<I", raw, start + 12)[0]
                if signature != b"TES4":
                    require(fid not in records and fid >> 24 == 1, "duplicate form or vanilla override")
                    records.add(fid)
                    values = source.values(fid)
                    if signature == b"CELL":
                        require(world == build.NEW_WORLD, "cell outside copy worldspace")
                        if fid != build.PERSISTENT_CELL:
                            x, y = struct.unpack_from("<ii", values["XCLC"])
                            require(block == (y // 32, x // 32), "wrong exterior block")
                            require(subblock == (y // 8, x // 8), "wrong exterior subblock")
                    elif signature in (b"REFR", b"LAND", b"NAVM"):
                        require(world == build.NEW_WORLD and cell is not None, "ungrouped world content")
                        if signature == b"NAVM":
                            require(struct.unpack_from("<I", values["DATA"])[0] == cell, "NAVM cell mismatch")
                start += 24 + size
            require(start <= end, "record exceeds parent group")
        require(start == end, "group end mismatch")

    walk(0, len(raw))
    require(source.plugin.hedr_num_records == len(records) + groups, "HEDR record/group count mismatch")
    return len(records), groups


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--data", type=Path, default=Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data"))
    parser.add_argument("--espfmt", type=Path, default=build.ROOT.parent / "esp-mcp-server")
    parser.add_argument("--content", type=Path, default=build.ROOT / "content/ivanpah-copy")
    args = parser.parse_args()
    build.load_tooling(args.espfmt)
    report = json.loads((args.content / "build_report.json").read_text())
    race = report.get("race")
    added = {int(fid, 16) for fid in race["added_forms"]} if race else set()
    original = build.Source(args.data / "FalloutNV.esm")
    copy = build.Source(args.content / "IvanpahRace.esm")
    require(hashlib.sha256(original.raw).hexdigest() == report["source_sha256"], "source ESM changed")
    require(hashlib.sha256(copy.raw).hexdigest() == report["plugin_sha256"], "plugin hash mismatch")
    require(copy.plugin.masters == ["FalloutNV.esm"], "unexpected plugin masters")
    #independent reader checks record lengths and top-level signatures as well as the hierarchy below.
    exported = export_manifest(args.content / "IvanpahRace.esm")
    record_count, group_count = check_groups(copy)
    require(record_count == exported["record_count"], "readers disagree on record count")
    counts = dict(Counter(r.type for r in copy.plugin.records.values()))
    require(counts == report["record_counts"], "record counts changed")
    allowed_types = {"STAT", "NAVI", "WRLD", "CELL", "LAND", "NAVM", "REFR"}
    if race:
        allowed_types |= {"NPC_", "ACTI"}
        require(set(copy.plugin.records) >= added, "race form missing")
        for fid in copy.plugin.type_index["NPC_"]:
            require(fid in added and not {"SCRI", "PKID", "SNAM", "SPLO", "INAM", "TNAM"} & copy.values(fid).keys(),
                    "race driver retains vanilla gameplay connections")
    require(not set(counts) - allowed_types, "gameplay records copied")
    require(not set(copy.plugin.edid_index) & set(original.plugin.edid_index), "editor ID collision with vanilla")
    world = copy.values(build.NEW_WORLD)
    require(not {"WNAM", "PNAM", "XEZN", "OFST"} & world.keys(), "world inherits original data")
    for tag in ("CNAM", "NAM2", "NAM3", "NAM4", "DNAM", "INAM"):
        require(world.get(tag) == original.values(build.WORLD).get(tag), f"world environment changed: {tag}")
    for fid in copy.plugin.type_index["CELL"]:
        values = copy.values(fid)
        require(not {"XCLR", "XEZN", "XOWN"} & values.keys(), "cell retains region/quest ownership")
        if fid != build.PERSISTENT_CELL:
            require(values["XCLC"] == original.values(fid & 0xFFFFFF)["XCLC"], "cell coordinates changed")
    for fid in copy.plugin.type_index["LAND"]:
        require(copy.body(fid) == original.body(fid & 0xFFFFFF), "terrain or terrain textures changed")
    placements = 0
    allowed = {"EDID", "NAME", "XRGD", "XSCL", "XSED", "XRDS", "XRAD", "XIBS", "XHLP", "DATA", "XPRM", "XMBO"}
    for fid in copy.plugin.type_index["REFR"]:
        values = copy.values(fid)
        require(not values.keys() - allowed, "reference retains a world/gameplay link")
        base = struct.unpack("<I", values["NAME"])[0]
        base_source = copy if base >> 24 == 1 else original
        require(base in base_source.plugin.records, "unresolved base form")
        require(base_source.plugin.records[base].type not in ("NPC_", "CREA", "LVLC", "LVLN", "DOOR", "IDLM"),
                "actor, leveled actor, active door or AI marker retained")
        require("SCRI" not in base_source.values(base), "scripted base retained")
        require("XPRM" not in values or base == build.COLLISION_MARKER, "encounter trigger retained")
        if fid != build.START_MARKER and fid not in added:
            old = original.values(fid & 0xFFFFFF)
            require(values["DATA"] == old["DATA"] and values.get("XSCL") == old.get("XSCL"), "scenery moved")
            require(original.enabled(fid & 0xFFFFFF), "disabled source reference enabled")
            placements += 1
    navm_ids = set(copy.plugin.type_index["NAVM"])
    triangle_count = 0
    for fid in navm_ids:
        values = copy.values(fid)
        old = original.values(fid & 0xFFFFFF)
        require(values["NVVX"] == old["NVVX"], "navmesh vertex moved")
        require(len(values["NVTR"]) == len(old["NVTR"]), "navmesh triangle count changed")
        for pos in range(0, len(values["NVTR"]), 16):
            require(values["NVTR"][pos:pos + 6] == old["NVTR"][pos:pos + 6], "navmesh triangle geometry changed")
            triangle_count += 1
        require(not values.get("NVDP"), "navmesh retains a vanilla door link")
        for _, target, _ in struct.iter_unpack("<IIH", values.get("NVEX", b"")):
            require(target in navm_ids, "navmesh link leaves copied world")
    navcheck = json.loads((args.content / "navmesh_validation.json").read_text())
    require(navcheck["success"] and navcheck["issues"] == 0, "independent navmesh validation failed")
    excluded = {int(item["form"], 16) for item in report["excluded"]}
    require(not {fid & 0xFFFFFF for fid in copy.plugin.records} & excluded, "excluded form copied")
    actor_counts = Counter(original.plugin.records[fid].type for fid in excluded
                           if original.plugin.records[fid].type in ("ACHR", "ACRE"))
    require(dict(actor_counts) == report["removed_actors"], "actor exclusion count mismatch")
    from pyffi.formats.nif import NifFormat
    if race:
        route = args.content / race["route"]
        require(hashlib.sha256(route.read_bytes()).hexdigest() == race["route_sha256"], "race route hash mismatch")
        if "finish_scenery" in race:
            finish = int(race["finish_scenery"], 16)
            record = copy.plugin.records[finish]
            require(not record.flags & (build.DELETED | build.DISABLED), "vanilla finish is hidden")
            pose = struct.unpack("<6f", copy.values(finish)["DATA"])
            rows = [line.split() for line in route.read_text().splitlines()]
            forms = next(row[1:] for row in rows if row[0] == "forms")
            graphics = [row[1:] for row in rows if row[0] == "graphics"]
            require(int(forms[2], 16) == 0 and [int(v, 16) for v in graphics[0]] == [0, 0],
                    "finish still has race-owned graphics")
            require(all(finish != int(v, 16) | 0x01000000 for pair in graphics for v in pair),
                    "race graphics own the vanilla banner")
            gate = list(map(float, next(row[1:] for row in rows if row[0] == "gate")))
            require(abs(gate[1]-pose[0]) < .01 and abs(gate[2]-pose[1]) < .01,
                    "finish trigger is not under the banner")
            require(abs(gate[4]+math.cos(pose[5])) < .0001 and abs(gate[5]-math.sin(pose[5])) < .0001,
                    "finish trigger faces away from the starting straight")
            require(gate[6] == race["finish_half_width"] == 300, "finish extends past the banner opening")
            require(not (args.content / "meshes/drivables/ivanpah_buggy/finish.nif").exists(), "artificial finish mesh remains")
            require(not {"IVCopyRaceFinish", "IVCopyRaceGate000", "IVCopyRaceGate001"} & set(copy.plugin.edid_index),
                    "artificial finish records remain")
        for name, checksum in race["assets"].items():
            data = (args.content / name).read_bytes()
            require(hashlib.sha256(data).hexdigest() == checksum, "race asset hash mismatch")
            if name.endswith(".nif"):
                nif = NifFormat.Data()
                nif.read(io.BytesIO(data))
                require(nif.roots and not any(isinstance(node, NifFormat.bhkCollisionObject)
                                              for node in nif.get_global_iterator()), "checkpoint has physical collision")
    archives = {}
    nifs = 0
    textures = 0
    for entry in report["lod_assets"]:
        name = entry["path"]
        data = (args.content / name).read_bytes()
        require(hashlib.sha256(data).hexdigest() == entry["sha256"], f"LOD hash mismatch: {name}")
        if entry["archive"] not in archives:
            archives[entry["archive"]] = BSAReader(str(args.data / entry["archive"]))
        vanilla = archives[entry["archive"]].extract(entry["source_path"])
        require(hashlib.sha256(vanilla).hexdigest() == entry["source_sha256"], "source asset hash mismatch")
        if name.endswith(".nif"):
            require(len(data) == len(vanilla), "LOD binary length changed")
            offsets = [match.span() for match in re.finditer(b"wastelandnv", vanilla, flags=re.IGNORECASE)]
            previous = 0
            for start, end in offsets:
                require(data[previous:start] == vanilla[previous:start], "LOD geometry changed")
                require(data[start:end].lower() == build.EDID.lower().encode(), "LOD texture path not renamed")
                previous = end
            require(data[previous:] == vanilla[previous:], "LOD geometry changed")
            nif = NifFormat.Data()
            nif.read(io.BytesIO(data))
            require(nif.roots, "LOD has no scene root")
            nifs += 1
            if nifs % 50 == 0:
                print(f"checked {nifs} LOD meshes", flush=True)
        else:
            require(data == vanilla, "LOD texture/settings changed")
            if name.endswith(".dds"):
                require(data[:4] == b"DDS " and len(data) > 128, "invalid DDS")
                textures += 1
    result = {
        "success": True, "plugin_sha256": report["plugin_sha256"],
        "records": record_count, "groups": group_count,
        "exact_terrain_cells": counts["LAND"], "unchanged_scenery_placements": placements,
        "actor_placements": 0, "removed_actors": dict(actor_counts),
        "original_world_reference_links": 0, "navmesh_issues": navcheck["issues"],
        "unchanged_navmesh_triangles": triangle_count, "parsed_lod_meshes": nifs,
        "unchanged_lod_textures": textures, "game_run": False,
    }
    (args.content / "validation.json").write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
