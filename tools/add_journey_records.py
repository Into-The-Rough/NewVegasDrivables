#!/usr/bin/env python3
"""Add the dormant bicycle pilot encounter; roads and stop markers are surveyed separately."""
import json
import struct
from pathlib import Path

import add_encounter_records as records
from make_esp import manifest_records, manifest_blob_records, update_metadata


def editor_ids(manifest):
    result = {}
    for record in manifest_records(manifest):
        edid = next((s.get("text", "").rstrip("\0") for s in record["subrecords"] if s["type"] == "EDID"), "")
        if edid:
            result[edid] = int(record["form_id"], 16)
    return result


def main():
    manifest = json.loads(records.MANIFEST.read_text())
    ids = editor_ids(manifest)
    if "DrvBicycleJourney" not in ids:
        all_ids = [int(r["form_id"], 16) for r in manifest_records(manifest)]
        all_ids += [form_id for _, form_id in manifest_blob_records(manifest)]
        next_id = max(value for value in all_ids if value >> 24 == 1) + 1
        vehicles, script, quest = range(next_id, next_id + 3)
        records.group(manifest, "FLST")["records"].append(
            records.form_list(vehicles, "DrvJourneyBicycles", [ids["DrvRustyBicycle"]]))
        records.group(manifest, "SCPT")["records"].append(records.compile_script(script, "DrvBicycleJourneyScript", [
            ("rDrivers", "DrvTrafficDrivers"), ("rVehicles", "DrvJourneyBicycles"),
            ("iCount", 1), ("iMaxAlive", 1), ("fCooldown", 120), ("fWeight", 1),
            ("iPlacement", 3), ("iPersistent", 1)],
            {"DrvTrafficDrivers": ids["DrvTrafficDrivers"], "DrvJourneyBicycles": vehicles}))
        record = records.quest(quest, "DrvBicycleJourney", "Bicycle Journey", script)
        #getinworldspace uses the quest's player subject; parameter is the verified mojave world
        record["subrecords"].append(records.hexsub("CTDA", struct.pack("<B3xfH2xIIII", 0, 1.0, 310, 0xDA726, 0, 0, 0)))
        records.group(manifest, "QUST")["records"].append(record)
        director = next(r for r in records.group(manifest, "FLST")["records"] if r["editor_id"] == "DrvEncounters")
        director["subrecords"].append(records.formsub("LNAM", quest))
        update_metadata(manifest)
        records.MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n")
        ids = editor_ids(manifest)
    path = records.ROOT / "config/drivables/journeys/novac188.ini"
    text = path.read_text()
    lines = [f"sQuest=New Vegas Drivables.esm:{ids['DrvBicycleJourney'] & 0xFFFFFF:06X}" if line.startswith("sQuest=") else line
             for line in text.splitlines()]
    path.write_text("\n".join(lines) + "\n")
    print(f"{ids['DrvBicycleJourney']:08X} DrvBicycleJourney (roads unapproved until surveyed)")


if __name__ == "__main__":
    main()
