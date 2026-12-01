"""Add the free Cottonwood Cove launch without changing existing world content."""
import json
import struct
from copy import deepcopy
from pathlib import Path
from make_esp import manifest_records, update_metadata, build_esp, write_atomic

ROOT = Path(__file__).resolve().parents[1]
IDS = (0x01000C14, 0x01000C15, 0x01000C16)
POSE = (66500.0, -91285.0, -2368.0, 0.0, 0.0, 0.0)


def main():
    path = ROOT / "tools/esp_manifest.json"
    m = json.loads(path.read_text())
    records = list(manifest_records(m))
    existing = {int(r["form_id"], 16): r for r in records}
    report = json.loads((ROOT / "mod/meshes/drivables/boat02/build_report.json").read_text())
    containers = next(g["records"] for g in m["groups"] if g["signature"] == "CONT")
    for fid, donor, edid, name, model in (
        (IDS[0], 0x01000BBB, "DrvBoat02", "Old Rusty Boat", "boat02_onebody.nif"),
        (IDS[1], 0x01000BBC, "DrvBoat02Hulk", "Old Rusty Boat Wreck", "boat02_hulk.nif")):
        if fid in existing and existing[fid].get("editor_id") != edid:
            raise ValueError(f"occupied form id {fid:08X}")
        record = deepcopy(existing[donor])
        record.update(form_id=f"{fid:08X}", editor_id=edid)
        record["subrecords"] = [
            {"type": "EDID", "text": edid + "\0"},
            {"type": "OBND", "hex": struct.pack("<6h", *report["bounds"]).hex()},
            {"type": "FULL", "text": name + "\0"},
            {"type": "MODL", "text": "drivables\\boat02\\" + model + "\0"},
            deepcopy(next(s for s in existing[donor]["subrecords"] if s["type"] == "DATA"))]
        containers[:] = [r for r in containers if int(r["form_id"], 16) != fid]
        containers.append(record)
    fid = IDS[2]
    edid = "DrvCottonwoodBoatREF"
    if fid in existing and existing[fid].get("editor_id") != edid:
        raise ValueError(f"occupied reference id {fid:08X}")
    persistent = existing[0x000846EA]["children"][0]["groups"][0]["records"]
    record = {"signature": "REFR", "form_id": f"{fid:08X}", "editor_id": edid,
        "flags": "00000400", "revision": "00000000", "version": 15, "unknown": 0,
        "subrecords": [{"type": "EDID", "text": edid + "\0"},
            {"type": "NAME", "hex": struct.pack("<I", IDS[0]).hex()},
            {"type": "DATA", "hex": struct.pack("<6f", *POSE).hex()}]}
    #distribution owns the existing placement and its preference parent
    if fid in existing:
        record = deepcopy(existing[fid])
    persistent[:] = [r for r in persistent if int(r["form_id"], 16) != fid]
    persistent.append(record)
    update_metadata(m)
    write_atomic(path, (json.dumps(m, indent="\t") + "\n").encode())
    write_atomic(ROOT / "dist/New Vegas Drivables.esm", build_esp(m))
    print(f"added Boat02 {IDS[0]:08X}, wreck {IDS[1]:08X}, Cottonwood reference {fid:08X} at {POSE}")


if __name__ == "__main__": main()
