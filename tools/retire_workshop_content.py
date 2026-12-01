#!/usr/bin/env python3

import json
import struct
from pathlib import Path

from make_esp import build_esp, build_record, manifest_records, update_metadata, value_bytes, write_atomic

ROOT = Path(__file__).resolve().parents[1]
WORKSHOP_QUEST_ID = 0x01000B62
VEHICLES = ("DrvSalvageCartREF", "DrvSalvageCarREF", "DrvCourierBicycleREF", "DrvPartsBuggyREF")
MIGRATION = ("DrvWorldQuest", "DrvWorldScript")
RETIRED_ENCOUNTERS = ("DrvFiendGangEncounter",)
#the courier encounter prototype left the plugin whole in a004d3b5b
COURIER_PROTOTYPE = ("DrvCourierEncounter", "DrvCourierEncounterScript", "DrvCourierNPC", "DrvCourierDrivers",
    "DrvCourierVehicles", "DrvCourierTravelA", "DrvCourierTravelB")
#containers built on another mod's meshes for the august constraint trials
TEST_RIGS = ("DrvXRETestRig", "DrvXREDonorRig", "DrvTowWreck")
REMOVED = {
    *COURIER_PROTOTYPE, *TEST_RIGS,
    "DrvMechanicNPC", "DrvMechanicREF", "DrvMechanicSandbox", "DrvResidentCourierNPC",
    "DrvCourierREF", "DrvCourierHome", "DrvCourierDelivery", "DrvCourierRest", "DrvNovacStop",
    "DrvDannerNPC", "DrvDannerREF", "DrvDannerPatrol", "DrvDannerDeathScript",
    "DrvGangGuard", "DrvGangGuardREF", "DrvGangGuardPatrol", "DrvCampMarker", "DrvCampTurn",
    "DrvPartsCrate", "DrvPartsCrateREF", "DrvStolenShipment", "DrvCartController", "DrvCarController",
    "DrvCartControllerREF", "DrvCarControllerREF", *VEHICLES, *MIGRATION,
}


def retire(manifest):
    records = list(manifest_records(manifest))
    original = {r["form_id"]: build_record(r) for r in records}
    ids = {r["editor_id"]: int(r["form_id"], 16) for r in records if r.get("editor_id")}
    quest_id = ids.get("DrvWorldQuest", WORKSHOP_QUEST_ID)
    removed_ids = {ids[name] for name in REMOVED if name in ids}

    def prune(group):
        kept = []
        for record in group["records"]:
            if int(record["form_id"], 16) in removed_ids:
                continue
            if record["signature"] in ("DIAL", "INFO") and any(
                s["type"] == "QSTI" and value_bytes(s) == struct.pack("<I", quest_id)
                for s in record["subrecords"]
            ):
                removed_ids.add(int(record["form_id"], 16))
                for child in record.get("children", []):
                    removed_ids.update(int(r["form_id"], 16) for r in child["records"])
                continue
            for child in record.get("children", []):
                prune(child)
            kept.append(record)
        group["records"] = kept
        for child in group.get("groups", []):
            prune(child)

    for group in manifest["groups"]:
        prune(group)
    remaining = {r["editor_id"]: r for r in manifest_records(manifest) if r.get("editor_id")}
    riders = remaining["DrvRiders"]
    riders["subrecords"] = [s for s in riders["subrecords"] if s["type"] != "LNAM"]
    anchor = remaining.get("DrvWorkshopMarker")
    if anchor:
        anchor["editor_id"] = "DrvTrafficAnchor"
        anchor["subrecords"] = [
            {"type": "EDID", "text": "DrvTrafficAnchor\0"} if s["type"] == "EDID" else s
            for s in anchor["subrecords"]
        ]
    for name in RETIRED_ENCOUNTERS:
        for sub in remaining[name]["subrecords"]:
            if sub["type"] == "DATA":
                data = bytearray(value_bytes(sub))
                #nvse GameForms.h: start-game-enabled combines running and run-after-reset.
                data[0] &= ~0x11
                sub.clear()
                sub.update(type="DATA", hex=data.hex())
    encounters = remaining["DrvEncounters"]
    retired_ids = {ids[name] for name in RETIRED_ENCOUNTERS}
    encounters["subrecords"] = [
        s for s in encounters["subrecords"]
        if s["type"] != "LNAM" or struct.unpack("<I", value_bytes(s))[0] not in retired_ids
    ]
    changed = {ids[name] for name in ("DrvRiders", "DrvEncounters", *RETIRED_ENCOUNTERS)}
    if "DrvWorkshopMarker" in ids:
        changed.add(ids["DrvWorkshopMarker"])
    for record in manifest_records(manifest):
        if int(record["form_id"], 16) not in changed:
            assert build_record(record) == original[record["form_id"]], f"unrelated record changed: {record.get('editor_id')}"
    return removed_ids


def main():
    path = ROOT / "tools/esp_manifest.json"
    manifest = json.loads(path.read_text())
    assert build_esp(manifest) == (ROOT / "dist/New Vegas Drivables.esm").read_bytes(), "manifest and ESP differ"
    removed = retire(manifest)
    update_metadata(manifest)
    write_atomic(path, (json.dumps(manifest, indent="\t") + "\n").encode())
    write_atomic(ROOT / "dist/New Vegas Drivables.esm", build_esp(manifest))
    print(f"workshop retired: {len(removed)} records removed; no compatibility vehicle refs or migration quest")


if __name__ == "__main__":
    main()
