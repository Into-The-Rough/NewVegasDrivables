"""Add the free Searchlight Airport plane without changing existing world content."""
import json
import math
import struct
from copy import deepcopy
from pathlib import Path
from make_esp import manifest_records, update_metadata, build_esp, write_atomic

ROOT = Path(__file__).resolve().parents[1]
IDS = (0x01000C1B, 0x01000C1C, 0x01000C1D)
GEAR_COLLISION = 0x01000C3D
POSE = (23500.0, -117600.0, 6058.0, 0.0, 0.0, -math.pi/12)


def main():
    path = ROOT / "tools/esp_manifest.json"
    m = json.loads(path.read_text())
    records = list(manifest_records(m))
    existing = {int(r["form_id"], 16): r for r in records}
    report = json.loads((ROOT / "mod/meshes/drivables/smallplane/build_report.json").read_text())
    containers = next(g["records"] for g in m["groups"] if g["signature"] == "CONT")
    for fid, donor, edid, name, model in (
        (IDS[0], 0x01000BBB, "DrvSmallPlane", "Small Prop Plane", "smallplane_onebody.nif"),
        (IDS[1], 0x01000BBC, "DrvSmallPlaneHulk", "Small Prop Plane Wreck", "smallplane_wreck.nif")):
        if fid in existing and existing[fid].get("editor_id") != edid:
            raise ValueError(f"occupied form id {fid:08X}")
        record = deepcopy(existing[donor])
        record.update(form_id=f"{fid:08X}", editor_id=edid)
        record["subrecords"] = [
            {"type": "EDID", "text": edid + "\0"},
            {"type": "OBND", "hex": struct.pack("<6h", *report["bounds"]).hex()},
            {"type": "FULL", "text": name + "\0"},
            {"type": "MODL", "text": "drivables\\smallplane\\" + model + "\0"},
            deepcopy(next(s for s in existing[donor]["subrecords"] if s["type"] == "DATA"))]
        containers[:] = [r for r in containers if int(r["form_id"], 16) != fid]
        containers.append(record)
    fid = IDS[2]
    edid = "DrvSearchlightPlaneREF"
    if fid in existing and existing[fid].get("editor_id") != edid:
        raise ValueError(f"occupied reference id {fid:08X}")
    persistent = existing[0x000846EA]["children"][0]["groups"][0]["records"]
    record = {"signature": "REFR", "form_id": f"{fid:08X}", "editor_id": edid,
        "flags": "00000400", "revision": "00000000", "version": 15, "unknown": 0,
        "subrecords": [{"type": "EDID", "text": edid + "\0"},
            {"type": "NAME", "hex": struct.pack("<I", IDS[0]).hex()},
            {"type": "DATA", "hex": struct.pack("<6f", *POSE).hex()}]}
    if fid in existing:
        record = deepcopy(existing[fid])
    persistent[:] = [r for r in persistent if int(r["form_id"], 16) != fid]
    persistent.append(record)
    movable = next(g['records'] for g in m['groups'] if g['signature'] == 'MSTT')
    for index, prop in enumerate(report['damage']['props']):
        fid = 0x01000C1E + index
        edid = 'DrvSmallPlaneWing' + ('L' if index == 0 else 'R')
        if fid in existing and existing[fid].get('editor_id') != edid:
            raise ValueError(f'occupied wing prop id {fid:08X}')
        record = deepcopy(next(r for r in records if r.get('editor_id') == 'DrvHighwaymanBonnet'))
        record.update(form_id=f'{fid:08X}', editor_id=edid)
        record['subrecords'] = [
            {'type': 'EDID', 'text': edid + '\0'},
            {'type': 'OBND', 'hex': struct.pack('<6h', *prop['bounds']).hex()},
            {'type': 'MODL', 'text': 'drivables\\smallplane\\' + prop['file'] + '\0'},
            {'type': 'DATA', 'text': '\0'}]
        movable[:] = [r for r in movable if int(r['form_id'], 16) != fid]
        movable.append(record)
    #the gear collision the player walks into, placed on the aircraft only while it is parked
    gear = json.loads((ROOT / "mod/meshes/drivables/smallplane/gear_collision_report.json").read_text())
    edid = 'DrvSmallPlaneGearCollision'
    if GEAR_COLLISION in existing and existing[GEAR_COLLISION].get('editor_id') != edid:
        raise ValueError(f'occupied form id {GEAR_COLLISION:08X}')
    record = deepcopy(existing[0x01000C1E])
    record.update(form_id=f'{GEAR_COLLISION:08X}', editor_id=edid)
    record['subrecords'] = [
        {'type': 'EDID', 'text': edid + '\0'},
        {'type': 'OBND', 'hex': struct.pack('<6h', *gear['bounds']).hex()},
        {'type': 'MODL', 'text': 'drivables\\smallplane\\smallplane_gear_collision.nif\0'},
        {'type': 'DATA', 'hex': '00'}]
    movable[:] = [r for r in movable if int(r['form_id'], 16) != GEAR_COLLISION]
    movable.append(record)

    update_metadata(m)
    write_atomic(path, (json.dumps(m, indent="\t") + "\n").encode())
    write_atomic(ROOT / "dist/New Vegas Drivables.esm", build_esp(m))
    print(f"added SmallPlane {IDS[0]:08X}, wreck {IDS[1]:08X}, gear collision {GEAR_COLLISION:08X}, "
          f"Searchlight reference {IDS[2]:08X} at {POSE}")


if __name__ == "__main__": main()
