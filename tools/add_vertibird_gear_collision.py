"""Build and register the parked vertibird's deployed gear collision."""
import json
import struct
from copy import deepcopy
from pathlib import Path

from build_gear_collision import build
from make_esp import manifest_records, update_metadata, build_esp, write_atomic

ROOT = Path(__file__).resolve().parents[1]
FORM = 0x01000C61
EDITOR = "DrvVertibirdGearCollision"


def main():
    path = ROOT / "tools/esp_manifest.json"
    manifest = json.loads(path.read_text())
    records = {int(r["form_id"], 16): r for r in manifest_records(manifest)}
    if FORM in records and records[FORM].get("editor_id") != EDITOR:
        raise ValueError(f"occupied form id {FORM:08X}")
    report = build("vertibird", "vertibird/vertibird_gear_collision.nif")
    record = deepcopy(records[0x01000C3D])
    record.update(form_id=f"{FORM:08X}", editor_id=EDITOR)
    record["subrecords"] = [
        {"type": "EDID", "text": EDITOR + "\0"},
        {"type": "OBND", "hex": struct.pack("<6h", *report["bounds"]).hex()},
        {"type": "MODL", "text": "drivables\\vertibird\\vertibird_gear_collision.nif\0"},
        {"type": "DATA", "hex": "00"}]
    group = next(g["records"] for g in manifest["groups"] if g["signature"] == "MSTT")
    group[:] = [r for r in group if int(r["form_id"], 16) != FORM]
    group.append(record)
    update_metadata(manifest)
    write_atomic(path, (json.dumps(manifest, indent="\t") + "\n").encode())
    write_atomic(ROOT / "dist/New Vegas Drivables.esm", build_esp(manifest))


if __name__ == "__main__":
    main()
