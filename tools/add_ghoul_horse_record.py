"""Add the wild ghoul horse creatures beside the other wild coats, their own voice records, and the faction that keeps feral ghouls off them. Safe to rerun, the records are rebuilt in place."""
import copy
import json
import struct
from pathlib import Path

from make_esp import build_esp, manifest_blob_records, manifest_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
TEMPLATE = 0x01000C31
#form id, editor id, creature nif
GHOULS = ((0x01000CEE, "DrvHorseWildCreatureGhoul", "horse_creature_ghoul.nif"),
	(0x01000CEF, "DrvHorseWildCreatureGhoul2", "horse_creature_ghoul2.nif"),
	(0x01000CCF, "DrvHorseWildCreatureGhoul3", "horse_creature_ghoul3.nif"))
#a ghoul horse's health as a share of the living horse it is cloned from
TOUGHNESS = 1.5
FACTION = 0x01000E09
FACTION_ID = "DrvGhoulHorseFaction"
FRIEND = 3
#FeralGhoulFaction
KIN = (0x0001C6D3,)
#living horse voice, ghoul voice, editor id, folder under the ghoul voice root
VOICES = ((0x01000C34, 0x01000E44, "DrvHorseGhoulIdleBreathing", "idle\\breathing\\"),
	(0x01000C35, 0x01000E45, "DrvHorseGhoulPain", "pain\\"),
	(0x01000C36, 0x01000E46, "DrvHorseGhoulDeath", "pain\\"),
	(0x01000C37, 0x01000E47, "DrvHorseGhoulRear", "rear\\"))
VOICE_ROOT = "fx\\drivables\\hap_horse_ghoul\\"


def owner(group, record):
	if record in group["records"]:
		return group["records"]
	nested = [child for item in group["records"] for child in item.get("children", [])] + group.get("groups", [])
	for child in nested:
		found = owner(child, record)
		if found is not None:
			return found
	return None


def faction(manifest, records, blobs):
	assert FACTION not in blobs
	old = records.get(FACTION)
	assert not old or old.get("editor_id") == FACTION_ID, f"occupied {FACTION:08X}"
	group = next(g for g in manifest["groups"] if g["signature"] == "FACT")
	#native load finalization at 0x464cba makes friend/ally reactions reciprocal
	record = dict(signature="FACT", form_id=f"{FACTION:08X}", editor_id=FACTION_ID,
		flags="00000000", revision="00000000", version=15, unknown=0,
		subrecords=[{"type": "EDID", "text": FACTION_ID + "\0"},
			{"type": "FULL", "text": "Ghoul Horse Kinship\0"},
			*({"type": "XNAM", "hex": struct.pack("<Iii", kin, 0, FRIEND).hex()} for kin in KIN),
			{"type": "DATA", "hex": struct.pack("<I", 1).hex()}])
	if old:
		group["records"][group["records"].index(old)] = record
	else:
		group["records"].append(record)


def voices(manifest, records, blobs):
	for living, form_id, editor_id, folder in VOICES:
		assert form_id not in blobs
		old = records.get(form_id)
		assert not old or old.get("editor_id") == editor_id, f"occupied {form_id:08X}"
		record = copy.deepcopy(records[living])
		record["form_id"] = f"{form_id:08X}"
		record["editor_id"] = editor_id
		for sub in record["subrecords"]:
			if sub["type"] == "EDID":
				sub["text"] = editor_id + "\0"
			elif sub["type"] == "FNAM":
				sub["text"] = VOICE_ROOT + folder + "\0"
		group = next(found for g in manifest["groups"] if (found := owner(g, records[living])) is not None)
		if old:
			group[group.index(old)] = record
		else:
			group.append(record)


def apply(manifest):
	records = {int(r["form_id"], 16): r for r in manifest_records(manifest)}
	blobs = {fid for _, fid in manifest_blob_records(manifest)}
	faction(manifest, records, blobs)
	voices(manifest, records, blobs)
	voice = {struct.pack("<I", living).hex(): struct.pack("<I", form_id).hex() for living, form_id, _, _ in VOICES}
	template = records[TEMPLATE]
	target = next(found for group in manifest["groups"] if (found := owner(group, template)) is not None)
	membership = {"type": "SNAM", "hex": struct.pack("<Ib3x", FACTION, 0).hex()}
	for form_id, editor_id, nif in GHOULS:
		assert form_id not in blobs
		record = copy.deepcopy(template)
		record["form_id"] = f"{form_id:08X}"
		record["editor_id"] = editor_id
		subs = record["subrecords"]
		for sub in subs:
			if sub["type"] == "EDID":
				sub["text"] = editor_id + "\0"
			elif sub["type"] == "FULL":
				sub["text"] = "Wild Ghoul Horse\0"
			elif sub["type"] == "NIFZ":
				sub["hex"] = (nif.encode() + b"\0\0").hex()
			elif sub["type"] == "CSDI":
				sub["hex"] = voice.get(sub["hex"], sub["hex"])
			elif sub["type"] == "DATA":
				data = bytearray.fromhex(sub["hex"])
				#creature data holds health as a 16-bit count at byte 4
				struct.pack_into("<H", data, 4, round(struct.unpack_from("<H", data, 4)[0] * TOUGHNESS))
				sub["hex"] = data.hex()
		last = max(i for i, sub in enumerate(subs) if sub["type"] == "SNAM")
		subs.insert(last + 1, dict(membership))
		old = records.get(form_id)
		if old:
			assert old.get("editor_id") == editor_id and old in target, f"occupied {form_id:08X}"
			target[target.index(old)] = record
		else:
			target.append(record)
	update_metadata(manifest)


if __name__ == "__main__":
	path = ROOT / "tools/esp_manifest.json"
	manifest = json.loads(path.read_text())
	apply(manifest)
	write_atomic(path, (json.dumps(manifest, indent="\t") + "\n").encode())
	write_atomic(ROOT / "dist/New Vegas Drivables.esm", build_esp(manifest))
	print("Added " + ", ".join(f"{editor_id} {form_id & 0xFFFFFF:06X}" for form_id, editor_id, _ in GHOULS) + f" and {FACTION_ID} {FACTION & 0xFFFFFF:06X}; no deployment.")
