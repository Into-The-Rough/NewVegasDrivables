#!/usr/bin/env python3
#copies a vanilla worldspace, or a cell rectangle of one, into a standalone esm without its
#actors, doors or triggers, then adds the ghoul horde: a director quest that keeps a rising
#number of ferals alive around the player and ghoul clones whose own script removes the
#corpse. Build: python3 tools/build_horde_arena.py --arena drivein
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
from repair_horde_scripts import own_script

ROOT = Path(__file__).resolve().parents[1]
COMPILER = ROOT.parent / "dialogue-editor"
sys.path.insert(0, str(COMPILER))
from script_compiler import ScriptCompiler, load_opcodes

WASTELAND = 0x000DA726
#a weather from another plugin is cloned into the arena with its image spaces and sky
#textures, so the arena never takes that plugin as a master
DIVIDE = dict(plugin="LonesomeRoad.esm", archive="LonesomeRoad - Main.bsa", form=0x01002CE5)
#lod strings are patched inside the vanilla nifs, so an arena edid must match its
#source worldspace name in length. bounds None copies the whole worldspace, focus
#is the cell whose open navmesh takes the arrival marker
ARENAS = {
    "boulder": dict(source=0x0014C723, lod="bouldercityworld", edid="BoulderCityHorde",
                    full="Boulder City Horde", prefix="BCH", bounds=None, focus=None,
                    folder="boulder-city-horde", mod="Boulder City Horde", weather=DIVIDE),
    "drivein": dict(source=WASTELAND, lod="wastelandnv", edid="MojaveHorde",
                    full="Mojave Drive-in Horde", prefix="MDH", bounds=(-15, -32, -4, -21),
                    focus=(-9, -26), folder="drivein-horde", mod="Mojave Drive-in Horde", weather=DIVIDE),
}
#the arena climate is the vanilla default climate with its weather list replaced by one
#permanent weather, so the sky stays the arena's own whatever the hour
DEFAULT_CLIMATE = 0x0008809B
NEW_WORLD = 0x01000800
PERSISTENT_CELL = 0x01000801
START_MARKER = 0x01000802
TRAVEL_MARKER = 0x01000804
NEW_NAVI = 0x01000803
HORDE_BASE = 0x01000900
CELL_SIZE = 4096
DELETED = 0x20
PERSISTENT = 0x400
DISABLED = 0x800
COMPRESSED = 0x40000
COLLISION_MARKER = 0x21
COC_MARKER = 0x32
XMARKER = 0x3B
REF_FIELDS = {"NAME", "XRGD", "XSCL", "XSED", "XRDS", "XRAD", "XIBS", "XHLP", "DATA"}
CELL_FIELDS = {"DATA", "XCLC", "XCLL", "LTMP", "LNAM", "XCLW", "XNAM", "XCAS", "XCWT", "XCCM", "XCIM"}
SPAWN_COUNT = 12
#statics placed outside a rectangle whose bounds reach this far into it ride along as
#persistent refs, otherwise cliffs and road ramps at the edge show as lod only
REACH_TYPES = ("STAT", "SCOL")
REACH_RADIUS = 512.0
SPAWN_NEAR, SPAWN_FAR = 900.0, 3200.0
#vanilla feral tiers cloned as the horde pool, the glowing one enters once for weight
GHOULS = [
    ("VCrTier1FeralGhoul1A", 0x00167ECC, 2), ("VCrTier1FeralGhoul1B", 0x00167ECD, 2),
    ("VCrTier2FeralGhoul2A", 0x00167ECE, 2), ("VCrTier2FeralGhoul2B", 0x00167ECF, 2),
    ("VCrTier4FeralGhoul4A", 0x00167ED7, 1), ("VCrTier3FeralGhoulGlowingOne", 0x00167ED0, 1),
]
GLOBALS = [
    ("Active", "s", 1), ("Alive", "s", 0), ("Kills", "s", 0), ("Wave", "s", 0),
    ("TargetMin", "s", 40), ("TargetMax", "s", 60), ("WaveSeconds", "f", 45), ("CorpseSeconds", "f", 6),
    ("SpawnNear", "f", 500), ("SpawnFar", "f", 900), ("RecycleDistance", "f", 2500),
    ("ImpostorCount", "s", 2000), ("RingDistance", "f", 1200), ("ImpostorSpeed", "f", 330),
]

DIRECTOR_SCRIPT = """scn {P}DirectorScript

int iTarget
int iDir
int iDist
float fWaveTime
ref rGhoul

Begin GameMode
	if {P}Active != 1
		return
	endif
	if player.GetInWorldspace {world} == 0
		return
	endif
	set fWaveTime to fWaveTime + GetSecondsPassed
	set {P}Wave to fWaveTime / {P}WaveSeconds
	set iTarget to {P}TargetMin + {P}Wave * 5
	if iTarget > {P}TargetMax
		set iTarget to {P}TargetMax
	endif
	if {P}Alive >= iTarget
		return
	endif
	set iDir to GetRandomPercent * 4 / 100
	set iDist to {P}SpawnNear + GetRandomPercent * ({P}SpawnFar - {P}SpawnNear) / 100
	set rGhoul to player.PlaceAtMe {P}Ghouls 1 iDist iDir
	set {P}Alive to {P}Alive + 1
End
"""

GHOUL_SCRIPT = """scn {P}GhoulScript

int iState
float fTimer
float fHunt

Begin OnDeath
	set {P}Alive to {P}Alive - 1
	set {P}Kills to {P}Kills + 1
	set iState to 1
End

Begin GameMode
	if iState == 0
		set fHunt to fHunt + GetSecondsPassed
		if fHunt > 3
			set fHunt to 0
			if IsInCombat == 0
				StartCombat player
			endif
		endif
	elseif iState == 1
		set fTimer to fTimer + GetSecondsPassed
		if fTimer > {P}CorpseSeconds || (fTimer > 1.5 && GetDistance player > 1500)
			Disable 0
			set iState to 2
		endif
	elseif iState == 2
		MarkForDelete
		set iState to 3
	endif
End
"""


def own(fid):
    if not 0x800 < fid < 0x01000000:
        raise ValueError(f"unexpected source form {fid:08X}")
    return fid | 0x01000000


def u32(value):
    return struct.pack("<I", value)


def zstring(value):
    return value.encode("ascii") + b"\0"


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


def collect(source, arena):
    p = source.plugin
    bounds = arena["bounds"]

    def inside(grid):
        return bounds is None or (bounds[0] <= grid[0] <= bounds[2] and bounds[1] <= grid[1] <= bounds[3])

    cells = {}
    refs = defaultdict(list)
    actors = []
    persistent_cell = None
    for fid in p.worldspace_cells[arena["source"]]:
        r = p.records[fid]
        if r.flags & PERSISTENT:
            persistent_cell = fid
            continue
        grid = struct.unpack_from("<ii", source.values(fid)["XCLC"])
        if inside(grid):
            cells[fid] = grid
    if not cells or persistent_cell is None:
        raise ValueError("source selection has no exterior cells or no persistent cell")
    if bounds is not None:
        expected = (bounds[2] - bounds[0] + 1) * (bounds[3] - bounds[1] + 1)
        if len(cells) != expected:
            raise ValueError(f"source holds {len(cells)} of the {expected} cells in the rectangle")
    else:
        bounds = (min(g[0] for g in cells.values()), min(g[1] for g in cells.values()),
                  max(g[0] for g in cells.values()), max(g[1] for g in cells.values()))
    grids = set(cells.values())
    for child in p.cell_children[persistent_cell]:
        q = source.values(child)
        if p.records[child].type not in ("REFR", "ACHR", "ACRE") or "DATA" not in q:
            continue
        x, y = struct.unpack_from("<ff", q["DATA"])
        grid = (math.floor(x / CELL_SIZE), math.floor(y / CELL_SIZE))
        if grid not in grids:
            continue
        if p.records[child].type == "REFR":
            refs[grid].append(child)
        else:
            actors.append(child)
    for fid, grid in cells.items():
        for child in p.cell_children[fid]:
            sig = p.records[child].type
            if sig == "REFR":
                refs[grid].append(child)
            elif sig in ("ACHR", "ACRE"):
                actors.append(child)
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
    reaching = []
    if arena["bounds"] is not None:
        x0, y0 = bounds[0] * CELL_SIZE, bounds[1] * CELL_SIZE
        x1, y1 = (bounds[2] + 1) * CELL_SIZE, (bounds[3] + 1) * CELL_SIZE
        for fid in p.worldspace_cells[arena["source"]]:
            r = p.records[fid]
            if not r.flags & PERSISTENT:
                grid = struct.unpack_from("<ii", source.values(fid)["XCLC"])
                if inside(grid) or not (bounds[0] - 8 <= grid[0] <= bounds[2] + 8
                                        and bounds[1] - 8 <= grid[1] <= bounds[3] + 8):
                    continue
            for child in p.cell_children[fid]:
                rr = p.records[child]
                if rr.type != "REFR" or rr.flags & DELETED:
                    continue
                q = source.values(child)
                if "DATA" not in q:
                    continue
                x, y = struct.unpack_from("<ff", q["DATA"])
                if inside((math.floor(x / CELL_SIZE), math.floor(y / CELL_SIZE))):
                    continue
                base = struct.unpack("<I", q["NAME"])[0]
                if base not in p.records or p.records[base].type not in REACH_TYPES:
                    continue
                bd = source.values(base)
                if "OBND" not in bd:
                    continue
                extent = max(abs(v) for v in struct.unpack("<6h", bd["OBND"]))
                if "XSCL" in q:
                    extent *= struct.unpack("<f", q["XSCL"])[0]
                if extent < REACH_RADIUS:
                    continue
                if math.hypot(max(x0 - x, 0, x - x1), max(y0 - y, 0, y - y1)) < extent:
                    reaching.append(child)
    #edge cells of a small worldspace carry no LAND, the world default height stands in
    landless = sorted(cells[fid] for fid in cells if fid not in lands)
    navms = {fid: cell for cell in cells for fid in p.cell_children[cell]
             if p.records[fid].type == "NAVM" and not p.records[fid].flags & DELETED}
    return cells, refs, actors, lands, navms, persistent_cell, bounds, landless, reaching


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


def navmesh_triangles(source, navms):
    triangles = []
    for fid in navms:
        values = source.values(fid)
        verts = list(struct.iter_unpack("<fff", values["NVVX"]))
        data = values["NVTR"]
        for offset in range(0, len(data), 16):
            a, b, c = struct.unpack_from("<HHH", data, offset)
            if max(a, b, c) >= len(verts):
                raise ValueError(f"navmesh {fid:08X} triangle vertex out of range")
            pa, pb, pc = verts[a], verts[b], verts[c]
            cx = (pa[0] + pb[0] + pc[0]) / 3
            cy = (pa[1] + pb[1] + pc[1]) / 3
            cz = (pa[2] + pb[2] + pc[2]) / 3
            area = abs((pb[0] - pa[0]) * (pc[1] - pa[1]) - (pc[0] - pa[0]) * (pb[1] - pa[1])) / 2
            triangles.append((area, cx, cy, cz))
    if not triangles:
        raise ValueError("no navmesh triangles in the copied selection")
    return triangles


#the arrival sits on a large open triangle near the focus point (the focus cell centre,
#or the walkable centroid), the spawn ring takes the largest open triangle in each
#bearing sector of a distance band around it
def choose_points(triangles, focus):
    if focus is None:
        total = sum(t[0] for t in triangles)
        cx = sum(t[0] * t[1] for t in triangles) / total
        cy = sum(t[0] * t[2] for t in triangles) / total
    else:
        cx, cy = (focus[0] + 0.5) * CELL_SIZE, (focus[1] + 0.5) * CELL_SIZE
    large = sorted(triangles, reverse=True)[:max(1, len(triangles) // 10)]
    arrival = min(large, key=lambda t: (t[1] - cx) ** 2 + (t[2] - cy) ** 2)
    spawns = []
    for sector in range(SPAWN_COUNT):
        lo = sector * 2 * math.pi / SPAWN_COUNT - math.pi
        hi = lo + 2 * math.pi / SPAWN_COUNT
        best = None
        for band in (1.0, 1.5, 2.5):
            for t in triangles:
                dx, dy = t[1] - arrival[1], t[2] - arrival[2]
                dist = math.hypot(dx, dy)
                if not SPAWN_NEAR <= dist <= SPAWN_FAR * band:
                    continue
                if not lo <= math.atan2(dy, dx) < hi:
                    continue
                if best is None or t[0] > best[0]:
                    best = t
            if best:
                break
        if best:
            spawns.append(best)
    if len(spawns) < 6:
        raise ValueError(f"only {len(spawns)} spawn sectors found navmesh")
    return arrival, spawns


def compile_script(source_text, script_type, resolve):
    compiler = ScriptCompiler(load_opcodes(), resolve)
    result = compiler.compile_full(source_text)
    built = ScriptCompiler.build_full_subrecords(result, script_type=script_type)
    unused, ref_count, size, var_count, kind, flags = struct.unpack("<IIIIHH", dict(built)["SCHR"])
    print(f"script {result.script_name}: {var_count} variables, {size} bytes bytecode, {ref_count} refs, type {kind}")
    return encode([(tag, data) for tag, data in built])


#a global read inside an expression must carry the G token, the compiler emits a plain
#object token when the resolver reports no record type
def check_global_tokens(scpt_body, global_ids):
    pos = 0
    refs = []
    scda = b""
    while pos < len(scpt_body):
        tag = scpt_body[pos:pos + 4].decode("ascii")
        size = struct.unpack_from("<H", scpt_body, pos + 4)[0]
        data = scpt_body[pos + 6:pos + 6 + size]
        if tag in ("SCRV", "SCRO"):
            refs.append((tag, struct.unpack("<I", data)[0]))
        elif tag == "SCDA":
            scda = data
        pos += 6 + size
    pos = 0
    while pos < len(scda):
        op, length = struct.unpack_from("<HH", scda, pos)
        data = scda[pos + 4:pos + 4 + length]
        if op in (0x15, 0x16, 0x18):
            for match in re.finditer(rb" Z(..)", data, re.DOTALL):
                index = struct.unpack("<H", match.group(1))[0]
                if 1 <= index <= len(refs) and refs[index - 1][0] == "SCRO" \
                        and refs[index - 1][1] in global_ids:
                    raise ValueError(f"global {refs[index - 1][1]:08X} compiled as an object token")
        pos += 4 + length


#the weather's own-plugin image spaces come along as clones, vanilla references stay
def clone_weather(spec, prefix, allocate, emit, horde, textures):
    donor = Source(DATA_DIR / spec["plugin"])
    clones = {}
    fields = []
    for tag, data in donor.fields(spec["form"]):
        if tag == "EDID":
            data = zstring(f"{prefix}Weather")
        elif tag.endswith("IAD") and len(data) == 4:
            ref = struct.unpack("<I", data)[0]
            if ref >> 24 == 1:
                if ref not in clones:
                    clones[ref] = allocate(f"{prefix}ImageSpace{len(clones) + 1}", "IMAD")
                    body = [(t, zstring(f"{prefix}ImageSpace{len(clones)}") if t == "EDID" else d)
                            for t, d in donor.fields(ref)]
                    horde["IMAD"].append(emit("IMAD", clones[ref], encode(body), original=ref))
                data = u32(clones[ref])
        elif tag in ("DNAM", "CNAM", "ANAM", "BNAM"):
            textures.add(data.rstrip(b"\0").decode("ascii"))
        fields.append((tag, data))
    weather = allocate(f"{prefix}Weather", "WTHR")
    horde["WTHR"].append(emit("WTHR", weather, encode(fields), original=spec["form"]))
    return weather


def copy_weather_textures(data_dir, spec, textures, output):
    entries = []
    if not isinstance(spec, dict):
        return entries
    archive = BSAReader(str(data_dir / spec["archive"]))
    lookup = {name.lower(): name for name in archive.files}
    for texture in sorted(textures):
        key = ("textures\\" + texture).lower()
        if key not in lookup:
            continue
        data = archive.extract(lookup[key])
        relative = lookup[key].replace("\\", "/")
        path = output / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        entries.append({"path": relative, "archive": spec["archive"], "bytes": len(data),
                        "sha256": hashlib.sha256(data).hexdigest()})
    return entries


DATA_DIR = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data")


def build_plugin(source, arena, output):
    p = source.plugin
    weather_textures = set()
    prefix = arena["prefix"]
    cells, refs, actors, lands, navms, persistent_cell, bounds, landless, reaching = collect(source, arena)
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

    def clone_ref(fid, persistent=False):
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
                fields = [("EDID", zstring(f"{prefix}Scenery{base:08X}"))]
                fields += [(tag, data) for tag, data in source.fields(base)
                           if tag in ("OBND", "MODL", "MODT", "MODS", "MODD")]
                static_bases[base] = emit("STAT", new_base, encode(fields), original=base)
        fields = []
        for tag, data in source.fields(fid):
            if tag == "EDID":
                fields.append((tag, zstring(f"{prefix}Ref{fid:08X}")))
            elif tag == "NAME":
                fields.append((tag, u32(new_base)))
            elif tag in REF_FIELDS or (base == COLLISION_MARKER and tag in ("XPRM", "XMBO")):
                fields.append((tag, data))
            else:
                removed_links[tag] += 1
        flags = r.flags & ~(COMPRESSED | PERSISTENT | DISABLED | DELETED)
        if persistent:
            flags |= PERSISTENT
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

    arrival, spawns = choose_points(navmesh_triangles(source, navms), arena["focus"])
    start_grid = (math.floor(arrival[1] / CELL_SIZE), math.floor(arrival[2] / CELL_SIZE))
    start_cell = next(fid for fid, grid in cells.items() if grid == start_grid)

    #horde records: globals, scripts, ghoul clones, the pool, the director quest, spawn markers
    next_id = HORDE_BASE
    ids = {}
    types = {}

    def allocate(name, kind):
        nonlocal next_id
        ids[name] = next_id
        types[name] = kind
        next_id += 1
        return ids[name]

    for name, kind, value in GLOBALS:
        allocate(prefix + name, "GLOB")
    allocate(f"{prefix}GhoulScript", "SCPT")
    allocate(f"{prefix}DirectorScript", "SCPT")
    clones = {name: allocate(prefix + name[len("VCrTier"):], "CREA") for name, fid, weight in GHOULS}
    allocate(f"{prefix}Ghouls", "LVLC")
    allocate(f"{prefix}Climate", "CLMT")
    allocate(f"{prefix}Director", "QUST")
    for index in range(len(spawns)):
        allocate(f"{prefix}Spawn{index + 1:02d}", "REFR")
    ids[arena["edid"]] = NEW_WORLD
    types[arena["edid"]] = "WRLD"
    global_ids = {ids[prefix + name] for name, kind, value in GLOBALS}

    #compiler resolver contract: (form id, script variables, record type)
    def resolve(name):
        for key, value in ids.items():
            if key.lower() == name.lower():
                return (value, None, types[key])
        return None

    horde = defaultdict(list)
    for name, kind, value in GLOBALS:
        horde["GLOB"].append(emit("GLOB", ids[prefix + name], encode([
            ("EDID", zstring(prefix + name)), ("FNAM", kind.encode("ascii")), ("FLTV", struct.pack("<f", value))])))
    ghoul_body = compile_script(GHOUL_SCRIPT.format(P=prefix), 0, resolve)
    check_global_tokens(ghoul_body, global_ids)
    horde["SCPT"].append(emit("SCPT", ids[f"{prefix}GhoulScript"], ghoul_body))
    director = DIRECTOR_SCRIPT.format(P=prefix, world=arena["edid"])
    director_body = compile_script(director, 1, resolve)
    check_global_tokens(director_body, global_ids)
    horde["SCPT"].append(emit("SCPT", ids[f"{prefix}DirectorScript"], director_body))
    entries = []
    for name, fid, weight in GHOULS:
        clone = prefix + name[len("VCrTier"):]
        fields = []
        scripted = False
        for tag, data in source.fields(fid):
            if tag == "EDID":
                fields.append((tag, zstring(clone)))
            elif tag == "PKID":
                continue
            elif tag == "ACBS":
                fields.append((tag, own_script(data)))
            elif tag == "SCRI":
                #the glowing one's radiation pulse script gives way to the horde script
                fields.append((tag, u32(ids[f"{prefix}GhoulScript"])))
                scripted = True
            else:
                if tag in ("CNTO", "AIDT", "KFFZ", "DATA") and not scripted:
                    fields.append(("SCRI", u32(ids[f"{prefix}GhoulScript"])))
                    scripted = True
                fields.append((tag, data))
        if not scripted:
            raise ValueError(f"{name} has no AIDT to anchor the script")
        horde["CREA"].append(emit("CREA", clones[name], encode(fields), original=fid))
        entries += [clone] * weight
    horde["LVLC"].append(emit("LVLC", ids[f"{prefix}Ghouls"], encode(
        [("EDID", zstring(f"{prefix}Ghouls")), ("OBND", bytes(12)), ("LVLD", b"\x00"), ("LVLF", b"\x01")]
        + [("LVLO", struct.pack("<HHIHH", 1, 0, ids[entry], 1, 0)) for entry in entries])))
    weather_id = arena["weather"]
    if isinstance(weather_id, dict):
        weather_id = clone_weather(weather_id, prefix, allocate, emit, horde, weather_textures)
    climate_fields = []
    for tag, data in source.fields(DEFAULT_CLIMATE):
        if tag == "EDID":
            data = zstring(f"{prefix}Climate")
        elif tag == "WLST":
            data = struct.pack("<III", weather_id, 100, 0)
        climate_fields.append((tag, data))
    horde["CLMT"].append(emit("CLMT", ids[f"{prefix}Climate"], encode(climate_fields)))
    horde["QUST"].append(emit("QUST", ids[f"{prefix}Director"], encode([
        ("EDID", zstring(f"{prefix}Director")), ("SCRI", u32(ids[f"{prefix}DirectorScript"])),
        ("FULL", zstring(arena["full"])), ("DATA", struct.pack("<BBHf", 0x11, 50, 0, 0.5))])))
    markers = b"".join(clone_ref(fid, True) for fid in sorted(reaching))
    for index, point in enumerate(spawns):
        name = f"{prefix}Spawn{index + 1:02d}"
        markers += emit("REFR", ids[name], encode([
            ("EDID", zstring(name)), ("NAME", u32(XMARKER)),
            ("DATA", struct.pack("<6f", point[1], point[2], point[3] + 8.0, 0, 0, 0))]), PERSISTENT)

    blocks = defaultdict(lambda: defaultdict(list))
    for cell, (x, y) in sorted(cells.items(), key=lambda item: (item[1][1], item[1][0])):
        name = f"{prefix}Start" if cell == start_cell else f"{prefix}Cell{x}_{y}".replace("-", "m")
        fields = [("EDID", zstring(name))]
        fields += [(tag, data) for tag, data in source.fields(cell) if tag in CELL_FIELDS]
        cell_record = emit("CELL", own(cell), encode(fields), original=cell)
        children = b""
        if cell in lands:
            children += emit("LAND", own(lands[cell]), source.body(lands[cell]), original=lands[cell])
        children += b"".join(nav_bodies[fid] for fid in navms if navms[fid] == cell)
        children += b"".join(clone_ref(fid) for fid in sorted(refs[(x, y)]))
        if cell == start_cell:
            children += emit("REFR", START_MARKER, encode([
                ("EDID", zstring(f"{prefix}Arrival")), ("NAME", u32(COC_MARKER)),
                ("DATA", struct.pack("<6f", arrival[1], arrival[2], arrival[3] + 8.0, 0, 0, 0))]))
        cell_record += grup(6, u32(own(cell)), grup(9, u32(own(cell)), children))
        blocks[(y // 32, x // 32)][(y // 8, x // 8)].append(cell_record)
    world_fields = []
    for tag, data in source.fields(arena["source"]):
        if tag in ("OFST", "WNAM", "PNAM"):
            continue
        if tag == "EDID":
            data = zstring(arena["edid"])
        elif tag == "FULL":
            data = zstring(arena["full"])
        elif tag == "CNAM":
            data = u32(ids[f"{prefix}Climate"])
        world_fields.append((tag, data))
    world = emit("WRLD", NEW_WORLD, encode(world_fields), original=arena["source"])
    persistent_fields = [(tag, data) for tag, data in source.fields(persistent_cell) if tag in CELL_FIELDS]
    persistent = emit("CELL", PERSISTENT_CELL, encode(persistent_fields), PERSISTENT)
    markers += emit("REFR", TRAVEL_MARKER, encode([
        ("EDID", zstring(f"{prefix}TravelArrival")), ("NAME", u32(XMARKER)),
        ("DATA", struct.pack("<6f", arrival[1], arrival[2], arrival[3] + 8.0, 0, 0, 0))]), PERSISTENT)
    persistent += grup(6, u32(PERSISTENT_CELL), grup(8, u32(PERSISTENT_CELL), markers))
    exterior = b"".join(grup(4, struct.pack("<hh", *block), b"".join(
        grup(5, struct.pack("<hh", *subblock), b"".join(content))
        for subblock, content in sorted(subblocks.items()))) for block, subblocks in sorted(blocks.items()))
    groups = grup(0, b"STAT", b"".join(static_bases.values())) if static_bases else b""
    for tag in ("GLOB", "SCPT", "CREA", "LVLC", "WTHR", "CLMT", "IMAD", "QUST"):
        groups += grup(0, tag.encode("ascii"), b"".join(horde[tag]))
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
        ("SNAM", zstring(f"Separate vanilla scenery copy with a feral ghoul horde: {arena['full']}.")),
        ("MAST", zstring("FalloutNV.esm")), ("DATA", b"\0" * 8)])
    plugin = bytes(order_plugin_groups(record("TES4", 0, header, 1) + groups))
    output.write_bytes(plugin)
    return {
        "source_sha256": hashlib.sha256(source.raw).hexdigest(),
        "plugin_sha256": hashlib.sha256(plugin).hexdigest(),
        "worldspace": arena["edid"], "worldspace_form": f"{NEW_WORLD:08X}", "entry_cell": f"{prefix}Start",
        "cell_bounds_inclusive": list(bounds), "cells_without_land": landless,
        "reaching_persistent_refs": [f"{fid:08X}" for fid in sorted(reaching)],
        "record_counts": dict(Counter(emitted.values())),
        "travel_marker": f"{TRAVEL_MARKER:08X}",
        "arrival": [round(v, 1) for v in arrival[1:]],
        "spawn_markers": {f"{prefix}Spawn{i + 1:02d}": [round(v, 1) for v in s[1:]] for i, s in enumerate(spawns)},
        "horde_forms": {name: f"{fid:08X}" for name, fid in ids.items()},
        "weather_textures": sorted(weather_textures),
        "removed_actors": dict(Counter(p.records[fid].type for fid in actors)),
        "removed_reference_fields": dict(removed_links), "removed_boundary_navmesh_links": boundary_links,
        "inert_scenery_bases": [f"{fid:08X}" for fid in sorted(static_bases)],
        "form_mapping": dict(sorted(mappings.items())), "excluded": skipped,
        "cells": {f"{fid:08X}": list(grid) for fid, grid in sorted(cells.items())},
    }


#a whole-world copy takes every lod tile, a rectangle keeps sixteen cells of detailed
#backdrop plus the complete coarse horizon
def copy_lod(data_dir, arena, bounds, output):
    entries = []
    source_lod = arena["lod"]
    target = arena["edid"].lower()
    if len(target) != len(source_lod):
        raise ValueError("LOD string replacement must preserve byte lengths")
    for archive_name in ("Fallout - Meshes.bsa", "Fallout - Textures2.bsa", "Fallout - Misc.bsa"):
        archive = BSAReader(str(data_dir / archive_name))
        for name in sorted(archive.files):
            if f"\\{source_lod}\\" not in name and name != f"lodsettings\\{source_lod}.dlodsettings":
                continue
            tile = re.search(r"level(\d+)\.x(-?\d+)\.y(-?\d+)", name)
            if tile and arena["bounds"] is not None:
                level, x, y = map(int, tile.groups())
                if level < 32 and not (x <= bounds[2] + 16 and x + level > bounds[0] - 16
                                      and y <= bounds[3] + 16 and y + level > bounds[1] - 16):
                    continue
            original = archive.extract(name)
            data = original
            if name.endswith(".nif"):
                data = re.sub(source_lod.encode("ascii"), lambda _: target.encode("ascii"), data, flags=re.IGNORECASE)
            relative = name.replace(source_lod, target).replace("\\", "/")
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
    parser.add_argument("--arena", choices=sorted(ARENAS), default="drivein")
    parser.add_argument("--data", type=Path, default=Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data"))
    parser.add_argument("--espfmt", type=Path, default=ROOT.parent / "esp-mcp-server")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--navmesh-tool", type=Path, default=ROOT.parent / "FNVNavmeshGen/Release/FNVNavmeshGen.exe")
    args = parser.parse_args()
    arena = ARENAS[args.arena]
    output = args.output or ROOT / "content" / arena["folder"]
    plugin_name = arena["edid"] + ".esm"
    load_tooling(args.espfmt)
    output.mkdir(parents=True, exist_ok=True)
    staging = ROOT / "build" / arena["folder"]
    staging.mkdir(parents=True, exist_ok=True)
    source = Source(args.data / "FalloutNV.esm")
    raw_plugin = staging / plugin_name
    plugin = output / plugin_name
    report = build_plugin(source, arena, raw_plugin)
    report["before_navmesh_repair_sha256"] = report.pop("plugin_sha256")
    repair_navmesh(raw_plugin, plugin, args.navmesh_tool, output)
    report["plugin_sha256"] = hashlib.sha256(plugin.read_bytes()).hexdigest()
    print(json.dumps({key: value for key, value in report.items() if key not in ("form_mapping", "excluded", "cells")}), flush=True)
    report["lod_assets"] = copy_lod(args.data, arena, report["cell_bounds_inclusive"], output)
    report["weather_assets"] = copy_weather_textures(args.data, arena["weather"], set(report["weather_textures"]), output)
    (output / "build_report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"wrote {len(report['lod_assets'])} LOD files and {plugin_name} to {output}")


if __name__ == "__main__":
    main()
