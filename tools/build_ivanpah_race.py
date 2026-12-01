#!/usr/bin/env python3
import argparse
import hashlib
import io
import json
import math
import struct
from collections import Counter
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N

import build_ivanpah_copy as scenery
from bsa_archive import BSAReader


RADIUS = 2048.0
FINISH_REF = 0x00171FC3
FINISH_WIDTH = 300.0
#the vanilla road pieces are 632 wide verge to verge (WastelandRoadStraightLongB bounds)
HALF_WIDTH = 316.0
GATE_WIDTH = 400.0
GATE_COUNT = 12
BUGGY = 0x00000ADB
ROAD_REFS = (0x00144BE7, 0x00144BE8, 0x00144BE9, 0x00144BEA, 0x00144BEB,
             0x00144BEC, 0x00144BED, 0x00144BEE, 0x00144BEF, 0x00144BF8)


class Oval:
    def __init__(self, source, meshes):
        from worldgen.land import decode_vhgt
        self.source = source
        self.a = np.array(struct.unpack("<6f", source.values(0x00144BED)["DATA"])[:2])
        self.b = np.array(struct.unpack("<6f", source.values(0x00144BE7)["DATA"])[:2])
        self.straight = float(np.linalg.norm(self.b - self.a))
        self.forward = (self.b - self.a) / self.straight
        self.right = np.array([self.forward[1], -self.forward[0]])
        self.length = 2 * self.straight + 2 * math.pi * RADIUS
        pose = struct.unpack("<6f", source.values(FINISH_REF)["DATA"])
        self.finish = np.array(pose[:2])
        self.finish_forward = np.array([-math.cos(pose[5]), math.sin(pose[5])])
        origin = self.a + self.right*RADIUS
        self.finish_along = float((self.finish-origin) @ self.finish_forward / (self.forward @ self.finish_forward))
        self.finish_offset = self.finish - (origin + self.forward*self.finish_along)
        _, _, _, lands, _ = scenery.collect(source)
        self.heights = {}
        for cell, land in lands.items():
            grid = struct.unpack_from("<ii", source.values(cell)["XCLC"])
            self.heights[grid] = np.array(decode_vhgt(source.values(land)["VHGT"])[1])
        cache = {}
        triangles = []
        for fid in ROAD_REFS:
            values = source.values(fid)
            base = struct.unpack("<I", values["NAME"])[0]
            if base not in cache:
                model = source.values(base)["MODL"].rstrip(b"\0").decode()
                nif = N.Data()
                nif.read(io.BytesIO(meshes.extract("meshes/" + model)))
                parts = []
                for root in nif.roots:
                    for node in root.get_global_iterator():
                        if isinstance(node, N.NiTriBasedGeom):
                            vertices = np.array([[v.x, v.y, v.z, 1] for v in node.data.vertices])
                            vertices = (vertices @ np.array(node.get_transform(root).as_list()))[:, :3]
                            parts.append(vertices[np.array(node.data.get_triangles())])
                cache[base] = np.concatenate(parts)
            pose = struct.unpack("<6f", values["DATA"])
            assert abs(pose[3]) < .001 and abs(pose[4]) < .001
            scale = struct.unpack("<f", values.get("XSCL", struct.pack("<f", 1)))[0]
            c, s = math.cos(pose[5]), math.sin(pose[5])
            #row-vector TES yaw; the ten authored pieces must meet at their original seams.
            rotation = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
            triangles.append(cache[base] @ rotation * scale + np.array(pose[:3]))
        self.triangles = np.concatenate(triangles)

    def ground(self, x, y):
        cx, cy = math.floor(x / 4096), math.floor(y / 4096)
        fx, fy = x / 128 - cx * 32, y / 128 - cy * 32
        ix, iy = int(fx), int(fy)
        tx, ty = fx - ix, fy - iy
        h = self.heights[cx, cy]
        return float(h[iy, ix] * (1-tx) * (1-ty) + h[iy, ix+1] * tx * (1-ty)
                     + h[iy+1, ix] * (1-tx) * ty + h[iy+1, ix+1] * tx * ty)

    def road_height(self, x, y):
        t = self.triangles
        a, b, c = t[:, 0], t[:, 1], t[:, 2]
        divisor = (b[:, 1]-c[:, 1]) * (a[:, 0]-c[:, 0]) + (c[:, 0]-b[:, 0]) * (a[:, 1]-c[:, 1])
        safe = np.where(np.abs(divisor) > .001, divisor, 1)
        u = ((b[:, 1]-c[:, 1]) * (x-c[:, 0]) + (c[:, 0]-b[:, 0]) * (y-c[:, 1])) / safe
        v = ((c[:, 1]-a[:, 1]) * (x-c[:, 0]) + (a[:, 0]-c[:, 0]) * (y-c[:, 1])) / safe
        w = 1-u-v
        hit = (u >= -.0001) & (v >= -.0001) & (w >= -.0001) & (np.abs(divisor) > .001)
        heights = (u*a[:, 2] + v*b[:, 2] + w*c[:, 2])[hit]
        return max(self.ground(x, y), float(heights.max())) if len(heights) else self.ground(x, y)

    def at(self, distance, lateral=0):
        s = (self.finish_along - distance) % self.length
        if s < self.straight:
            p, d = self.a + self.forward*s + self.right*RADIUS, self.forward
        elif s < self.straight + math.pi*RADIUS:
            angle = (s-self.straight) / RADIUS
            p = self.b + RADIUS*(self.right*math.cos(angle) + self.forward*math.sin(angle))
            d = -self.right*math.sin(angle) + self.forward*math.cos(angle)
        elif s < 2*self.straight + math.pi*RADIUS:
            p = self.b - self.forward*(s-self.straight-math.pi*RADIUS) - self.right*RADIUS
            d = -self.forward
        else:
            angle = (s-2*self.straight-math.pi*RADIUS) / RADIUS
            p = self.a - RADIUS*(self.right*math.cos(angle) + self.forward*math.sin(angle))
            d = self.right*math.sin(angle) - self.forward*math.cos(angle)
        #ease the line through the slightly off-centre vanilla banner; keep the grid on the straight.
        near = min(distance % self.length, -distance % self.length)
        blend = .5 + .5*math.cos(math.pi*min(near/1800, 1))
        p += self.finish_offset*blend
        d = -d
        p += np.array([d[1], -d[0]])*lateral
        return np.array([*p, self.road_height(*p)]), d


def build(args):
    scenery.load_tooling(args.espfmt)
    from worldgen.race_content import append_records, mesh, racer_records
    stage = scenery.ROOT / "build/ivanpah-buggy"
    stage.mkdir(parents=True, exist_ok=True)
    args.output.mkdir(parents=True, exist_ok=True)
    source = scenery.Source(args.data / "FalloutNV.esm")
    report = scenery.build_plugin(source, stage / "raw.esm")
    report["before_navmesh_repair_sha256"] = report.pop("plugin_sha256")
    base_path = stage / "scenery.esm"
    scenery.repair_navmesh(stage / "raw.esm", base_path, args.navmesh_tool, args.output)
    base = scenery.Source(base_path)
    meshes = BSAReader(str(args.data / "Fallout - Meshes.bsa"))
    oval = Oval(source, meshes)
    first = max(max(base.plugin.records) & 0xFFFFFF, max(source.plugin.records)) + 1
    first |= 0x01000000
    ids = dict(amber=first, green=first+1, finish=0, entry=first+3, entry_ref=first+4)
    stats = b""
    assets = []
    for key, color in (("amber", (1, .58, .08)), ("green", (.15, 1, .32))):
        model = f"drivables\\ivanpah_buggy\\{key}.nif"
        path = args.output / "meshes" / model.replace("\\", "/")
        mesh(path, color, False, GATE_WIDTH+68)
        assets.append(path.relative_to(args.output).as_posix())
        stats += scenery.record("STAT", ids[key], scenery.encode([
            ("EDID", scenery.zstring(f"IVCopyRace{key.title()}")),
            ("OBND", struct.pack("<6h", -470, -8, 40, 470, 8, 950)),
            ("MODL", scenery.zstring(model))]))
    console = next(source.values(fid) for fid in source.plugin.type_index["TERM"]
                   if source.values(fid).get("MODL", b"").lower() == b"clutter\\consoles\\mainframe01.nif\0")
    entry = scenery.record("ACTI", ids["entry"], scenery.encode([
        ("EDID", scenery.zstring("IVCopyRaceEntry")), ("OBND", console["OBND"]),
        ("FULL", scenery.zstring("Enter Ivanpah Buggy Race")), ("MODL", console["MODL"])]))
    racers, drivers = racer_records(source.plugin, first+5, args.output, "IvanpahRace.esm", "IVCopy", False)
    for driver in drivers:
        assets += list(driver["textures"])
    entry_pos = (-52728.0, -84240.0, oval.ground(-52728.0, -84240.0))
    refs = scenery.record("REFR", ids["entry_ref"], scenery.encode([
        ("EDID", scenery.zstring("IVCopyRaceEntryREF")), ("NAME", scenery.u32(ids["entry"])),
        ("DATA", struct.pack("<6f", *entry_pos, 0, 0, math.pi/2))]), scenery.PERSISTENT)
    count = math.ceil(oval.length / 192)
    rows = ["IVR_RACE 2", "world IvanpahRace.esm 000800",
            "forms " + " ".join(f"{ids[key] & 0xFFFFFF:06X}" for key in ("amber", "green", "finish", "entry")),
            f"track {count} {oval.length:.6f} {HALF_WIDTH:.1f}", "laps 3",
            f"player_vehicle New Vegas Drivables.esm {BUGGY:06X}", f"vehicle New Vegas Drivables.esm {BUGGY:06X}"]
    rows += [f"driver IvanpahRace.esm {int(driver['id'], 16) & 0xFFFFFF:06X}" for driver in drivers]
    points = [oval.at(i*oval.length/count)[0] for i in range(count)]
    rows += ["point " + " ".join(f"{v:.6f}" for v in point) for point in points]
    graphics = []
    for i in range(GATE_COUNT):
        distance = i*oval.length/GATE_COUNT
        p, d = oval.at(distance)
        if not i:
            d = oval.finish_forward
        rows.append("gate " + " ".join(f"{v:.6f}" for v in (distance, *p, *d, GATE_WIDTH if i else FINISH_WIDTH)))
        if not i:
            graphics.append([0, 0])
            rows.append("graphics 000000 000000")
            continue
        pair = []
        for variant in range(2):
            fid = first+5+len(drivers)+i*2+variant
            model = ids["green" if variant else "amber"]
            refs += scenery.record("REFR", fid, scenery.encode([
                ("EDID", scenery.zstring(f"IVCopyRaceGate{i:02d}{variant}")), ("NAME", scenery.u32(model)),
                ("DATA", struct.pack("<6f", *p, 0, 0, math.atan2(d[0], d[1])))]), scenery.PERSISTENT | scenery.DISABLED)
            pair.append(fid)
        graphics.append(pair)
        rows.append("graphics " + " ".join(f"{fid & 0xFFFFFF:06X}" for fid in pair))
    #insert child groups beside the persistent cell; never append them after the exterior blocks.
    persistent = base.plugin.records[scenery.PERSISTENT_CELL]
    end = persistent.offset + 24 + persistent.data_size
    raw = base.raw
    children = scenery.grup(6, scenery.u32(scenery.PERSISTENT_CELL),
                           scenery.grup(8, scenery.u32(scenery.PERSISTENT_CELL), refs))
    raw = bytearray(raw[:end] + children + raw[end:])
    for offset, size, kind, label in base.plugin.grup_offsets:
        if offset < end <= offset+size and (kind == 1 or (kind == 0 and label == b"WRLD")):
            struct.pack_into("<I", raw, offset+4, size+len(children))
    raw = append_records(bytes(raw), {(0, b"STAT"): stats, (0, b"ACTI"): entry, (0, b"NPC_"): racers}, [])
    plugin = args.output / "IvanpahRace.esm"
    plugin.write_bytes(raw)
    parsed = scenery.PluginFile(str(plugin))
    struct.pack_into("<II", raw, parsed._hedr_offset+4,
                     len(parsed.records)+len(parsed.grup_offsets), (max(parsed.records) & 0xFFFFFF)+1)
    plugin.write_bytes(raw)
    final = scenery.Source(plugin)
    for fid in base.plugin.records:
        assert base.body(fid) == final.body(fid), f"changed scenery record {fid:08X}"
    route = args.output / "config/drivables/races/ivanpah_buggy.txt"
    route.parent.mkdir(parents=True, exist_ok=True)
    route.write_text("\n".join(rows) + "\n")
    (args.output / "meshes/drivables/ivanpah_buggy/finish.nif").unlink(missing_ok=True)
    report["plugin_sha256"] = hashlib.sha256(raw).hexdigest()
    report["record_counts"] = dict(Counter(r.type for r in parsed.records.values()))
    report["lod_assets"] = scenery.copy_lod(args.data, args.output)
    report["race"] = {
        "scenery_sha256": hashlib.sha256(base.raw).hexdigest(), "scenery_records_preserved": len(base.plugin.records),
        "added_forms": [f"{fid:08X}" for fid in sorted(set(parsed.records)-set(base.plugin.records))],
        "ids": {key: f"{fid:08X}" for key, fid in ids.items()}, "drivers": drivers,
        "graphics": [[f"{fid:08X}" for fid in pair] for pair in graphics],
        "finish_scenery": f"{scenery.own(FINISH_REF):08X}", "finish_half_width": FINISH_WIDTH,
        "direction": "towards the original banner along the southwest straight",
        "entry_position": entry_pos, "points": count, "gates": GATE_COUNT, "length": oval.length,
        "half_width": HALF_WIDTH, "laps": 3, "racers": 4, "vehicle": "New Vegas Drivables.esm|000ADB",
        "route": route.relative_to(args.output).as_posix(), "route_sha256": hashlib.sha256(route.read_bytes()).hexdigest(),
        "assets": {name: hashlib.sha256((args.output/name).read_bytes()).hexdigest() for name in assets},
    }
    (args.output / "build_report.json").write_text(json.dumps(report, indent=2) + "\n")
    print(f"built Ivanpah buggy race: {oval.length/70:.1f} m, {count} points, {GATE_COUNT} gates, four racers, three laps")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--data", type=Path, default=Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data"))
    parser.add_argument("--espfmt", type=Path, default=scenery.ROOT.parent / "esp-mcp-server")
    parser.add_argument("--output", type=Path, default=scenery.ROOT / "content/ivanpah-copy")
    parser.add_argument("--navmesh-tool", type=Path, default=scenery.ROOT.parent / "FNVNavmeshGen/Release/FNVNavmeshGen.exe")
    build(parser.parse_args())


if __name__ == "__main__":
    main()
