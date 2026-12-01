#!/usr/bin/env python3
"""Author the passive convoy populations: DrvPop* NPC_ records templating vanilla leveled lists, vehicle pools
weighted by repetition, destination form lists of settlement map markers, and the DrvPopCrimsonCaravan and
DrvPopMerchants quests with zone and thinning gates compiled in script, appended to DrvEncounters. Every driver
list is walked first and refused when it can resolve to a named, unique, quest or child actor. Safe to rerun,
records keep their form ids and are rebuilt in place."""
import json
import struct
import sys
import zlib
from collections import Counter

import add_encounter_records as records
import add_hostile_encounter_records as hostile
from add_encounter_records import ESM, MANIFEST, formsub, hexsub, split_subrecords
from make_esp import manifest_blob_records, manifest_records, update_metadata, write_atomic

#a vanilla NPC_ templating a leveled list with every template flag
TEMPLATED_SHAPE = "LvlNCRHeavyTrooper"
TEMPLATE_ALL = 0x03FF
ESSENTIAL = 0x00000002
RACE_CHILD = 0x00000004

#the Goodsprings map marker ref carries no editor id
GOODSPRINGS_MARKER = 0x000CDF51
#persistent refs in FalloutNV.esm, they live inside WRLD cell groups so they are not walked by edid
REFS = {"CrimsonCaravanMapMarker": 0x000EEC30, "MojaveOutpostMapMarker": 0x000CDF4F, "188MapMarker": 0x000E7795,
	"SloanMapMarker": 0x000E62DF, "NovacMapMarker": 0x0009289B, "PrimmMapMarker": 0x000CDF46,
	"BoulderCityMapMarker": 0x000CDF06, "FreesideMapMarker": 0x0013A66A,
	"CampMcCarranMapMarker": 0x000F3775, "AliceMcLaffertyREF": 0x000EC7B8,
	"CottonwoodCoveMapMarker": 0x0012B3C7, "SearchlightMapMarker": 0x000CDF02, "Highway95VipersMapMarker": 0x00155E0A,
	"BonnieSpringsMapMarker": 0x0013C6D5, "WestsideWestEntranceMapMarker": 0x0015EC5A, "NiptonMapMarker": 0x000CDF13,
	"VHDMapMarkerREF": 0x00135E5F, "BitterSpringsMarkerREF": 0x000CDF0A, "CampGolfMapMarker": 0x000CDF05}

#(editor id, FalloutNV.esm leveled list)
NPCS = [("DrvPopCaravanTrader", "VarCrimsonCaravanTrader"),
	("DrvPopCaravanGuard", "VarCrimsonCaravanGuard"),
	("DrvPopMerchant", "VarMerchantTravelerAllGroups"),
	("DrvPopMercenary", "VarMercenaryAllGroups"),
	("DrvPopLegionDecanus", "VarLegionWastelandDecanusT1"),
	("DrvPopLegionRecruit", "VarLegionWastelandRecruit"),
	("DrvPopLegionVeteran", "VarLegionWastelandVeteran"),
	("DrvPopKhanRider", "VarVRRCGreatKhan1"),
	("DrvPopNCRPatrolLeader", "VarNCRTrooperLeader"),
	("DrvPopNCRTrooper", "VarNCRWastelandTrooperAllT1")]

#a trader the Legion deals with: FortDaleBarton's factions. vMojaveCivilianFaction, which every vanilla prospector and
#merchant carries, and VCaesarsLegionFaction each list the other as an enemy
NEUTRAL_TRADER = ("DrvPopNeutralTrader", "VarMerchantTravelerAllGroups",
	["vMojaveCivilianDialogueFaction", "vMojaveCivilianTraderDialogueFaction"])
USE_FACTIONS = 0x0004

HORSES = ["DrvHorseCreature", "DrvHorseCreatureBlack", "DrvHorseCreatureGray", "DrvHorseCreatureGray2",
	"DrvHorseCreaturePalomino", "DrvHorseCreatureWhite"]

#repetition in a list is its weight
#a convoy is led by a hauler, an old car or a lone horse
LISTS = [("DrvPopCaravanVehicles", ["DrvTruckFlatbed"] * 2 + ["DrvTruckArmy", "DrvOldRustyCar", "DrvHighwayman",
		"DrvHorseCreaturePalomino", "DrvHorseCreatureBlack"]),
	("DrvPopCaravanEscorts", ["DrvMotorcycle"] * 3 + HORSES),
	#drivers an ambient rider is drawn from where the residents would attack its own
	("DrvNeutralRiders", [NEUTRAL_TRADER[0]]),
	("DrvPopCaravanDestinations", ["CrimsonCaravanMapMarker", "MojaveOutpostMapMarker", "188MapMarker", "SloanMapMarker",
		"NovacMapMarker", "PrimmMapMarker"]),
	("DrvPopMerchantVehicles", ["DrvTruckFlatbed"] * 2 + ["DrvOldRustyCar"] * 2 + ["DrvHighwayman", "DrvHorseCreature",
		"DrvHorseCreatureGray2"]),
	("DrvPopMerchantEscorts", ["DrvMotorcycle"] * 2 + ["DrvHorseCreature", "DrvHorseCreatureGray2", "DrvHorseCreatureWhite"]),
	("DrvPopMerchantDestinations", [GOODSPRINGS_MARKER, "PrimmMapMarker", "NovacMapMarker", "SloanMapMarker",
		"BoulderCityMapMarker", "CrimsonCaravanMapMarker", "MojaveOutpostMapMarker", "188MapMarker", "FreesideMapMarker",
		"BitterSpringsMarkerREF"]),
	("DrvPopLegionMounts", ["DrvHorseCreature", "DrvHorseCreatureBlack", "DrvHorseCreatureGray", "DrvHorseCreaturePalomino"]),
	("DrvPopLegionChariots", ["DrvMotorChariot"]),
	("DrvPopLegionDestinations", ["CottonwoodCoveMapMarker", "SearchlightMapMarker", "Highway95VipersMapMarker", "NiptonMapMarker"]),
	("DrvPopKhanBikes", ["DrvScrambler", "DrvShuriken"]),
	("DrvPopKhanDestinations", ["BonnieSpringsMapMarker", "WestsideWestEntranceMapMarker"]),
	("DrvPopNCRPatrolVehicles", ["DrvJeepArmy"]),
	("DrvPopPeddlerRides", ["DrvRustyBicycle"] * 3 + ["DrvHorseCreature", "DrvHorseCreatureGray2"]),
	#a towing merchant's horse draws the cart, a hitched car the cargo trailer
	("DrvPopMerchantTrailers", ["DrvTrailerM8A1", "DrvCartWooden"]),
	("DrvPopNCRPatrolDestinations", ["MojaveOutpostMapMarker", "PrimmMapMarker", "188MapMarker", "BoulderCityMapMarker",
		"NovacMapMarker", "NiptonMapMarker", "VHDMapMarkerREF", "BitterSpringsMarkerREF", "CampGolfMapMarker"])]

IN_MOJAVE = hostile.IN_MOJAVE
#the vegas ring, then the long 15 south through jean and primm to the mojave outpost
CARAVAN_ZONE = ("Player.GetDistance FreesideMapMarker < 45000 || Player.GetDistance CampMcCarranMapMarker < 35000"
	" || Player.GetDistance SloanMapMarker < 32000 || Player.GetDistance PrimmMapMarker < 30000"
	" || Player.GetDistance MojaveOutpostMapMarker < 25000")

#legion ground: cottonwood cove, searchlight and the 95 north of it
LEGION_ZONE = ("Player.GetDistance SearchlightMapMarker < 60000 || Player.GetDistance CottonwoodCoveMapMarker < 40000"
	" || Player.GetDistance Highway95VipersMapMarker < 40000")
#the road from bonnie springs under red rock into the west side
KHAN_ZONE = "Player.GetDistance BonnieSpringsMapMarker < 70000 || Player.GetDistance WestsideWestEntranceMapMarker < 60000"
#the republic's roads: the outpost and primm, the 188, boulder city and novac
NCR_ZONE = ("Player.GetDistance MojaveOutpostMapMarker < 30000 || Player.GetDistance PrimmMapMarker < 30000"
	" || Player.GetDistance 188MapMarker < 40000 || Player.GetDistance BoulderCityMapMarker < 30000"
	" || Player.GetDistance NovacMapMarker < 30000")

EXTRA = [("ref", "rDestinations"), ("int", "iCategory"), ("float", "fDensity"), ("int", "iSizing"), ("ref", "rLeaders"),
	("float", "fLeaderChance"), ("float", "fHaltSeconds"), ("ref", "rTrailers"), ("float", "fTrailerChance"),
	("ref", "rPassengers"), ("int", "iPassengers")]

#a patrol grows with the player: one rider, two from level 10, three from 20, four from 30
LEVEL_SIZE = ("\tset iCount to 1\n\tif Player.GetLevel >= 10\n\t\tset iCount to 2\n\tendif\n"
	"\tif Player.GetLevel >= 20\n\t\tset iCount to 3\n\tendif\n\tif Player.GetLevel >= 30\n\t\tset iCount to 4\n\tendif\n")
#the patrol jeep's crew beside its driver: none, one passenger from level 10, two from 20, three from 30
CREW_SIZE = ("\tset iPassengers to 0\n\tif Player.GetLevel >= 10\n\t\tset iPassengers to 1\n\tendif\n"
	"\tif Player.GetLevel >= 20\n\t\tset iPassengers to 2\n\tendif\n\tif Player.GetLevel >= 30\n\t\tset iPassengers to 3\n\tendif\n")
#veterans ride from level 17, when one patrol in ten is led by the chariot
LEGION_RANKS = ("\tif Player.GetLevel >= 17\n\t\tset fLeaderChance to 0.1\n\t\tset rEscortDrivers to DrvPopLegionVeteran\n"
	"\telse\n\t\tset fLeaderChance to 0\n\t\tset rEscortDrivers to DrvPopLegionRecruit\n\tendif\n")

#(quest editor id, name, seeds, per tick logic)
QUESTS = [
	("DrvPopCrimsonCaravan", "Drivables Crimson Caravan",
		[("rDrivers", "DrvPopCaravanTrader"), ("rVehicles", "DrvPopCaravanVehicles"), ("rEscorts", "DrvPopCaravanEscorts"),
		("rEscortDrivers", "DrvPopCaravanGuard"), ("rDestinations", "DrvPopCaravanDestinations"), ("iCount", 3),
		("iMaxAlive", 3), ("iPlacement", 6), ("iCategory", 2), ("fCooldown", 600), ("fWeight", 0.5)],
		hostile.gate_logic(f"{IN_MOJAVE} && ({CARAVAN_ZONE})")
		+ "\tif AliceMcLaffertyREF.GetDead == 1\n\t\tset fDensity to 0.5\n\telse\n\t\tset fDensity to 1\n\tendif\n"),
	("DrvPopMerchants", "Drivables Travelling Merchants",
		[("rDrivers", "DrvPopMerchant"), ("rVehicles", "DrvPopMerchantVehicles"), ("rEscorts", "DrvPopMerchantEscorts"),
		("rEscortDrivers", "DrvPopMercenary"), ("rDestinations", "DrvPopMerchantDestinations"), ("iCount", 2),
		("iMaxAlive", 2), ("iPlacement", 6), ("iCategory", 2), ("fCooldown", 420), ("fWeight", 0.6),
		("rTrailers", "DrvPopMerchantTrailers"), ("fTrailerChance", 0.1)],
		hostile.gate_logic(IN_MOJAVE) + "\tset fDensity to 1\n"),
	("DrvPopLegionPatrol", "Drivables Legion Patrol",
		[("rDrivers", "DrvPopLegionDecanus"), ("rVehicles", "DrvPopLegionMounts"), ("rEscortDrivers", "DrvPopLegionRecruit"),
		("rLeaders", "DrvPopLegionChariots"), ("rDestinations", "DrvPopLegionDestinations"), ("iCount", 1), ("iMaxAlive", 4),
		("iPlacement", 6), ("iCategory", 2), ("fCooldown", 480), ("fWeight", 0.6), ("iSizing", 1), ("fHaltSeconds", 60)],
		hostile.gate_logic(f"{IN_MOJAVE} && ({LEGION_ZONE})") + LEVEL_SIZE + LEGION_RANKS + "\tset fDensity to 1\n"),
	("DrvPopKhanPack", "Drivables Great Khan Riders",
		[("rDrivers", "DrvPopKhanRider"), ("rVehicles", "DrvPopKhanBikes"), ("rDestinations", "DrvPopKhanDestinations"),
		("iCount", 3), ("iMaxAlive", 3), ("iPlacement", 6), ("iCategory", 2), ("fCooldown", 480), ("fWeight", 0.6), ("iSizing", 2),
		("fHaltSeconds", 60)],
		hostile.gate_logic(f"{IN_MOJAVE} && ({KHAN_ZONE})") + "\tset fDensity to 1\n"),
	("DrvPopNCRPatrol", "Drivables NCR Patrol",
		[("rDrivers", "DrvPopNCRPatrolLeader"), ("rVehicles", "DrvPopNCRPatrolVehicles"),
		("rDestinations", "DrvPopNCRPatrolDestinations"), ("iCount", 1), ("iMaxAlive", 1), ("iPlacement", 6), ("iCategory", 2),
		("fCooldown", 480), ("fWeight", 0.6), ("iSizing", 1), ("fHaltSeconds", 60), ("rPassengers", "DrvPopNCRTrooper")],
		hostile.gate_logic(f"{IN_MOJAVE} && ({NCR_ZONE})") + CREW_SIZE + "\tset fDensity to 1\n"),
	#a lone trader with no escort rides as an ordinary rider, most of all on the early roads
	("DrvPopPeddler", "Drivables Peddlers",
		[("rDrivers", "DrvPopMerchant"), ("rVehicles", "DrvPopPeddlerRides"), ("rDestinations", "DrvPopMerchantDestinations"),
		("iCount", 1), ("iMaxAlive", 2), ("iPlacement", 6), ("iCategory", 0), ("fCooldown", 300), ("fWeight", 1)],
		hostile.gate_logic(IN_MOJAVE) + "\tif Player.GetLevel >= 9\n\t\tset fWeight to 0.4\n\telse\n\t\tset fWeight to 1\n\tendif\n"
		+ "\tset fDensity to 1\n"),
]


def esm_body(data, pos, size, flags):
	body = data[pos + 24:pos + 24 + size]
	if not flags & 0x00040000:
		return body
	try:
		return zlib.decompress(body[4:])
	except zlib.error:
		return zlib.decompressobj(-15).decompress(body[6:])


#every NPC_ base an ACHR places anywhere in FalloutNV.esm, cell and worldspace groups included
def placed_bases():
	data = ESM.read_bytes()
	placed = Counter()
	pos = 0
	while pos < len(data):
		signature = data[pos:pos + 4]
		size = struct.unpack_from("<I", data, pos + 4)[0]
		if signature == b"GRUP":
			pos += 24
			continue
		if signature == b"ACHR":
			flags = struct.unpack_from("<I", data, pos + 8)[0]
			name = next((value for kind, value in split_subrecords(esm_body(data, pos, size, flags)) if kind == "NAME"), None)
			if name:
				placed[struct.unpack("<I", name)[0]] += 1
		pos += 24 + size
	return placed


class ActorSafety:
	"""Why a leveled list could resolve to an actor a population must never spawn: essential (quest), a child race,
	a base placed in the world (unique) or a name no other base carries (named), over every entry and template."""

	def __init__(self, by_id, placed):
		self.by_id = by_id
		self.placed = placed
		self.names = Counter(self.field(item, "FULL") for item in by_id.values() if item[0] == "NPC_" and self.field(item, "FULL"))

	@staticmethod
	def field(item, kind):
		return next((value for name, value in item[2] if name == kind), None)

	def edid(self, form_id):
		item = self.by_id.get(form_id)
		value = self.field(item, "EDID") if item else None
		return value.rstrip(b"\0").decode("cp1252") if value else f"{form_id:08X}"

	def refusals(self, form_id, trail=()):
		if form_id in trail:
			return []
		trail = trail + (form_id,)
		path = " > ".join(self.edid(i) for i in trail)
		item = self.by_id.get(form_id)
		if item is None or item[0] not in ("NPC_", "LVLN"):
			return [f"{path}: not an NPC_ or LVLN"]
		found = []
		if item[0] == "LVLN":
			for kind, value in item[2]:
				if kind == "LVLO":
					found += self.refusals(struct.unpack_from("<I", value, 4)[0], trail)
			return found
		flags = struct.unpack_from("<I", self.field(item, "ACBS"), 0)[0]
		if flags & ESSENTIAL:
			found.append(f"{path}: essential (quest)")
		race = self.field(item, "RNAM")
		race_item = self.by_id.get(struct.unpack("<I", race)[0]) if race else None
		if race_item and struct.unpack_from("<I", self.field(race_item, "DATA"), 32)[0] & RACE_CHILD:
			found.append(f"{path}: child race {self.edid(race_item[1])}")
		if self.placed.get(form_id):
			found.append(f"{path}: placed in the world {self.placed[form_id]} times (unique)")
		name = self.field(item, "FULL")
		if name and self.names[name] == 1:
			found.append(f"{path}: the only base named {name.rstrip(bytes(1)).decode('cp1252')!r} (named)")
		template = self.field(item, "TPLT")
		if template:
			found += self.refusals(struct.unpack("<I", template)[0], trail)
		return found

	def leaves(self, form_id, trail=()):
		item = self.by_id.get(form_id)
		if form_id in trail or item is None or item[0] != "LVLN":
			return {form_id}
		result = set()
		for kind, value in item[2]:
			if kind == "LVLO":
				result |= self.leaves(struct.unpack_from("<I", value, 4)[0], trail + (form_id,))
		return result


#the vanilla templated shape keeps its subrecords, the template points at the list and supplies everything, or
#everything but the factions when the record names its own
def templated_npc(form_id, editor_id, shape, template, factions=()):
	subrecords = []
	for kind, value in shape:
		if kind == "EDID":
			subrecords.append(records.textsub("EDID", editor_id))
		elif kind == "TPLT":
			subrecords.append(formsub("TPLT", template))
		elif kind == "ACBS":
			flags = TEMPLATE_ALL & ~USE_FACTIONS if factions else TEMPLATE_ALL
			subrecords.append(hexsub(kind, value[:22] + struct.pack("<H", flags) + value[24:]))
			subrecords += [hexsub("SNAM", struct.pack("<IB3x", faction, 0)) for faction in factions]
		elif kind in ("PKID", "SCRI", "CNTO", "COED", "SNAM", "FULL"):
			continue
		else:
			subrecords.append(hexsub(kind, value))
	return records.record("NPC_", form_id, editor_id, subrecords)


def new_editor_ids():
	names = [name for name, _ in NPCS] + [NEUTRAL_TRADER[0]] + [name for name, _ in LISTS]
	for name, *_ in QUESTS:
		names += [name, name + "Script"]
	return names


def apply(manifest):
	index = hostile.manifest_index(manifest)
	own = [int(item["form_id"], 16) for item in manifest_records(manifest)] + [fid for _, fid in manifest_blob_records(manifest)]
	next_id = [max(fid for fid in own if fid >> 24 == 1) + 1]

	def claim(editor_id):
		if editor_id in index:
			return index[editor_id][0]
		next_id[0] += 1
		return next_id[0] - 1

	def place(records_list, record):
		records_list[:] = [item for item in records_list if item["form_id"] != record["form_id"]]
		records_list.append(record)

	names = new_editor_ids()
	ids = {name: claim(name) for name in names}
	esm_by_edid, esm_by_id = hostile.esm_index(hostile.ESM_SIGNATURES | {"RACE", "FACT"})
	safety = ActorSafety(esm_by_id, placed_bases())

	refused = []
	npcs = records.group(manifest, "NPC_")["records"]
	shape = esm_by_edid[TEMPLATED_SHAPE.lower()]
	assert shape[0] == "NPC_" and safety.field(shape, "TPLT") and esm_by_id[struct.unpack("<I", safety.field(shape, "TPLT"))[0]][0] == "LVLN"
	for name, list_edid in NPCS:
		item = esm_by_edid.get(list_edid.lower())
		if item is None or item[0] != "LVLN":
			raise ValueError(f"{list_edid} is not a leveled NPC list in FalloutNV.esm")
		found = safety.refusals(item[1])
		leaves = safety.leaves(item[1])
		print(f"{list_edid} {item[1]:08X}: {len(leaves)} actor bases, " + ("refused" if found else "safe"))
		for line in found:
			print(f"  {line}")
		refused += found
		place(npcs, templated_npc(ids[name], name, shape[2], item[1]))
	if refused:
		raise ValueError(f"{len(refused)} leveled list entries can resolve to a named, unique, quest or child actor")
	name, list_edid, faction_edids = NEUTRAL_TRADER
	factions = []
	for edid in faction_edids:
		item = esm_by_edid.get(edid.lower())
		if item is None or item[0] != "FACT":
			raise ValueError(f"{edid} is not a faction in FalloutNV.esm")
		factions.append(item[1])
	place(npcs, templated_npc(ids[name], name, shape[2], esm_by_edid[list_edid.lower()][1], factions))

	local = {name: value for name, value in index.items()}
	local.update({name: (form_id, "REFR") for name, form_id in REFS.items()})
	kinds = {name: "NPC_" for name, _ in NPCS}
	kinds[NEUTRAL_TRADER[0]] = "NPC_"
	kinds.update({name: "FLST" for name, _ in LISTS})
	for name, *_ in QUESTS:
		kinds.update({name: "QUST", name + "Script": "SCPT"})
	local.update({name: (ids[name], kinds[name]) for name in names})
	resolver = hostile.Resolver(local, esm_by_edid, esm_by_id)

	lists = records.group(manifest, "FLST")["records"]
	for name, entries in LISTS:
		members = []
		for entry in entries:
			value = (entry,) if isinstance(entry, int) else resolver(entry)
			if value is None:
				raise ValueError(f"{name}: cannot resolve {entry}")
			members.append(value[0])
		place(lists, records.form_list(ids[name], name, members))

	scripts = records.group(manifest, "SCPT")["records"]
	quests = records.group(manifest, "QUST")["records"]
	for name, full, seed, logic in QUESTS:
		source = hostile.script_source(name + "Script", hostile.ENCOUNTER_VARS + EXTRA, seed, logic)
		script, _ = hostile.compile_script(ids[name + "Script"], name + "Script", source, resolver)
		place(scripts, script)
		place(quests, hostile.quest(ids[name], name, full, ids[name + "Script"], hostile.QUEST_DELAY))

	encounters = next(item for item in lists if item["editor_id"] == "DrvEncounters")
	for name, *_ in QUESTS:
		if formsub("LNAM", ids[name]) not in encounters["subrecords"]:
			encounters["subrecords"].append(formsub("LNAM", ids[name]))
	for name in names:
		print(f"{ids[name]:08X} {name}")
	update_metadata(manifest)


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	apply(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode("utf-8"))
	print(f"record_count {manifest['record_count']}, sha256 {manifest['expected_sha256']}")


if __name__ == "__main__":
	sys.exit(main())
