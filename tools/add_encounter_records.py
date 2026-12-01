#!/usr/bin/env python3
#adds the encounter records to esp_manifest.json: the traffic encounter (vehicle FLST, driver LVLN,
#quest script compiled with the dialogue-editor compiler, quest, DrvEncounters FLST), then the courier
#and fiend gang encounters (travel PACKs and an NPC_ cloned from FalloutNV.esm, pools, scripts, quests)
#appended to DrvEncounters. safe to rerun, records already present are left alone except the traffic
#script, which is recompiled in place when its source changes

import itertools
import json
import struct
import sys
import zlib
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
COMPILER = Path("/mnt/d/plugins/dialogue-editor")
ESM = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm")

sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(COMPILER))
from make_esp import manifest_records, update_metadata
from script_compiler import ScriptCompiler, load_opcodes


VEHICLES = ["DrvRustyBicycle", "DrvSkateboard", "DrvUnicycle", "DrvWheelchair", "DrvPogo", "DrvHopper",
	"DrvHorseCreature", "DrvHorseCreatureBlack", "DrvHorseCreatureGray", "DrvHorseCreatureGray2",
	"DrvHorseCreaturePalomino", "DrvHorseCreatureWhite"]
#FalloutNV.esm NPC_: NVProspectorMale, NVProspectorFemale, NVProspectorMaleA, NVProspectorFemaleA, NVProspectorMaleB
DRIVERS = [0x001532FD, 0x001536D3, 0x00162B27, 0x001629B9, 0x00162B28]
#the ambient traffic quest is the one population whose rides go through the sRideShares group shares
TRAFFIC_SEED = [("rDrivers", "DrvTrafficDrivers"), ("rVehicles", "DrvTrafficVehicles"), ("iCount", 1), ("iMaxAlive", 3),
	("fCooldown", 20), ("fWeight", 1), ("iRideShares", 1)]
TRAFFIC_EXTRA = ["int iRideShares"]

COURIER_VEHICLES = ["DrvRustyBicycle", "DrvMotorcycle"]
GANG_VEHICLES = ["DrvBuggy", "DrvBuggy736", "DrvMotorcycle", "DrvDeathCar"]
#FalloutNV.esm: the Goodsprings map marker ref carries no EDID, PrimmMapMarker, NVProspectorMale,
#VProspectorDenPrimmReturnPM17Any (a bare Travel package) and EncFiendGun (hostile fiends, level scaled)
GOODSPRINGS_MARKER = 0x000CDF51
PRIMM_MARKER = 0x000CDF46
PROSPECTOR_NPC = 0x001532FD
TRAVEL_TEMPLATE = 0x00162C8B
FIEND_LVLN = 0x000F1C83

#declaration order is the contract, the dll looks the variables up by name
SCRIPT = """scn {name}

ref rDrivers
ref rVehicles
ref rMarkers
int iCount
int iMaxAlive
float fCooldown
float fWeight
int iPlacement
int iPersistent
float fLastSpawn
int iAlive
ref rLastLeader
int iInit
{extra}
Begin GameMode
	if iInit == 0
		set iInit to 1
{seed}	endif
End
"""


def hexsub(kind, data):
	return {"type": kind, "hex": data.hex()}


def textsub(kind, text):
	return {"type": kind, "text": text + "\0"}


def formsub(kind, form_id):
	return hexsub(kind, struct.pack("<I", form_id))


def record(signature, form_id, editor_id, subrecords):
	return {
		"signature": signature,
		"form_id": f"{form_id:08X}",
		"flags": "00000000",
		"revision": "00000000",
		"version": 15,
		"unknown": 0,
		"subrecords": subrecords,
		"editor_id": editor_id,
	}


def group(manifest, signature):
	for item in manifest["groups"]:
		if item["signature"] == signature:
			return item
	item = {"signature": signature, "header_hex": signature.encode("ascii").hex() + "00" * 12, "records": []}
	manifest["groups"].append(item)
	return item


def editor_ids(manifest):
	result = {}
	for item in manifest_records(manifest):
		edid = next((sub.get("text", "").rstrip("\0") for sub in item["subrecords"] if sub["type"] == "EDID"), "")
		if edid:
			result[edid] = int(item["form_id"], 16)
	return result


def split_subrecords(body):
	result = []
	pos = 0
	long_size = None
	while pos + 6 <= len(body):
		kind = body[pos:pos + 4].decode("ascii")
		size = struct.unpack_from("<H", body, pos + 4)[0]
		pos += 6
		if kind == "XXXX":
			long_size = struct.unpack_from("<I", body, pos)[0]
			pos += size
			continue
		if long_size is not None:
			size, long_size = long_size, None
		result.append((kind, body[pos:pos + size]))
		pos += size
	return result


#walks only the top level groups named in wanted, returns {(signature, form_id): subrecords}
def esm_records(wanted):
	data = ESM.read_bytes()
	found = {}
	pos = 0
	while pos < len(data) and len(found) < len(wanted):
		signature = data[pos:pos + 4]
		if signature == b"GRUP":
			size, label, kind = struct.unpack_from("<I4si", data, pos + 4)
			if kind == 0 and not any(label == key[0].encode("ascii") for key in wanted):
				pos += size
			else:
				pos += 24
			continue
		size, flags, form_id = struct.unpack_from("<III", data, pos + 4)
		key = (signature.decode("ascii"), form_id)
		if key in wanted:
			body = data[pos + 24:pos + 24 + size]
			if flags & 0x00040000:
				body = zlib.decompress(body[4:])
			found[key] = split_subrecords(body)
		pos += 24 + size
	missing = set(wanted) - set(found)
	if missing:
		raise ValueError(f"FalloutNV.esm is missing {sorted(missing)}")
	return found


#extra locals follow iInit so the indices of the shared ones never move
def compile_script(form_id, name, seed, refs, extra=()):
	source = SCRIPT.format(name=name, extra="".join(f"{line}\n" for line in extra),
		seed="".join(f"\t\tset {var} to {value}\n" for var, value in seed))
	compiler = ScriptCompiler(load_opcodes(), lambda edid: (refs[edid], None) if edid in refs else None)
	result = compiler.compile_full(source)
	built = ScriptCompiler.build_full_subrecords(result, script_type=1)
	subrecords = [{"type": kind, "text": data.decode("ascii")} if kind in ("EDID", "SCTX", "SCVR") else hexsub(kind, data)
		for kind, data in built]
	unused, ref_count, size, var_count, script_type, flags = struct.unpack("<IIIIHH", dict(built)["SCHR"])
	print(f"script {form_id:08X}: {var_count} variables, {size} bytes bytecode, {ref_count} refs, type {script_type}")
	return record("SCPT", form_id, result.script_name, subrecords)


#DATA: flags (start game enabled 0x01 | run after reset 0x10), priority, unused, delay seconds
def quest(form_id, editor_id, full, script_id):
	return record("QUST", form_id, editor_id, [textsub("EDID", editor_id), textsub("FULL", full),
		formsub("SCRI", script_id), hexsub("DATA", struct.pack("<BBHf", 0x11, 50, 0, 1.0))])


def form_list(form_id, editor_id, entries):
	return record("FLST", form_id, editor_id, [textsub("EDID", editor_id)] + [formsub("LNAM", entry) for entry in entries])


#the template keeps its PKDT apart from the flags, everything but EDID/PKDT/PLDT/PSDT is dropped
def travel_package(form_id, editor_id, template, marker, hour):
	kept = {kind: data for kind, data in template if kind in ("PKDT", "PLDT", "PSDT")}
	if len(kept) != 3 or len(kept["PKDT"]) != 12:
		raise ValueError(f"{editor_id}: template is not a 12-byte PKDT travel package")
	flags, kind, unused, behaviour, specific, pad = struct.unpack("<IBBHHH", kept["PKDT"])
	if kind != 6:
		raise ValueError(f"{editor_id}: template type {kind} is not Travel")
	#nvse GameForms.h: 0x2 must reach location, 0x4 must complete
	flags = (flags | 0x2) & ~0x4
	return record("PACK", form_id, editor_id, [
		textsub("EDID", editor_id),
		hexsub("PKDT", struct.pack("<IBBHHH", flags, kind, unused, behaviour, specific, pad)),
		hexsub("PLDT", struct.pack("<IIi", 0, marker, 500)),
		hexsub("PSDT", struct.pack("<bbBbi", -1, -1, 0, hour, 12)),
	])


#the clone keeps every subrecord of the template except the EDID and the package list
def courier_npc(form_id, editor_id, template, packages):
	subrecords = []
	packages_at = None
	for kind, data in template:
		if kind == "EDID":
			subrecords.append(textsub("EDID", editor_id))
		elif kind == "PKID":
			if packages_at is None:
				packages_at = len(subrecords)
		else:
			subrecords.append(hexsub(kind, data))
	if packages_at is None or not {"FGGS", "FGGA", "FGTS"} <= {item["type"] for item in subrecords}:
		raise ValueError(f"{editor_id}: template has no package list or no facegen")
	subrecords[packages_at:packages_at] = [formsub("PKID", package) for package in packages]
	return record("NPC_", form_id, editor_id, subrecords)


def add_traffic(manifest):
	edids = editor_ids(manifest)
	if "DrvEncounters" in edids:
		return False
	vehicles_id, drivers_id, script_id, quest_id, encounters_id = itertools.islice(itertools.count(max(edids.values()) + 1), 5)

	group(manifest, "FLST")["records"].append(form_list(vehicles_id, "DrvTrafficVehicles", [edids[name] for name in VEHICLES]))

	group(manifest, "LVLN")["records"].append(record("LVLN", drivers_id, "DrvTrafficDrivers",
		[textsub("EDID", "DrvTrafficDrivers"), hexsub("OBND", bytes(12)), hexsub("LVLD", b"\x00"), hexsub("LVLF", b"\x03")]
		+ [hexsub("LVLO", struct.pack("<HHIHH", 1, 0, form_id, 1, 0)) for form_id in DRIVERS]))

	group(manifest, "SCPT")["records"].append(compile_script(script_id, "DrvTrafficEncounterScript", TRAFFIC_SEED,
		{"DrvTrafficDrivers": drivers_id, "DrvTrafficVehicles": vehicles_id}, TRAFFIC_EXTRA))

	group(manifest, "QUST")["records"].append(quest(quest_id, "DrvTrafficEncounter", "Drivables Traffic", script_id))
	group(manifest, "FLST")["records"].append(form_list(encounters_id, "DrvEncounters", [quest_id]))

	for name, form_id in (("DrvTrafficVehicles", vehicles_id), ("DrvTrafficDrivers", drivers_id),
			("DrvTrafficEncounterScript", script_id), ("DrvTrafficEncounter", quest_id), ("DrvEncounters", encounters_id)):
		print(f"{form_id:08X} {name}")
	return True


#recompiles the traffic script already in the manifest in place, keeping its form id
def refresh_traffic(manifest):
	edids = editor_ids(manifest)
	script = next(item for item in group(manifest, "SCPT")["records"] if item.get("editor_id") == "DrvTrafficEncounterScript")
	fresh = compile_script(int(script["form_id"], 16), "DrvTrafficEncounterScript", TRAFFIC_SEED,
		{name: edids[name] for name in ("DrvTrafficDrivers", "DrvTrafficVehicles")}, TRAFFIC_EXTRA)
	if fresh["subrecords"] == script["subrecords"]:
		return False
	script["subrecords"] = fresh["subrecords"]
	print("recompiled DrvTrafficEncounterScript")
	return True


def add_courier_and_gang(manifest):
	edids = editor_ids(manifest)
	present = [name for name in ("DrvCourierEncounter", "DrvFiendGangEncounter") if name in edids]
	if len(present) == 2:
		return False
	if present:
		raise ValueError(f"manifest holds {present[0]} without its sibling")
	ids = itertools.count(max(edids.values()) + 1)
	travel_a, travel_b, npc_id, courier_drivers, courier_vehicles, courier_script, courier_quest = itertools.islice(ids, 7)
	gang_vehicles, gang_script, gang_quest = itertools.islice(ids, 3)

	templates = esm_records({("PACK", TRAVEL_TEMPLATE), ("NPC_", PROSPECTOR_NPC)})
	packages = group(manifest, "PACK")["records"]
	packages.append(travel_package(travel_a, "DrvCourierTravelA", templates[("PACK", TRAVEL_TEMPLATE)], GOODSPRINGS_MARKER, 6))
	packages.append(travel_package(travel_b, "DrvCourierTravelB", templates[("PACK", TRAVEL_TEMPLATE)], PRIMM_MARKER, 18))
	group(manifest, "NPC_")["records"].append(courier_npc(npc_id, "DrvCourierNPC", templates[("NPC_", PROSPECTOR_NPC)],
		[travel_a, travel_b]))

	lists = group(manifest, "FLST")["records"]
	lists.append(form_list(courier_drivers, "DrvCourierDrivers", [npc_id]))
	lists.append(form_list(courier_vehicles, "DrvCourierVehicles", [edids[name] for name in COURIER_VEHICLES]))
	lists.append(form_list(gang_vehicles, "DrvGangVehicles", [edids[name] for name in GANG_VEHICLES]))

	scripts = group(manifest, "SCPT")["records"]
	scripts.append(compile_script(courier_script, "DrvCourierEncounterScript",
		[("rDrivers", "DrvCourierDrivers"), ("rVehicles", "DrvCourierVehicles"), ("iCount", 1), ("iMaxAlive", 1),
		("fCooldown", 120), ("fWeight", 1), ("iPlacement", 0), ("iPersistent", 0)],
		{"DrvCourierDrivers": courier_drivers, "DrvCourierVehicles": courier_vehicles}))
	scripts.append(compile_script(gang_script, "DrvFiendGangEncounterScript",
		[("rDrivers", "EncFiendGun"), ("rVehicles", "DrvGangVehicles"), ("iCount", 3), ("iMaxAlive", 3),
		("fCooldown", 180), ("fWeight", 0.5), ("iPlacement", 0), ("iPersistent", 1)],
		{"EncFiendGun": FIEND_LVLN, "DrvGangVehicles": gang_vehicles}))

	quests = group(manifest, "QUST")["records"]
	quests.append(quest(courier_quest, "DrvCourierEncounter", "Drivables Courier", courier_script))
	quests.append(quest(gang_quest, "DrvFiendGangEncounter", "Drivables Fiend Gang", gang_script))

	encounters = next(item for item in lists if item["editor_id"] == "DrvEncounters")
	encounters["subrecords"] += [formsub("LNAM", courier_quest), formsub("LNAM", gang_quest)]

	for name, form_id in (("DrvCourierTravelA", travel_a), ("DrvCourierTravelB", travel_b), ("DrvCourierNPC", npc_id),
			("DrvCourierDrivers", courier_drivers), ("DrvCourierVehicles", courier_vehicles),
			("DrvCourierEncounterScript", courier_script), ("DrvCourierEncounter", courier_quest),
			("DrvGangVehicles", gang_vehicles), ("DrvFiendGangEncounterScript", gang_script), ("DrvFiendGangEncounter", gang_quest)):
		print(f"{form_id:08X} {name}")
	return True


def finalise(manifest):
	update_metadata(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"record_count {manifest['record_count']}, sha256 {manifest['expected_sha256']}")


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	traffic = add_traffic(manifest) or refresh_traffic(manifest)
	extra = add_courier_and_gang(manifest)
	if not traffic and not extra:
		print("encounter records already present")
		return
	finalise(manifest)


if __name__ == "__main__":
	main()
