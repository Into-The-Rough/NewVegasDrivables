#!/usr/bin/env python3
#adds the race spectator NPC_ records DrvCrowdSpectator0..3 to esp_manifest.json and rebuilds dist/New Vegas Drivables.esm.
#the donor NPC gives facegen coefficients and height, spectator_sprites_layout.json gives everything else
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from add_encounter_records import esm_records, formsub, hexsub, record, textsub
from make_esp import build_esp, manifest_records, update_metadata

MANIFEST = ROOT / "tools/esp_manifest.json"
LAYOUT = ROOT / "tools/spectator_sprites_layout.json"
FIRST_ID = 0x01000C62

#FalloutNV.esm forms
DEFAULT_STAY_AT_CURRENT_LOCATION = 0x00003939
SETTLER_NV_CLASS = 0x000CD183
EYE_DEFAULT = 0x00004255
BROW = {"male": 0x000B5BEA, "female": 0x000B6DE4}
VOICE = {"male": 0x0000002D, "female": 0x0000002E}
HAIR = {
	"hairafricanamericanbase": 0x000306BE,
	"hairbase": 0x0002BFDB,
	"hairwastelandf": 0x0002B137,
	"hairmessy01": 0x000A9D6F,
}
#races whose head textures are the plain human set the sprites were baked with
RACE = {0x0002A7E5: 0x0000424A, 0x00099D05: 0x0000424A, 0x0015F92C: 0x000038E6, 0x0014E83C: 0x00000019}
APPAREL = {
	"meshes\\armor\\ncr_civillian\\ncr_civ_01_m.nif": 0x0011F87B,
	"meshes\\armor\\wastelandsettler02\\m\\outfit.nif": 0x0001BA00,
	"meshes\\armor\\headgear\\cowboyhat\\cowboyhat.nif": 0x000E2DD0,
	"meshes\\armor\\1950stylecasual01\\f\\outfit.nif": 0x0001EA6D,
	"meshes\\armor\\ncr_civillian\\ncr_civ_02_m.nif": 0x0011F87C,
	"meshes\\armor\\headgear\\ncr_civillian\\ncr_civ_h1.nif": 0x0011F87E,
}


def spectator(form_id, figure, donor):
	sex = figure["sex"]
	hair = HAIR[Path(figure["hair"].replace("\\", "/")).stem]
	apparel = [APPAREL[figure["outfit"]]] + ([APPAREL[figure["hat"]]] if figure["hat"] else [])
	face = {kind: data for kind, data in donor if kind in ("FGGS", "FGGA", "FGTS", "NAM6", "NAM7")}
	if len(face) != 5:
		raise ValueError(f"donor {figure['npc']} lacks facegen or height data")
	editor_id = f"DrvCrowdSpectator{figure['variant']}"
	#ACBS: flags (0x1 female), fatigue, barter, level, calc min, calc max, speed, karma, disposition, template flags
	acbs = struct.pack("<IHHhHHHfhH", 1 if sex == "female" else 0, 50, 0, 1, 0, 0, 100, 0.0, 35, 0)
	#AIDT: unaggressive, cowardly, energy 50, responsibility 50, neutral mood, no services, helps nobody
	aidt = struct.pack("<BBBBB3sIbBBBi", 0, 0, 50, 50, 0, b"\0" * 3, 0, 0, 0, 0, 0, 0)
	subrecords = [
		textsub("EDID", editor_id),
		hexsub("OBND", bytes.fromhex("e9ffefff0000170011008400")),
		textsub("FULL", "Spectator"),
		textsub("MODL", "Characters\\_Male\\Skeleton.NIF"),
		hexsub("ACBS", acbs),
		formsub("VTCK", VOICE[sex]),
		formsub("RNAM", RACE[int(figure["npc"], 16)]),
		hexsub("EAMT", struct.pack("<H", 0xFF)),
	]
	subrecords += [hexsub("CNTO", struct.pack("<Ii", item, 1)) for item in apparel]
	subrecords += [
		hexsub("AIDT", aidt),
		formsub("PKID", DEFAULT_STAY_AT_CURRENT_LOCATION),
		formsub("CNAM", SETTLER_NV_CLASS),
		hexsub("DATA", struct.pack("<i7B", 100, *[5] * 7)),
		hexsub("DNAM", bytes([5] * 14 + [0] * 14)),
		formsub("PNAM", BROW[sex]),
		formsub("HNAM", hair),
		formsub("ENAM", EYE_DEFAULT),
		hexsub("HCLR", bytes(figure["hair_colour_rgb"]) + b"\0"),
		hexsub("NAM4", struct.pack("<I", 6)),
		hexsub("FGGS", face["FGGS"]),
		hexsub("FGGA", face["FGGA"]),
		hexsub("FGTS", face["FGTS"]),
		hexsub("NAM5", struct.pack("<H", 0xFF)),
		hexsub("NAM6", face["NAM6"]),
		hexsub("NAM7", face["NAM7"]),
	]
	return record("NPC_", form_id, editor_id, subrecords)


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	figures = json.loads(LAYOUT.read_text(encoding="utf-8"))["figures"]
	donors = esm_records({("NPC_", int(figure["npc"], 16)) for figure in figures})
	existing = {item.get("editor_id"): item for item in manifest_records(manifest)}
	taken = {int(item["form_id"], 16) for item in manifest_records(manifest)}
	group = next(item for item in manifest["groups"] if item["signature"] == "NPC_")
	for figure in figures:
		form_id = FIRST_ID + figure["variant"]
		value = spectator(form_id, figure, donors[("NPC_", int(figure["npc"], 16))])
		old = existing.get(value["editor_id"])
		if old:
			if old["form_id"] != value["form_id"] or old["signature"] != "NPC_":
				raise ValueError(f"{value['editor_id']} already exists as {old['signature']} {old['form_id']}")
			old.clear()
			old.update(value)
		else:
			if form_id in taken:
				raise ValueError(f"form id {form_id:08X} is taken")
			group["records"].append(value)
		print(f"{form_id:08X} {value['editor_id']}")
	update_metadata(manifest)
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	(ROOT / "dist/New Vegas Drivables.esm").write_bytes(build_esp(manifest))
	print(f"record_count {manifest['record_count']}, sha256 {manifest['expected_sha256']}")


if __name__ == "__main__":
	main()
