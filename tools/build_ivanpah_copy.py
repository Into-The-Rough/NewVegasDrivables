#!/usr/bin/env python3
import argparse
import hashlib
import json
import math
import re
import struct
import subprocess
import sys
import zlib
from collections import Counter, defaultdict
from pathlib import Path

from bsa_archive import BSAReader


ROOT = Path(__file__).resolve().parents[1]
WORLD = 0x000DA726
TRACK_CELL = 0x000E1A4A
NEW_WORLD = 0x01000800
PERSISTENT_CELL = 0x01000801
START_MARKER = 0x01000802
NEW_NAVI = 0x01000803
EDID = "IvanpahRace"
BOUNDS = (-19, -27, -8, -16)
CELL_SIZE = 4096
DELETED = 0x20
PERSISTENT = 0x400
DISABLED = 0x800
COMPRESSED = 0x40000
COLLISION_MARKER = 0x21
COC_MARKER = 0x32
REF_FIELDS = {"NAME", "XRGD", "XSCL", "XSED", "XRDS", "XRAD", "XIBS", "XHLP", "DATA"}
CELL_FIELDS = {"DATA", "XCLC", "XCLL", "LTMP", "LNAM", "XCLW", "XNAM", "XCAS", "XCWT", "XCCM", "XCIM"}


def own(fid):
    if not 0x800 < fid < 0x01000000:
        raise ValueError(f"unexpected source form {fid:08X}")
    return fid | 0x01000000


def u32(value):
    return struct.pack("<I", value)


def zstring(value):
    return value.encode("ascii") + b"\0"


def in_bounds(x, y):
    return BOUNDS[0] <= x <= BOUNDS[2] and BOUNDS[1] <= y <= BOUNDS[3]


def load_tooling(path):
    sys.path.insert(0, str(path))
    global PluginFile, record, grup, sub, order_plugin_groups
    from espfmt.parser import PluginFile
    from espfmt.records import record, grup, sub, order_plugin_groups


def encode(fields):
    result = bytearray()
    for tag, data in fields:
        if len(data) > 65535:
            result += sub(b"XXXX", u32(len(data))) + tag.encode("ascii") + b"\0\0" + data
        else:
            result += sub(tag.encode("ascii"), data)
    return bytes(result)


class Source:
    def __init__(self, path):
        self.plugin = PluginFile(str(path))
        self.raw = path.read_bytes()
        self.cache = {}

    def body(self, fid):
        r = self.plugin.records[fid]
        body = self.raw[r.offset + 24:r.offset + 24 + r.data_size]
        if r.flags & COMPRESSED:
            body = zlib.decompress(body[4:])
        return body

    def fields(self, fid):
        if fid not in self.cache:
            self.cache[fid] = [(s.type, s.data) for s in self.plugin._parse_subrecords(self.body(fid))]
        return self.cache[fid]

    def values(self, fid):
        return dict(self.fields(fid))

    def enabled(self, fid, visited=()):
        if fid in visited:
            raise ValueError(f"enable-parent cycle at {fid:08X}")
        r = self.plugin.records.get(fid)
        if r is None:
            raise ValueError(f"unresolved enable parent {fid:08X}")
        d = self.values(fid)
        if "XESP" in d:
            parent, flags = struct.unpack("<II", d["XESP"])
            return self.enabled(parent, (*visited, fid)) != bool(flags & 1)
        return not r.flags & (DELETED | DISABLED)


def collect(source):
    p = source.plugin
    cells = {}
    refs = defaultdict(list)
    actors = []
    for fid in p.worldspace_cells[WORLD]:
        r = p.records[fid]
        d = source.values(fid)
        if r.flags & PERSISTENT:
            for child in p.cell_children[fid]:
                q = source.values(child)
                if p.records[child].type not in ("REFR", "ACHR", "ACRE") or "DATA" not in q:
                    continue
                x, y = struct.unpack_from("<ff", q["DATA"])
                grid = (math.floor(x / CELL_SIZE), math.floor(y / CELL_SIZE))
                if in_bounds(*grid):
                    if p.records[child].type == "REFR":
                        refs[grid].append(child)
                    else:
                        actors.append(child)
            continue
        grid = struct.unpack_from("<ii", d["XCLC"])
        if not in_bounds(*grid):
            continue
        cells[fid] = grid
        for child in p.cell_children[fid]:
            sig = p.records[child].type
            if sig == "REFR":
                refs[grid].append(child)
            elif sig in ("ACHR", "ACRE"):
                actors.append(child)
    expected = (BOUNDS[2] - BOUNDS[0] + 1) * (BOUNDS[3] - BOUNDS[1] + 1)
    if len(cells) != expected or TRACK_CELL not in cells:
        raise ValueError("source does not contain the full Ivanpah cell rectangle")
    lands = {}
    for offset, size, kind, label in p.grup_offsets:
        cell = struct.unpack("<I", label)[0]
        if kind != 9 or cell not in cells:
            continue
        pos = offset + 24
        while pos < offset + size:
            sig = source.raw[pos:pos + 4]
            length = struct.unpack_from("<I", source.raw, pos + 4)[0]
            if sig == b"LAND":
                if cell in lands:
                    raise ValueError("duplicate LAND")
                lands[cell] = struct.unpack_from("<I", source.raw, pos + 12)[0]
            pos += length if sig == b"GRUP" else 24 + length
        if pos != offset + size:
            raise ValueError("invalid source cell group")
    if set(lands) != set(cells):
        raise ValueError("missing LAND in copied rectangle")
    navms = {fid: cell for cell in cells for fid in p.cell_children[cell]
             if p.records[fid].type == "NAVM" and not p.records[fid].flags & DELETED}
    return cells, refs, actors, lands, navms


def clone_navm(source, fid, cell, selected):
    fields = source.fields(fid)
    values = dict(fields)
    links = list(struct.iter_unpack("<IIH", values.get("NVEX", b"")))
    kept = {index: link for index, link in enumerate(links) if link[1] in selected}
    indices = {old: new for new, old in enumerate(kept)}
    triangles = bytearray(values["NVTR"])
    for offset in range(0, len(triangles), 16):
        flags = struct.unpack_from("<H", triangles, offset + 12)[0]
        for slot in range(3):
            if not flags & (1 << slot):
                continue
            edge = struct.unpack_from("<h", triangles, offset + 6 + slot * 2)[0]
            if not 0 <= edge < len(links):
                raise ValueError(f"invalid source navmesh edge {fid:08X}")
            struct.pack_into("<h", triangles, offset + 6 + slot * 2, indices.get(edge, -1))
            if edge not in indices:
                flags &= ~(1 << slot)
        struct.pack_into("<H", triangles, offset + 12, flags)
    header = list(struct.unpack("<6I", values["DATA"]))
    header[0], header[3], header[5] = own(cell), len(kept), 0
    replacements = {
        "DATA": struct.pack("<6I", *header),
        "NVTR": bytes(triangles),
        "NVEX": b"".join(struct.pack("<IIH", flags, own(target), tri) for flags, target, tri in kept.values()),
    }
    body = encode([(tag, replacements.get(tag, data)) for tag, data in fields if tag != "NVDP"])
    return body, sorted({own(link[1]) for link in kept.values()}), len(links) - len(kept)


def clone_navi(source, navms, connections):
    bodies = []
    found = set()
    versions = set()
    for fid in source.plugin.type_index["NAVI"]:
        for tag, data in source.fields(fid):
            if tag == "NVER":
                versions.add(data)
            elif tag == "NVMI":
                target = struct.unpack_from("<I", data, 4)[0]
                if target in navms:
                    bodies.append(("NVMI", data[:4] + u32(own(target)) + u32(NEW_WORLD) + data[12:]))
                    found.add(target)
    if found != set(navms) or len(versions) != 1:
        raise ValueError("source NAVI does not cover selected navmeshes")
    fields = [("EDID", zstring(f"NAVI_WORLD_{NEW_WORLD:08X}")), ("NVER", versions.pop())]
    fields += bodies
    for fid in sorted(navms):
        links = connections[fid]
        fields.append(("NVCI", u32(own(fid)) + u32(len(links)) + b"".join(map(u32, links)) + u32(0) + u32(0)))
    return encode(fields)


def build_plugin(source, output):
    p = source.plugin
    cells, refs, actors, lands, navms = collect(source)
    emitted = {}
    mappings = {}
    skipped = []
    static_bases = {}
    removed_links = Counter()

    def emit(tag, fid, body, flags=0, original=None):
        if fid in emitted:
            raise ValueError(f"duplicate new form {fid:08X}")
        emitted[fid] = tag
        if original is not None:
            mappings[f"{original:08X}"] = f"{fid:08X}"
        return record(tag, fid, body, flags)

    def skip(fid, reason):
        skipped.append({"form": f"{fid:08X}", "type": p.records[fid].type,
                        "editor_id": p.records[fid].edid, "reason": reason})

    def clone_ref(fid):
        r = p.records[fid]
        values = source.values(fid)
        base = struct.unpack("<I", values["NAME"])[0]
        b = p.records[base]
        bd = source.values(base)
        reason = None
        if r.flags & DELETED:
            reason = "deleted"
        elif base != COLLISION_MARKER and (base < 0x800 or b.type == "IDLM"):
            reason = "editor/AI marker"
        elif base != COLLISION_MARKER and "XPRM" in values:
            reason = "trigger primitive"
        elif "MODL" not in bd and b.type not in ("SOUN", "LIGH") and base != COLLISION_MARKER:
            reason = "invisible controller"
        elif not source.enabled(fid):
            reason = "disabled in source initial state"
        if reason:
            skip(fid, reason)
            return b""
        new_base = base
        if "SCRI" in bd or b.type == "DOOR":
            new_base = own(base)
            if base not in static_bases:
                fields = [("EDID", zstring(f"IVCopyScenery{base:08X}"))]
                fields += [(tag, data) for tag, data in source.fields(base)
                           if tag in ("OBND", "MODL", "MODT", "MODS", "MODD")]
                static_bases[base] = emit("STAT", new_base, encode(fields), original=base)
        fields = []
        for tag, data in source.fields(fid):
            if tag == "EDID":
                fields.append((tag, zstring(f"IVCopyRef{fid:08X}")))
            elif tag == "NAME":
                fields.append((tag, u32(new_base)))
            elif tag in REF_FIELDS or (base == COLLISION_MARKER and tag in ("XPRM", "XMBO")):
                fields.append((tag, data))
            else:
                removed_links[tag] += 1
        flags = r.flags & ~(COMPRESSED | PERSISTENT | DISABLED | DELETED)
        return emit("REFR", own(fid), encode(fields), flags, fid)

    for fid in actors:
        skip(fid, "NPC/creature placement")
    nav_bodies = {}
    connections = {}
    boundary_links = 0
    for fid, cell in navms.items():
        body, connections[fid], removed = clone_navm(source, fid, cell, navms)
        nav_bodies[fid] = emit("NAVM", own(fid), body, original=fid)
        boundary_links += removed
    navi = emit("NAVI", NEW_NAVI, clone_navi(source, navms, connections))
    blocks = defaultdict(lambda: defaultdict(list))
    for cell, (x, y) in sorted(cells.items(), key=lambda item: (item[1][1], item[1][0])):
        name = "IVCopyStart" if cell == TRACK_CELL else f"IVCopyCell{x}_{y}".replace("-", "m")
        fields = [("EDID", zstring(name))]
        fields += [(tag, data) for tag, data in source.fields(cell) if tag in CELL_FIELDS]
        cell_record = emit("CELL", own(cell), encode(fields), original=cell)
        children = emit("LAND", own(lands[cell]), source.body(lands[cell]), original=lands[cell])
        children += b"".join(nav_bodies[fid] for fid in navms if navms[fid] == cell)
        children += b"".join(clone_ref(fid) for fid in sorted(refs[(x, y)]))
        if cell == TRACK_CELL:
            pose = source.values(0x00153402)["DATA"]
            children += emit("REFR", START_MARKER, encode([
                ("EDID", zstring("IVCopyArrival")), ("NAME", u32(COC_MARKER)), ("DATA", pose)]))
        cell_record += grup(6, u32(own(cell)), grup(9, u32(own(cell)), children))
        blocks[(y // 32, x // 32)][(y // 8, x // 8)].append(cell_record)
    world_fields = []
    for tag, data in source.fields(WORLD):
        if tag in ("OFST", "WNAM", "PNAM"):
            continue
        if tag == "EDID":
            data = zstring(EDID)
        elif tag == "FULL":
            data = zstring("Ivanpah Race Track")
        world_fields.append((tag, data))
    world = emit("WRLD", NEW_WORLD, encode(world_fields), original=WORLD)
    persistent = emit("CELL", PERSISTENT_CELL, encode([
        ("DATA", b"\x02"), ("XCLC", struct.pack("<iii", 0, 0, 0)),
        ("LTMP", u32(0)), ("LNAM", u32(0x9F)), ("XCLW", b"\xff\xff\x7f\x7f"),
        ("XNAM", b"\0"), ("XCAS", u32(0x00113D62))]), PERSISTENT)
    exterior = b"".join(grup(4, struct.pack("<hh", *block), b"".join(
        grup(5, struct.pack("<hh", *subblock), b"".join(content))
        for subblock, content in sorted(subblocks.items()))) for block, subblocks in sorted(blocks.items()))
    groups = grup(0, b"STAT", b"".join(static_bases.values())) if static_bases else b""
    groups += grup(0, b"NAVI", navi) + grup(0, b"WRLD", world + grup(1, u32(NEW_WORLD), persistent + exterior))
    group_count = 0

    def count_groups(data, start, end):
        nonlocal group_count
        while start < end:
            size = struct.unpack_from("<I", data, start + 4)[0]
            if data[start:start + 4] == b"GRUP":
                group_count += 1
                count_groups(data, start + 24, start + size)
                start += size
            else:
                start += 24 + size
        if start != end:
            raise ValueError("group size mismatch")

    count_groups(groups, 0, len(groups))
    header = encode([
        ("HEDR", struct.pack("<fII", 1.34, len(emitted) + group_count, (max(emitted) & 0xFFFFFF) + 1)),
        ("CNAM", zstring("Drivables")),
        ("SNAM", zstring("Separate vanilla Ivanpah scenery copy, without actors or encounter triggers.")),
        ("MAST", zstring("FalloutNV.esm")), ("DATA", b"\0" * 8)])
    plugin = bytes(order_plugin_groups(record("TES4", 0, header, 1) + groups))
    output.write_bytes(plugin)
    return {
        "source_sha256": hashlib.sha256(source.raw).hexdigest(),
        "plugin_sha256": hashlib.sha256(plugin).hexdigest(),
        "worldspace": EDID, "worldspace_form": f"{NEW_WORLD:08X}", "entry_cell": "IVCopyStart",
        "cell_bounds_inclusive": list(BOUNDS), "record_counts": dict(Counter(emitted.values())),
        "removed_actors": dict(Counter(p.records[fid].type for fid in actors)),
        "removed_reference_fields": dict(removed_links), "removed_boundary_navmesh_links": boundary_links,
        "inert_scenery_bases": [f"{fid:08X}" for fid in sorted(static_bases)],
        "form_mapping": dict(sorted(mappings.items())), "excluded": skipped,
        "cells": {f"{fid:08X}": list(grid) for fid, grid in sorted(cells.items())},
    }


def copy_lod(data_dir, output):
    entries = []
    for archive_name in ("Fallout - Meshes.bsa", "Fallout - Textures2.bsa", "Fallout - Misc.bsa"):
        archive = BSAReader(str(data_dir / archive_name))
        for name in sorted(archive.files):
            if "\\wastelandnv\\" not in name and name != "lodsettings\\wastelandnv.dlodsettings":
                continue
            tile = re.search(r"level(\d+)\.x(-?\d+)\.y(-?\d+)", name)
            if tile:
                level, x, y = map(int, tile.groups())
                #sixteen cells of detailed backdrop, plus the complete coarse horizon.
                if level < 32 and not (x <= BOUNDS[2] + 16 and x + level > BOUNDS[0] - 16
                                      and y <= BOUNDS[3] + 16 and y + level > BOUNDS[1] - 16):
                    continue
            original = archive.extract(name)
            data = original
            if name.endswith(".nif"):
                if len(EDID) != len("WastelandNV"):
                    raise ValueError("LOD string replacement must preserve byte lengths")
                data = re.sub(b"wastelandnv", lambda _: EDID.lower().encode("ascii"), data, flags=re.IGNORECASE)
            relative = name.replace("wastelandnv", EDID.lower()).replace("\\", "/")
            path = output / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
            entries.append({"path": relative, "archive": archive_name, "source_path": name,
                            "source_sha256": hashlib.sha256(original).hexdigest(),
                            "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data)})
    return entries


def tool_path(path):
    path = path.resolve()
    if sys.platform == "win32":
        return str(path)
    return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


def repair_navmesh(raw_plugin, plugin, navmesh_tool, output):
    subprocess.run([str(navmesh_tool), "--repair-navm", tool_path(raw_plugin), tool_path(plugin),
                    "--json-report", tool_path(output / "navmesh_repair.json")], check=True)
    #the navmesh writer appends an empty top-level NAVM group; exterior NAVM belong under CELL.
    parsed = PluginFile(str(plugin))
    repaired = bytearray(plugin.read_bytes())
    removed = 0
    for offset, size, kind, label in sorted(parsed.grup_offsets, reverse=True):
        if kind == 0 and label == b"NAVM":
            if size != 24:
                raise ValueError("navmesh writer produced loose NAVM records")
            del repaired[offset:offset+size]
            removed += 1
    struct.pack_into("<I", repaired, parsed._hedr_offset + 4, len(parsed.records) + len(parsed.grup_offsets)-removed)
    plugin.write_bytes(repaired)
    subprocess.run([str(navmesh_tool), "--validate-navm", tool_path(plugin),
                    "--json-report", tool_path(output / "navmesh_validation.json")], check=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--data", type=Path, default=Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data"))
    parser.add_argument("--espfmt", type=Path, default=ROOT.parent / "esp-mcp-server")
    parser.add_argument("--output", type=Path, default=ROOT / "content/ivanpah-copy")
    parser.add_argument("--navmesh-tool", type=Path, default=ROOT.parent / "FNVNavmeshGen/Release/FNVNavmeshGen.exe")
    args = parser.parse_args()
    load_tooling(args.espfmt)
    args.output.mkdir(parents=True, exist_ok=True)
    staging = ROOT / "build/ivanpah-copy"
    staging.mkdir(parents=True, exist_ok=True)
    source = Source(args.data / "FalloutNV.esm")
    raw_plugin = staging / "IvanpahRace.esm"
    plugin = args.output / "IvanpahRace.esm"
    report = build_plugin(source, raw_plugin)
    report["before_navmesh_repair_sha256"] = report.pop("plugin_sha256")
    repair_navmesh(raw_plugin, plugin, args.navmesh_tool, args.output)
    report["plugin_sha256"] = hashlib.sha256(plugin.read_bytes()).hexdigest()
    print(json.dumps({key: value for key, value in report.items() if key not in ("form_mapping", "excluded", "cells")}), flush=True)
    report["lod_assets"] = copy_lod(args.data, args.output)
    (args.output / "build_report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"wrote {len(report['lod_assets'])} LOD files and IvanpahRace.esm to {args.output}")


if __name__ == "__main__":
    main()
