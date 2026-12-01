#!/usr/bin/env python3
#adds the hostile encounter records to esp_manifest.json: the DrvState quest the dll publishes ride state into,
#boss corner messages, cloned boss NPC_s, rider/vehicle/driver FLSTs, then the hit squad, air hunt, alien
#dogfight and boss quests with gating compiled in script, appended to DrvEncounters. safe to rerun

import json
import re
import struct
import sys
import zlib

import add_encounter_records as records
from add_encounter_records import ESM, MANIFEST, formsub, hexsub, split_subrecords, textsub
from make_esp import manifest_blob_records, manifest_records, update_metadata
from script_compiler import ScriptCompiler, load_opcodes, TYPE_GLOBAL, TYPE_PLAIN_REF, TYPE_REF, TYPE_SHORT, TYPE_FLOAT


#persistent map marker refs in FalloutNV.esm, they live inside WRLD cell groups so they are not walked
MARKERS = {"Vault3MapMarkerREF": 0x000CDF2A, "CottonwoodCoveMapMarker": 0x0012B3C7,
	"NiptonMapMarker": 0x000CDF13, "MojaveOutpostMapMarker": 0x000CDF4F}
NCR_RIDERS = [0x0015F438, 0x0015F439, 0x0015F43C, 0x0015F43B]
LEGION_RIDERS = [0x00163414, 0x00163417, 0x00163416, 0x00163415]
QUEST_DELAY = 0.25
BOSS_LEVEL_BUMP = 4
#percent of a boss's rolls that send it out
BOSS_CHANCE = 5

ENCOUNTER_VARS = [("ref", "rDrivers"), ("ref", "rVehicles"), ("ref", "rMarkers"), ("int", "iCount"), ("int", "iMaxAlive"),
	("float", "fCooldown"), ("float", "fWeight"), ("int", "iPlacement"), ("int", "iPersistent"), ("float", "fLastSpawn"),
	("int", "iAlive"), ("ref", "rLastLeader"), ("ref", "rRiders"), ("ref", "rEscorts"), ("ref", "rEscortDrivers"),
	("ref", "rBorrow"), ("int", "iHostile"), ("float", "fLeash"), ("int", "iDefeated"), ("float", "fMountedChance"),
	("int", "iSpan"), ("int", "iRolledSpan"), ("int", "iMounted"), ("int", "iAdopted"), ("float", "fBailHull"),
	("ref", "rMessage"), ("int", "iGate"), ("int", "iInit")]
STATE_VARS = [("int", "iRideKind"), ("int", "iAirborne"), ("float", "fAltitude"), ("float", "fSpeed"), ("ref", "rRide")]

MESSAGES = [("DrvMsgBossNCRArmour", "NCR armour is hunting you."),
	("DrvMsgBossFiendWarlord", "A Fiend warlord has your scent."),
	("DrvMsgBossLegionChariot", "The Legion has sent its chariot for you."),
	("DrvMsgBossRaiderRam", "A raider warlord wants your head.")]

#(editor id, name, FalloutNV.esm template, boss leader)
NPCS = [("DrvNCRArmourCommander", "NCR Armour Commander", 0x00179B0B, True),
	("DrvNCRPilot", "NCR Pilot", 0x00179B0B, False),
	("DrvFiendWarlord", "Fiend Warlord", 0x001024C2, True),
	("DrvLegionCenturionRider", "Legion Centurion", 0x00174996, True),
	("DrvViperWarlord", "Viper Warlord", 0x00167DF3, True)]

#repetition in a list is its weight
LISTS = [("DrvHitSquadNCRRiders", NCR_RIDERS),
	("DrvHitSquadLegionRiders", LEGION_RIDERS),
	("DrvHitSquadNCRVehicles", ["DrvMotorcycle", "DrvMotorcycle", "DrvMotorcycle", "DrvPatrolCar", "DrvJeepArmy", "DrvJeepArmy"]),
	("DrvHitSquadLegionVehicles", ["DrvHorseCreature", "DrvHorseCreatureBlack"]),
	("DrvNCRAirVehicles", ["DrvVertibird"]),
	("DrvAlienVehicles", ["DrvAlienCraft"]),
	("DrvNCRArmourVehicles", ["DrvPershing"]),
	("DrvNCRArmourEscorts", ["DrvPatrolCar"]),
	("DrvFiendWarlordVehicles", ["DrvDeathCar"]),
	("DrvFiendWarlordEscorts", ["DrvBuggy736"]),
	("DrvLegionChariotEscorts", ["DrvHorseCreatureBlack"]),
	("DrvRaiderRamVehicles", ["DrvBuggy"]),
	("DrvRaiderRamEscorts", ["DrvBuggy"]),
	("DrvNCRArmourDrivers", ["DrvNCRArmourCommander"]),
	("DrvNCRPilotDrivers", ["DrvNCRPilot"]),
	("DrvFiendWarlordDrivers", ["DrvFiendWarlord"]),
	("DrvLegionChariotDrivers", ["DrvLegionCenturionRider"]),
	("DrvRaiderRamDrivers", ["DrvViperWarlord"]),
	("DrvAlienDrivers", ["CrAlien"])]

IN_MOJAVE = "Player.GetInWorldspace WastelandNV == 1"
NCR_WANTED = ("VEFR02NCRBad2MostWanted.iDeathThreat >= 4 && VEFR02NCRBad2MostWanted.iDeathThreat <= 5"
	" && VFactionSquad.bNCRHit == 1")


def hit_squad_logic(faction_test):
	return f"""	if VFactionSquad.fSpawnTime > 0 && VFactionSquad.fSpawnTime != fSeenStamp
		set fSeenStamp to VFactionSquad.fSpawnTime
		set iSpan to iSpan + 1
	endif
	if VFactionSquad.iSquadNumber >= 1 && {faction_test} && VFactionSquad.iSquadState == 0 && {IN_MOJAVE}
		set iGate to 1
	else
		set iGate to 0
	endif
"""


#one roll per ride start, cleared on foot and once the encounter is out so it never fires twice in one ride
def ride_roll_logic(ride_test, gate):
	return f"""	if DrvState.iRideKind == 0
		set iRiding to 0
		set iRolled to 0
	elseif iRiding == 0 && {ride_test}
		set iRiding to 1
		if GetRandomPercent < 20
			set iRolled to 1
		else
			set iRolled to 0
		endif
	endif
	if iAlive > 0
		set iRolled to 0
	endif
{gate_logic(gate)}"""


def roll_logic():
	return f"""			if GetRandomPercent < {BOSS_CHANCE}
				set iRolled to 1
			else
				set iRolled to 0
			endif"""


#one roll each time the player comes onto the boss's ground, cleared on leaving it and once the boss is out.
#a building entered on that ground is the same visit
def visit_roll_logic(ground, gate):
	return f"""	if Player.IsInInterior == 0
		if {IN_MOJAVE} && {ground}
			if iVisiting == 0
				set iVisiting to 1
	{roll_logic().replace(chr(10), chr(10) + chr(9))}
			endif
		else
			set iVisiting to 0
			set iRolled to 0
		endif
	endif
	if iAlive > 0
		set iRolled to 0
	endif
{gate_logic(gate)}"""


#a boss with no ground of its own rolls once a game day
def day_roll_logic(gate):
	return f"""	if GameDaysPassed >= fRollDay
		set fRollDay to GameDaysPassed + 1
		if iAlive == 0
{roll_logic()}
		endif
	endif
	if iAlive > 0
		set iRolled to 0
	endif
{gate_logic(gate)}"""


def gate_logic(test):
	return f"""	if {test}
		set iGate to 1
	else
		set iGate to 0
	endif
"""


#(quest editor id, name, seeds, extra locals, per tick logic)
#hit squads keep iHostile 0, vanilla's factions do the hunting, so iCategory 1 counts them as hostile groups
QUESTS = [
	("DrvHitSquadNCR", "Drivables NCR Hit Squad",
		[("rRiders", "DrvHitSquadNCRRiders"), ("rVehicles", "DrvHitSquadNCRVehicles"), ("iPlacement", 4), ("iMaxAlive", 4),
		("fCooldown", 5), ("fWeight", 1), ("fMountedChance", 0.25), ("iCategory", 1)],
		[("float", "fSeenStamp"), ("int", "iCategory")], hit_squad_logic("VFactionSquad.iSquadOne <= 2")),
	("DrvHitSquadLegion", "Drivables Legion Hit Squad",
		[("rRiders", "DrvHitSquadLegionRiders"), ("rVehicles", "DrvHitSquadLegionVehicles"), ("iPlacement", 4),
		("iMaxAlive", 4), ("fCooldown", 5), ("fWeight", 1), ("fMountedChance", 0.25), ("iCategory", 1)],
		[("float", "fSeenStamp"), ("int", "iCategory")], hit_squad_logic("VFactionSquad.iSquadOne >= 3")),
	("DrvHitSquadNCRAir", "Drivables NCR Air Hunt",
		[("rDrivers", "DrvNCRPilotDrivers"), ("rVehicles", "DrvNCRAirVehicles"), ("iPlacement", 5), ("iCount", 1),
		("iMaxAlive", 1), ("iHostile", 1), ("fLeash", 9000), ("fCooldown", 3600), ("fWeight", 1)],
		[("int", "iRiding"), ("int", "iRolled")],
		ride_roll_logic("(DrvState.iRideKind == 1 || DrvState.iRideKind == 2)",
			f"DrvState.iRideKind >= 1 && iRolled == 1 && Player.GetLevel >= 30 && GetReputationPct RepNVNCR 0 >= 1"
			f" && {NCR_WANTED} && DisguiseFactionPulseQuest.bFactionArmorEquipped == 0 && {IN_MOJAVE}")),
	("DrvDogfightAlien", "Drivables Alien Dogfight",
		[("rDrivers", "DrvAlienDrivers"), ("rVehicles", "DrvAlienVehicles"), ("iPlacement", 5), ("iCount", 1),
		("iMaxAlive", 1), ("iHostile", 1), ("fLeash", 9000), ("fCooldown", 3600), ("fWeight", 1)],
		[("int", "iRiding"), ("int", "iRolled")],
		ride_roll_logic("DrvState.iRideKind == 2",
			f"DrvState.iRideKind == 2 && iRolled == 1 && Player.HasPerk WildWasteland == 1 && (GameHour >= 21 || GameHour < 5) && {IN_MOJAVE}")),
	("DrvBossNCRArmour", "Drivables NCR Armour",
		[("rDrivers", "DrvNCRArmourDrivers"), ("rVehicles", "DrvNCRArmourVehicles"), ("rEscorts", "DrvNCRArmourEscorts"),
		("rEscortDrivers", "VarNCRHeavyTrooper"), ("iCount", 3), ("iMaxAlive", 3), ("iHostile", 1), ("iPersistent", 1), ("iPlacement", 2),
		("fLeash", 10000), ("fBailHull", 0.25), ("rMessage", "DrvMsgBossNCRArmour"), ("fCooldown", 5760), ("fWeight", 0.3)],
		[("float", "fRollDay"), ("int", "iRolled")],
		day_roll_logic(f"iDefeated == 0 && iRolled == 1 && Player.GetLevel >= 30 && {IN_MOJAVE} && {NCR_WANTED}")),
	("DrvBossFiendWarlord", "Drivables Fiend Warlord",
		[("rDrivers", "DrvFiendWarlordDrivers"), ("rVehicles", "DrvFiendWarlordVehicles"),
		("rEscorts", "DrvFiendWarlordEscorts"), ("rEscortDrivers", "EncFiendGun"), ("iCount", 3), ("iMaxAlive", 3), ("iPlacement", 2),
		("iHostile", 1), ("iPersistent", 1), ("fLeash", 10000), ("fBailHull", 0.25), ("rMessage", "DrvMsgBossFiendWarlord"),
		("fCooldown", 5760), ("fWeight", 0.3)],
		[("int", "iVisiting"), ("int", "iRolled")],
		visit_roll_logic("Player.GetDistance Vault3MapMarkerREF < 16000",
			f"iDefeated == 0 && iRolled == 1 && Player.GetLevel >= 20 && {IN_MOJAVE}")),
	("DrvBossLegionChariot", "Drivables Legion Chariot",
		[("rDrivers", "DrvLegionChariotDrivers"), ("rBorrow", "DrvMotorChariot"), ("rEscorts", "DrvLegionChariotEscorts"),
		("rEscortDrivers", "VarLegionWastelandVeteran"), ("iCount", 4), ("iMaxAlive", 4), ("iHostile", 1),
		("fLeash", 40000), ("fBailHull", 0.25), ("rMessage", "DrvMsgBossLegionChariot"), ("fCooldown", 5760),
		("fWeight", 0.3)],
		[("int", "iVisiting"), ("int", "iRolled")],
		visit_roll_logic("Player.GetDistance CottonwoodCoveMapMarker < 16000",
			f"iDefeated == 0 && iRolled == 1 && Player.GetLevel >= 20 && {IN_MOJAVE}"
			" && GetReputationThreshold RepNVCaesarsLegion 2 >= 2")),
	("DrvBossRaiderRam", "Drivables Raider Ram",
		[("rDrivers", "DrvRaiderRamDrivers"), ("rVehicles", "DrvRaiderRamVehicles"), ("rEscorts", "DrvRaiderRamEscorts"),
		("rEscortDrivers", "VarVViperGangGunC"), ("iCount", 2), ("iMaxAlive", 2), ("iHostile", 1), ("iPersistent", 1), ("iPlacement", 2),
		("fLeash", 10000), ("fBailHull", 0.25), ("rMessage", "DrvMsgBossRaiderRam"), ("fCooldown", 5760), ("fWeight", 0.3)],
		[("int", "iVisiting"), ("int", "iRolled")],
		visit_roll_logic("Player.GetDistance NiptonMapMarker < 20000",
			f"iDefeated == 0 && iRolled == 1 && Player.GetLevel >= 30 && {IN_MOJAVE}")),
]

ESM_SIGNATURES = {"SCPT", "QUST", "GLOB", "REPU", "PERK", "WRLD", "NPC_", "LVLN", "CREA"}
#SLSD byte 16, mirrored from dialogue-editor server._get_script_variables_typed
SLSD_TYPES = {0: "float", 1: "int", 2: "string_var", 3: "array_var", 4: "ref"}


def new_editor_ids():
	names = ["DrvState", "DrvStateScript"] + [name for name, _ in MESSAGES] + [name for name, *_ in NPCS]
	names += [name for name, _ in LISTS]
	for name, *_ in QUESTS:
		names += [name, name + "Script"]
	return names


def manifest_index(manifest):
	result = {}
	for item in manifest_records(manifest):
		edid = next((s.get("text", "").rstrip("\0") for s in item["subrecords"] if s["type"] == "EDID"), "")
		if edid:
			result[edid] = (int(item["form_id"], 16), item["signature"])
	return result


def blob_holds_edid(manifest, name):
	needle = b"EDID" + struct.pack("<H", len(name) + 1) + name.encode("ascii") + b"\0"
	def walk(grp):
		for entry in grp.get("blobs", []):
			if needle in (records.ROOT / entry["path"]).read_bytes():
				return True
		for item in grp["records"]:
			if any(walk(child) for child in item.get("children", [])):
				return True
		return any(walk(child) for child in grp.get("groups", []))
	return any(walk(grp) for grp in manifest["groups"])


#walks the records of the top level groups in signatures, nested groups (cells, worldspace children) are skipped
def esm_index(signatures):
	data = ESM.read_bytes()
	by_edid, by_id = {}, {}
	pos = 0
	while pos < len(data):
		signature = data[pos:pos + 4]
		if signature == b"GRUP":
			size, label, kind = struct.unpack_from("<I4si", data, pos + 4)
			pos += 24 if kind == 0 and label.decode("ascii") in signatures else size
			continue
		size, flags, form_id = struct.unpack_from("<III", data, pos + 4)
		body = data[pos + 24:pos + 24 + size]
		if flags & 0x00040000:
			body = zlib.decompress(body[4:])
		item = (signature.decode("ascii"), form_id, split_subrecords(body))
		by_id[form_id] = item
		edid = next((value.rstrip(b"\0").decode("cp1252") for kind, value in item[2] if kind == "EDID"), None)
		if edid:
			by_edid[edid.lower()] = item
		pos += 24 + size
	return by_edid, by_id


def script_variables(subrecords):
	result = {}
	pending = None
	for kind, data in subrecords:
		if kind == "SLSD" and len(data) >= 17:
			pending = (struct.unpack_from("<I", data, 0)[0], SLSD_TYPES.get(data[16], "float"))
		elif kind == "SCVR" and pending is not None:
			result[data.rstrip(b"\0").decode("cp1252")] = pending
			pending = None
	return result


class Resolver:
	def __init__(self, local, esm_by_edid, esm_by_id):
		self.local = {name.lower(): value for name, value in local.items()}
		self.esm_by_edid = esm_by_edid
		self.esm_by_id = esm_by_id
		self.local_vars = {}

	def esm_quest_vars(self, quest_subrecords):
		scri = next((data for kind, data in quest_subrecords if kind == "SCRI"), None)
		if scri is None:
			return None
		script = self.esm_by_id.get(struct.unpack("<I", scri)[0])
		return script_variables(script[2]) if script else None

	def __call__(self, name):
		lower = name.lower()
		if lower in self.local:
			form_id, signature = self.local[lower]
			return (form_id, self.local_vars.get(lower), signature)
		item = self.esm_by_edid.get(lower)
		if item is None:
			return None
		signature, form_id, subrecords = item
		return (form_id, self.esm_quest_vars(subrecords) if signature == "QUST" else None, signature)


def script_source(name, variables, seed, logic):
	lines = [f"scn {name}", ""] + [f"{kind} {var}" for kind, var in variables] + ["", "Begin GameMode"]
	if seed:
		lines += ["\tif iInit == 0", "\t\tset iInit to 1"] + [f"\t\tset {var} to {value}" for var, value in seed] + ["\tendif"]
	return "\n".join(lines) + "\n" + logic + "End\n"


def scro_index(result, form_id):
	for position, entry in enumerate(result.scro_list):
		value = entry[1] if isinstance(entry, tuple) else entry
		kind = entry[0] if isinstance(entry, tuple) else "scro"
		if kind == "scro" and value == form_id:
			return position + 1
	raise ValueError(f"{form_id:08X} is not in the ref list")


#globals must read as G tokens and quest variables must hit the declared index, the compiler falls back
#silently to index 1 for an unknown name
def check_bytecode(result, source, resolver):
	scda = result.scda
	for name in sorted(set(token for token in re.findall(r"\b[A-Za-z_]\w*\b", source))):
		info = resolver(name)
		if not info or info[2] != "GLOB":
			continue
		index = struct.pack("<H", scro_index(result, info[0]))
		if bytes([TYPE_GLOBAL]) + index not in scda or bytes([TYPE_PLAIN_REF]) + index in scda:
			raise ValueError(f"{result.script_name}: global {name} does not compile to a G token")
		print(f"  global {name} reads as G{index.hex()}")
	for owner, var in sorted(set(re.findall(r"\b(\w+)\.(\w+)\b", source))):
		info = resolver(owner)
		if not info or info[2] != "QUST":
			continue
		if not info[1] or var not in info[1]:
			raise ValueError(f"{result.script_name}: {owner} has no variable {var}")
		var_index, var_type = info[1][var]
		type_byte = TYPE_SHORT if var_type == "int" else TYPE_FLOAT
		token = bytes([TYPE_REF]) + struct.pack("<H", scro_index(result, info[0])) + bytes([type_byte]) + struct.pack("<H", var_index)
		if token not in scda:
			raise ValueError(f"{result.script_name}: {owner}.{var} does not compile to index {var_index}")
		print(f"  {owner}.{var} reads as {token.hex()}")


def compile_script(form_id, name, source, resolver):
	compiler = ScriptCompiler(load_opcodes(), resolver)
	result = compiler.compile_full(source)
	if result.script_name != name:
		raise ValueError(f"compiled {result.script_name}, expected {name}")
	check_bytecode(result, source, resolver)
	built = ScriptCompiler.build_full_subrecords(result, script_type=1)
	subrecords = [{"type": kind, "text": data.decode("ascii")} if kind in ("EDID", "SCTX", "SCVR") else hexsub(kind, data)
		for kind, data in built]
	_, ref_count, size, var_count, _, _ = struct.unpack("<IIIIHH", dict(built)["SCHR"])
	declared = sum(1 for line in source.splitlines() if line.split(" ", 1)[0] in ("int", "float", "ref", "short"))
	if var_count != declared or len(result.variables) != declared:
		raise ValueError(f"{name}: {var_count} variables compiled, {declared} declared")
	print(f"script {form_id:08X} {name}: {var_count} variables, {size} bytes bytecode, {ref_count} refs")
	return records.record("SCPT", form_id, name, subrecords), result


#DATA: flags (start game enabled 0x01 | run after reset 0x10), priority, unused, delay seconds
def quest(form_id, editor_id, full, script_id, delay):
	return records.record("QUST", form_id, editor_id, [textsub("EDID", editor_id), textsub("FULL", full),
		formsub("SCRI", script_id), hexsub("DATA", struct.pack("<BBHf", 0x11, 50, 0, delay))])


#layout of the vanilla corner notifications (P04CompanionFireMSG): no icon, DNAM 0 is not a message box, TNAM seconds
def message(form_id, editor_id, text):
	return records.record("MESG", form_id, editor_id, [textsub("EDID", editor_id), textsub("DESC", text),
		textsub("FULL", text), formsub("INAM", 0), hexsub("DNAM", struct.pack("<I", 0)), hexsub("TNAM", struct.pack("<I", 4))])


#ACBS level is fixed only without the pc level mult flag (0x80) and without a template supplying stats (0x2)
def clone_npc(form_id, editor_id, name, template, bump):
	subrecords = []
	bumped = False
	data = dict(template)
	templated_stats = "TPLT" in data and struct.unpack_from("<H", data["ACBS"], 22)[0] & 0x2
	for kind, value in template:
		if kind == "EDID":
			subrecords.append(textsub("EDID", editor_id))
		elif kind == "FULL":
			subrecords.append(textsub("FULL", name))
		elif kind == "ACBS" and bump and not templated_stats and not struct.unpack_from("<I", value, 0)[0] & 0x80:
			level = struct.unpack_from("<h", value, 8)[0]
			subrecords.append(hexsub(kind, value[:8] + struct.pack("<h", level + BOSS_LEVEL_BUMP) + value[10:]))
			bumped = True
		else:
			subrecords.append(hexsub(kind, value))
	if not {"FULL", "FGGS", "FGGA", "FGTS"} <= {item["type"] for item in subrecords}:
		raise ValueError(f"{editor_id}: template has no name or no facegen")
	print(f"  {editor_id}: level " + ("raised by %d" % BOSS_LEVEL_BUMP if bumped else "left to the template"))
	return records.record("NPC_", form_id, editor_id, subrecords)


def make_resolver(index, ids, esm_by_edid, esm_by_id):
	local = {name: value for name, value in index.items()}
	local.update({name: (form_id, "REFR") for name, form_id in MARKERS.items()})
	kinds = {"DrvState": "QUST", "DrvStateScript": "SCPT"}
	kinds.update({name: "MESG" for name, _ in MESSAGES})
	kinds.update({name: "NPC_" for name, *_ in NPCS})
	kinds.update({name: "FLST" for name, _ in LISTS})
	for name, *_ in QUESTS:
		kinds.update({name: "QUST", name + "Script": "SCPT"})
	local.update({name: (form_id, kinds[name]) for name, form_id in ids.items()})
	return Resolver(local, esm_by_edid, esm_by_id)


#recompiles the encounter scripts already in the manifest in place, keeping their form ids
def refresh_scripts(manifest, index):
	esm_by_edid, esm_by_id = esm_index(ESM_SIGNATURES)
	ids = {name: index[name][0] for name in new_editor_ids()}
	resolver = make_resolver(index, ids, esm_by_edid, esm_by_id)
	scripts = {item["editor_id"]: item for item in records.group(manifest, "SCPT")["records"]}
	state = [(kind, bytes.fromhex(item["hex"]) if "hex" in item else item["text"].encode("ascii"))
		for kind, item in ((item["type"], item) for item in scripts["DrvStateScript"]["subrecords"])]
	resolver.local_vars["drvstate"] = script_variables(state)
	changed = False
	for name, full, seed, extra, logic in QUESTS:
		source = script_source(name + "Script", ENCOUNTER_VARS + extra, seed, logic)
		fresh, _ = compile_script(ids[name + "Script"], name + "Script", source, resolver)
		if fresh["subrecords"] != scripts[name + "Script"]["subrecords"]:
			scripts[name + "Script"]["subrecords"] = fresh["subrecords"]
			print(f"recompiled {name}Script")
			changed = True
	for name, entries in LISTS:
		vehicles = next(item for item in records.group(manifest, "FLST")["records"] if item["editor_id"] == name)
		fresh = records.form_list(ids[name], name, [entry if isinstance(entry, int) else resolver(entry)[0] for entry in entries])
		if vehicles["subrecords"] != fresh["subrecords"]:
			vehicles["subrecords"] = fresh["subrecords"]
			print(f"updated {name}")
			changed = True
	return changed


def add_hostile(manifest):
	index = manifest_index(manifest)
	names = new_editor_ids()
	present = [name for name in names if name in index]
	if len(present) == len(names):
		return refresh_scripts(manifest, index)
	if present:
		raise ValueError(f"manifest holds {present} without the rest of the hostile encounter records")
	clashes = [name for name in names if blob_holds_edid(manifest, name)]
	if clashes:
		raise ValueError(f"world blobs already carry {clashes}")

	all_ids = [int(item["form_id"], 16) for item in manifest_records(manifest)]
	all_ids += [form_id for _, form_id in manifest_blob_records(manifest)]
	next_id = iter(range(max(value for value in all_ids if value >> 24 == 1) + 1, 0x01FFFFFF))
	ids = {name: next(next_id) for name in names}

	esm_by_edid, esm_by_id = esm_index(ESM_SIGNATURES)
	resolver = make_resolver(index, ids, esm_by_edid, esm_by_id)
	def form(entry):
		if isinstance(entry, int):
			return entry
		value = resolver(entry)
		if value is None:
			raise ValueError(f"cannot resolve {entry}")
		return value[0]

	for form_id in NCR_RIDERS + LEGION_RIDERS + list(MARKERS.values()):
		if form_id in esm_by_id:
			raise ValueError(f"{form_id:08X} is expected to be a placed ref")

	scripts = records.group(manifest, "SCPT")["records"]
	quests = records.group(manifest, "QUST")["records"]

	state_record, state_result = compile_script(ids["DrvStateScript"], "DrvStateScript",
		script_source("DrvStateScript", STATE_VARS, [], ""), resolver)
	scripts.append(state_record)
	quests.append(quest(ids["DrvState"], "DrvState", "Drivables State", ids["DrvStateScript"], QUEST_DELAY))
	resolver.local_vars["drvstate"] = {name: (idx, SLSD_TYPES.get(kind, "float")) for idx, name, kind in state_result.variables}
	for idx, name, kind in state_result.variables:
		print(f"  DrvState.{name} index {idx} slsd {kind}")

	messages = records.group(manifest, "MESG")["records"]
	for name, text in MESSAGES:
		messages.append(message(ids[name], name, text))

	npcs = records.group(manifest, "NPC_")["records"]
	for name, full, template, boss in NPCS:
		if esm_by_id[template][0] != "NPC_":
			raise ValueError(f"{template:08X} is not an NPC_")
		npcs.append(clone_npc(ids[name], name, full, esm_by_id[template][2], boss))

	lists = records.group(manifest, "FLST")["records"]
	for name, entries in LISTS:
		lists.append(records.form_list(ids[name], name, [form(entry) for entry in entries]))

	for name, full, seed, extra, logic in QUESTS:
		source = script_source(name + "Script", ENCOUNTER_VARS + extra, seed, logic)
		script_record, _ = compile_script(ids[name + "Script"], name + "Script", source, resolver)
		scripts.append(script_record)
		quests.append(quest(ids[name], name, full, ids[name + "Script"], QUEST_DELAY))

	encounters = next(item for item in lists if item["editor_id"] == "DrvEncounters")
	encounters["subrecords"] += [formsub("LNAM", ids[name]) for name, *_ in QUESTS]

	for name in names:
		print(f"{ids[name]:08X} {name}")
	return True


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	if not add_hostile(manifest):
		print("hostile encounter records already present and current")
		return
	update_metadata(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"record_count {manifest['record_count']}, sha256 {manifest['expected_sha256']}")


if __name__ == "__main__":
	sys.exit(main())
