"""Add the post-Volare! B-29 on the Nellis runway without changing existing world content."""
import json
import struct
from copy import deepcopy
from pathlib import Path
from make_esp import manifest_records, update_metadata, build_esp, write_atomic
from add_world_distribution import PLACEMENTS, reference

ROOT = Path(__file__).resolve().parents[1]
IDS = (0x01000C39, 0x01000C3A, 0x01000C3B, 0x01000C3C)
#south-west threshold of the long Nellis strip, lined up with its 25 degree heading
PLACEMENT = next(p for p in PLACEMENTS if p[0] == IDS[2])
POSE = PLACEMENT[4]


def main():
    path = ROOT / "tools/esp_manifest.json"
    m = json.loads(path.read_text())
    records = list(manifest_records(m))
    existing = {int(r["form_id"], 16): r for r in records}
    report = json.loads((ROOT / "mod/meshes/drivables/b29/build_report.json").read_text())
    gear = json.loads((ROOT / "mod/meshes/drivables/b29/gear_collision_report.json").read_text())
    containers = next(g["records"] for g in m["groups"] if g["signature"] == "CONT")
    #the wreck sits on collapsed gear, so it carries its own lower bounds
    for fid, edid, name, model, bounds in (
        (IDS[0], "DrvB29", "B29 Bomber", "b29_onebody.nif", report["bounds"]),
        (IDS[1], "DrvB29Hulk", "B29 Bomber Wreck", "b29_wreck.nif", report["wreck_bounds"])):
        if fid in existing and existing[fid].get("editor_id") != edid:
            raise ValueError(f"occupied form id {fid:08X}")
        record = deepcopy(existing[0x01000C1B])
        record.update(form_id=f"{fid:08X}", editor_id=edid)
        record["subrecords"] = [
            {"type": "EDID", "text": edid + "\0"},
            {"type": "OBND", "hex": struct.pack("<6h", *bounds).hex()},
            {"type": "FULL", "text": name + "\0"},
            {"type": "MODL", "text": "drivables\\b29\\" + model + "\0"},
            deepcopy(next(s for s in existing[0x01000C1B]["subrecords"] if s["type"] == "DATA"))]
        containers[:] = [r for r in containers if int(r["form_id"], 16) != fid]
        containers.append(record)
    #the gear collision the player walks into, placed on the aircraft only while it is parked
    statics = next(g["records"] for g in m["groups"] if g["signature"] == "MSTT")
    fid, edid = IDS[3], "DrvB29GearCollision"
    if fid in existing and existing[fid].get("editor_id") != edid:
        raise ValueError(f"occupied form id {fid:08X}")
    record = deepcopy(existing[0x01000C1E])
    record.update(form_id=f"{fid:08X}", editor_id=edid)
    record["subrecords"] = [
        {"type": "EDID", "text": edid + "\0"},
        {"type": "OBND", "hex": struct.pack("<6h", *gear["bounds"]).hex()},
        {"type": "MODL", "text": "drivables\\b29\\b29_gear_collision.nif\0"},
        {"type": "DATA", "hex": "00"}]
    statics[:] = [r for r in statics if int(r["form_id"], 16) != fid]
    statics.append(record)

    fid = IDS[2]
    edid = "DrvNellisB29REF"
    if fid in existing and existing[fid].get("editor_id") != edid:
        raise ValueError(f"occupied reference id {fid:08X}")
    persistent = existing[0x000846EA]["children"][0]["groups"][0]["records"]
    parent = PLACEMENT[1]
    for record in (reference(parent, edid + "Enable", 0x34, POSE),
                   reference(fid, edid, IDS[0], POSE, parent)):
        key = int(record["form_id"], 16)
        old = existing.get(key)
        if old:
            if old.get("editor_id") != record["editor_id"]:
                raise ValueError(f"occupied reference id {key:08X}")
            persistent[persistent.index(old)] = record
        else:
            persistent.append(record)
    update_metadata(m)
    write_atomic(path, (json.dumps(m, indent="\t") + "\n").encode())
    write_atomic(ROOT / "dist/New Vegas Drivables.esm", build_esp(m))
    print(f"added B29 {IDS[0]:08X}, wreck {IDS[1]:08X}, gear collision {IDS[3]:08X}, "
          f"Nellis reference {IDS[2]:08X} at {POSE}")


if __name__ == "__main__": main()
