#!/usr/bin/env python3
#adds the Tale of Two Wastelands karma hunt adoption quests to esp_manifest.json: Talon Company and Regulator vehicle
#lists and two quests appended to DrvEncounters. the squads come from the native HuntSquads watcher, which names the
#riders and counts each new squad in iSpan, so the scripts only seed. safe to rerun

import json
import sys

import add_encounter_records as records
from add_encounter_records import formsub
from add_hostile_encounter_records import (ENCOUNTER_VARS, ESM_SIGNATURES, MANIFEST, QUEST_DELAY, Resolver, compile_script, esm_index,
	manifest_index, quest, script_source)
from make_esp import manifest_blob_records, manifest_records, update_metadata

HORSES = ["DrvHorseCreature", "DrvHorseCreatureBlack", "DrvHorseCreatureGray", "DrvHorseCreatureGray2", "DrvHorseCreaturePalomino",
	"DrvHorseCreatureWhite"]
#repetition in a list is its weight
LISTS = [("DrvHitSquadTalonVehicles", ["DrvMotorcycle"] * 4 + ["DrvShuriken"] * 3 + ["DrvPatrolCar"]),
	("DrvHitSquadRegulatorVehicles", HORSES + ["DrvMotorcycle"] * 2)]

#iGate stays open, the native side holds squads outside sWorldspaces. iCategory 1 counts them as hostile groups
QUESTS = [("DrvHitSquadTalon", "Drivables Talon Company Hit Squad",
	[("rVehicles", "DrvHitSquadTalonVehicles"), ("iPlacement", 4), ("iMaxAlive", 3), ("fCooldown", 5), ("fWeight", 1),
	("fMountedChance", 0.25), ("iCategory", 1), ("iGate", 1)]),
	("DrvHitSquadRegulator", "Drivables Regulator Hit Squad",
	[("rVehicles", "DrvHitSquadRegulatorVehicles"), ("iPlacement", 4), ("iMaxAlive", 3), ("fCooldown", 5), ("fWeight", 1),
	("fMountedChance", 0.25), ("iCategory", 1), ("iGate", 1)])]
EXTRA_VARS = [("int", "iCategory")]


def names():
	result = [name for name, _ in LISTS]
	for name, *_ in QUESTS:
		result += [name, name + "Script"]
	return result


def resolver_for(index, ids):
	esm_by_edid, esm_by_id = esm_index(ESM_SIGNATURES)
	local = dict(index)
	kinds = {name: "FLST" for name, _ in LISTS}
	for name, *_ in QUESTS:
		kinds.update({name: "QUST", name + "Script": "SCPT"})
	local.update({name: (form_id, kinds[name]) for name, form_id in ids.items()})
	return Resolver(local, esm_by_edid, esm_by_id)


def add_hunts(manifest):
	index = manifest_index(manifest)
	wanted = names()
	present = [name for name in wanted if name in index]
	if present and len(present) != len(wanted):
		raise ValueError(f"manifest holds {present} without the rest of the hunt records")
	if present:
		ids = {name: index[name][0] for name in wanted}
	else:
		all_ids = [int(item["form_id"], 16) for item in manifest_records(manifest)]
		all_ids += [form_id for _, form_id in manifest_blob_records(manifest)]
		next_id = iter(range(max(value for value in all_ids if value >> 24 == 1) + 1, 0x01FFFFFF))
		ids = {name: next(next_id) for name in wanted}
	resolver = resolver_for(index, ids)

	def form(entry):
		value = resolver(entry)
		if value is None:
			raise ValueError(f"cannot resolve {entry}")
		return value[0]

	lists = records.group(manifest, "FLST")["records"]
	scripts = records.group(manifest, "SCPT")["records"]
	quests = records.group(manifest, "QUST")["records"]
	changed = False
	for name, entries in LISTS:
		fresh = records.form_list(ids[name], name, [form(entry) for entry in entries])
		current = next((item for item in lists if item["editor_id"] == name), None)
		if current is None:
			lists.append(fresh)
			changed = True
		elif current["subrecords"] != fresh["subrecords"]:
			current["subrecords"] = fresh["subrecords"]
			changed = True
	for name, full, seed in QUESTS:
		source = script_source(name + "Script", ENCOUNTER_VARS + EXTRA_VARS, seed, "")
		fresh, _ = compile_script(ids[name + "Script"], name + "Script", source, resolver)
		current = next((item for item in scripts if item["editor_id"] == name + "Script"), None)
		if current is None:
			scripts.append(fresh)
			quests.append(quest(ids[name], name, full, ids[name + "Script"], QUEST_DELAY))
			changed = True
		elif current["subrecords"] != fresh["subrecords"]:
			current["subrecords"] = fresh["subrecords"]
			changed = True
	encounters = next(item for item in lists if item["editor_id"] == "DrvEncounters")
	listed = {sub.get("hex") for sub in encounters["subrecords"] if sub["type"] == "LNAM"}
	for name, *_ in QUESTS:
		entry = formsub("LNAM", ids[name])
		if entry.get("hex") not in listed:
			encounters["subrecords"].append(entry)
			changed = True
	for name in wanted:
		print(f"{ids[name]:08X} {name}")
	return changed


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	if not add_hunts(manifest):
		print("hunt records already present and current")
		return
	update_metadata(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"record_count {manifest['record_count']}, sha256 {manifest['expected_sha256']}")


if __name__ == "__main__":
	sys.exit(main())
