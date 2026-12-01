#!/usr/bin/env python3
"""Add the Mojave Express courier line encounter: its courier, the mounts couriers ride and the journey quest.
The line's roads come from tools/build_courier_line.py."""
import struct

import add_encounter_records as records
from add_journey_records import editor_ids
from make_esp import manifest_blob_records, manifest_records, value_bytes
import json

#FalloutNV.esm: Daniel Wyand's courier clothes and Johnson Nash's revolver
OUTFIT = 0x000EF1CB
REVOLVER = 0x00096C47
WASTELAND_NV = 0x000DA726
#ACBS template flags taken from the template: traits, stats, actor effects, ai data, model. the courier keeps its own
#name, inventory, factions, packages and base data
TEMPLATE_FLAGS = 0x01 | 0x02 | 0x08 | 0x10 | 0x40
#ACBS flags: level scales with the player
PC_LEVEL_MULT = 0x80
VEHICLES = ["DrvMotorcycle", "DrvHorseCreature", "DrvHorseCreatureBlack"]


def courier(form_id, template):
	subrecords = []
	for sub in template["subrecords"]:
		kind = sub["type"]
		data = value_bytes(sub)
		if kind == "EDID":
			subrecords.append(records.textsub("EDID", "DrvMojaveExpressCourier"))
		elif kind == "OBND":
			subrecords += [records.hexsub("OBND", data), records.textsub("FULL", "Mojave Express Courier")]
		elif kind == "ACBS":
			flags, fatigue, barter, level, low, high, speed, karma, disposition, used = struct.unpack("<IHHhHHHfhH", data)
			subrecords.append(records.hexsub("ACBS", struct.pack("<IHHhHHHfhH", PC_LEVEL_MULT, fatigue, barter, 1000, 1, 0,
				speed, 0.0, disposition, TEMPLATE_FLAGS)))
		elif kind == "EAMT":
			subrecords += [records.hexsub("EAMT", data), records.hexsub("CNTO", struct.pack("<Ii", OUTFIT, 1)),
				records.hexsub("CNTO", struct.pack("<Ii", REVOLVER, 1))]
		else:
			subrecords.append(records.hexsub(kind, data))
	return records.record("NPC_", form_id, "DrvMojaveExpressCourier", subrecords)


def main():
	manifest = json.loads(records.MANIFEST.read_text(encoding="utf-8"))
	ids = editor_ids(manifest)
	if "DrvMojaveExpressJourney" in ids:
		print(f"{ids['DrvMojaveExpressJourney']:08X} DrvMojaveExpressJourney already present")
		return
	taken = [int(r["form_id"], 16) for r in manifest_records(manifest)] + [form_id for _, form_id in manifest_blob_records(manifest)]
	first = max(value for value in taken if value >> 24 == 1) + 1
	npc, couriers, vehicles, script, quest = range(first, first + 5)
	template = next(r for r in records.group(manifest, "NPC_")["records"] if r.get("editor_id") == "DrvTrafficWastelander")
	records.group(manifest, "NPC_")["records"].append(courier(npc, template))
	lists = records.group(manifest, "FLST")["records"]
	lists.append(records.form_list(couriers, "DrvMojaveExpressCouriers", [npc]))
	lists.append(records.form_list(vehicles, "DrvMojaveExpressVehicles", [ids[name] for name in VEHICLES]))
	records.group(manifest, "SCPT")["records"].append(records.compile_script(script, "DrvMojaveExpressJourneyScript", [
		("rDrivers", "DrvMojaveExpressCouriers"), ("rVehicles", "DrvMojaveExpressVehicles"),
		("iCount", 1), ("iMaxAlive", 1), ("fCooldown", 240), ("fWeight", 1), ("iPlacement", 3), ("iPersistent", 1)],
		{"DrvMojaveExpressCouriers": couriers, "DrvMojaveExpressVehicles": vehicles}))
	record = records.quest(quest, "DrvMojaveExpressJourney", "Mojave Express", script)
	#getinworldspace on the quest's player subject, the mojave
	record["subrecords"].append(records.hexsub("CTDA", struct.pack("<B3xfH2xIIII", 0, 1.0, 310, WASTELAND_NV, 0, 0, 0)))
	records.group(manifest, "QUST")["records"].append(record)
	director = next(r for r in lists if r["editor_id"] == "DrvEncounters")
	director["subrecords"].append(records.formsub("LNAM", quest))
	records.finalise(manifest)
	for name, form_id in (("DrvMojaveExpressCourier", npc), ("DrvMojaveExpressCouriers", couriers),
			("DrvMojaveExpressVehicles", vehicles), ("DrvMojaveExpressJourneyScript", script), ("DrvMojaveExpressJourney", quest)):
		print(f"{form_id:08X} {name}")


if __name__ == "__main__":
	main()
