#!/usr/bin/env python3
"""Author the alien craft one-body container, its wreck, its parked leg collision and its gun.

usage: python3 tools/add_alien_craft_records.py
run after tools/build_alien_craft.py and tools/build_alien_craft_wreck.py. writes the
manifest, dist/New Vegas Drivables.esm and the deployed esp, and builds the leg collision.

the gun is the Vertibird nose gun (its NNAM names ProjectileNode) carrying the vanilla
Alien Blaster's projectile, blue energy impacts and disintegration crit.
"""
import hashlib
import json
import struct
from copy import deepcopy
from pathlib import Path

from build_gear_collision import build as build_gear_collision
from make_esp import build_esp, write_atomic, manifest_records, update_metadata, DEFAULT_DIST, DEFAULT_DEPLOY

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"

CRAFT = (0x01000C6A, 0x01000B49, "DrvAlienCraft", "Alien Recon Craft",
	"drivables\\alien_craft\\alien_craft_onebody.nif", (-469, -423, -32, 540, 423, 372))
WRECK = (0x01000C6B, 0x01000B4C, "DrvAlienCraftWreck", "Wrecked Alien Recon Craft",
	"drivables\\alien_craft\\alien_craft_wreck.nif", (-469, -423, 30, 540, 423, 372))
GEAR_FORM, GEAR_DONOR, GEAR_EDID = 0x01000C6C, 0x01000C61, "DrvAlienCraftGearCollision"
GUN_FORM, GUN_DONOR, GUN_EDID, GUN_NAME = 0x01000C6D, 0x01000B4A, "DrvAlienCraftBlaster", "Recon Craft Blaster"
GUN_DAMAGE = 45
#FalloutNV.esm forms: AlienBlasterProjectile, EnergyImpactBlueDataSet, AlienDisintegrationFXSpell
PROJECTILE = 0x0005C6C5
IMPACTS = 0x0009BA4D
#the vanilla Alien Blaster's critical block: 50 damage, x100 chance, on death, disintegrate
CRDT = "3200000000" + "00c842" + "01000000" + "c3c60500"
OURS = (CRAFT[0], WRECK[0], GEAR_FORM, GUN_FORM)


def group(manifest, signature):
	return next(g["records"] for g in manifest["groups"] if g["signature"] == signature)


def container(records, spec):
	form, donor_id, edid, name, model, bounds = spec
	donor = next(r for r in records if int(r["form_id"], 16) == donor_id)
	record = deepcopy(donor)
	record["form_id"] = f"{form:08X}"
	record["editor_id"] = edid
	record["subrecords"] = [
		{"type": "EDID", "text": edid + "\0"},
		{"type": "OBND", "hex": struct.pack("<6h", *bounds).hex()},
		{"type": "FULL", "text": name + "\0"},
		{"type": "MODL", "text": model + "\0"},
		next(deepcopy(entry) for entry in donor["subrecords"] if entry["type"] == "DATA"),
	]
	return record


def gun(records):
	donor = next(r for r in records if int(r["form_id"], 16) == GUN_DONOR)
	record = deepcopy(donor)
	record["form_id"] = f"{GUN_FORM:08X}"
	record["editor_id"] = GUN_EDID
	for entry in record["subrecords"]:
		if entry["type"] == "EDID":
			entry["text"] = GUN_EDID + "\0"
		elif entry["type"] == "FULL":
			entry["text"] = GUN_NAME + "\0"
		elif entry["type"] == "INAM":
			entry["hex"] = struct.pack("<I", IMPACTS).hex()
		elif entry["type"] == "DATA":
			value, health, weight, damage, clip = struct.unpack("<iifhB", bytes.fromhex(entry["hex"]))
			entry["hex"] = struct.pack("<iifhB", value, health, weight, GUN_DAMAGE, clip).hex()
		elif entry["type"] == "DNAM":
			raw = bytearray.fromhex(entry["hex"])
			raw[36:40] = struct.pack("<I", PROJECTILE)
			entry["hex"] = raw.hex()
		elif entry["type"] == "CRDT":
			entry["hex"] = CRDT
	return record


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	existing = {int(r["form_id"], 16): r.get("editor_id") for r in manifest_records(manifest)}
	wanted = {CRAFT[0]: CRAFT[2], WRECK[0]: WRECK[2], GEAR_FORM: GEAR_EDID, GUN_FORM: GUN_EDID}
	for form, edid in wanted.items():
		if form in existing and existing[form] != edid:
			raise SystemExit(f"form {form:08X} is taken by {existing[form]}")

	containers = group(manifest, "CONT")
	containers[:] = [r for r in containers if int(r["form_id"], 16) not in OURS]
	containers += [container(containers, CRAFT), container(containers, WRECK)]
	containers.sort(key=lambda r: int(r["form_id"], 16))

	report = build_gear_collision("alien_craft", "alien_craft/alien_craft_gear_collision.nif")
	statics = group(manifest, "MSTT")
	donor = next(r for r in statics if int(r["form_id"], 16) == GEAR_DONOR)
	collision = deepcopy(donor)
	collision.update(form_id=f"{GEAR_FORM:08X}", editor_id=GEAR_EDID)
	collision["subrecords"] = [
		{"type": "EDID", "text": GEAR_EDID + "\0"},
		{"type": "OBND", "hex": struct.pack("<6h", *report["bounds"]).hex()},
		{"type": "MODL", "text": "drivables\\alien_craft\\alien_craft_gear_collision.nif\0"},
		{"type": "DATA", "hex": "00"}]
	statics[:] = [r for r in statics if int(r["form_id"], 16) != GEAR_FORM]
	statics.append(collision)
	statics.sort(key=lambda r: int(r["form_id"], 16))

	weapons = group(manifest, "WEAP")
	weapons[:] = [r for r in weapons if int(r["form_id"], 16) != GUN_FORM]
	weapons.append(gun(weapons))
	weapons.sort(key=lambda r: int(r["form_id"], 16))

	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	data = build_esp(manifest)
	write_atomic(DEFAULT_DIST, data)
	if DEFAULT_DEPLOY.parent.is_dir():
		write_atomic(DEFAULT_DEPLOY, data)
	print(f"CONT {CRAFT[0]:08X} {CRAFT[2]}, CONT {WRECK[0]:08X} {WRECK[2]}, MSTT {GEAR_FORM:08X} {GEAR_EDID}, "
		f"WEAP {GUN_FORM:08X} {GUN_EDID}, esp {len(data)} bytes {hashlib.sha256(data).hexdigest()[:12]}")


if __name__ == "__main__":
	main()
