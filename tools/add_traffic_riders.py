#!/usr/bin/env python3
import json
import struct

import add_encounter_records as records
import add_hostile_encounter_records as hostile
from add_population_records import TEMPLATED_SHAPE, templated_npc
from make_esp import build_esp, manifest_blob_records, manifest_records, update_metadata, value_bytes, write_atomic


POOLS = [("VarProspectorAllGroups", 10), ("DrvTrafficWastelander", 5),
	("VarMercenaryAllGroups", 3), ("VarMerchantTravelerAllGroups", 1), ("DrvTrafficGhoul", 1)]
CIVILIANS = [("DrvTrafficWastelander", "VarWastelander"), ("DrvTrafficGhoul", "VarWastelanderGhoul")]
#nvse GameForms.h TESActorBaseData::TemplateFlags
USE_FACTIONS, USE_PACKAGES, USE_SCRIPT = 1 << 2, 1 << 5, 1 << 9


def apply(manifest):
	vanilla, _ = hostile.esm_index({"NPC_", "LVLN", "FACT"})
	ids = records.editor_ids(manifest)
	used = [int(r["form_id"], 16) for r in manifest_records(manifest)]
	used += [fid for _, fid in manifest_blob_records(manifest)]
	next_id = max(fid for fid in used if fid >> 24 == 1) + 1
	shape = vanilla[TEMPLATED_SHAPE.lower()][2]
	neutral = vanilla["nvprospectormale"][2]
	npcs = records.group(manifest, "NPC_")["records"]
	for name, source in CIVILIANS:
		if name not in ids:
			ids[name], next_id = next_id, next_id + 1
		npc = templated_npc(ids[name], name, shape, vanilla[source.lower()][1])
		for sub in npc["subrecords"]:
			if sub["type"] == "ACBS":
				data = bytearray(value_bytes(sub))
				flags = struct.unpack_from("<H", data, 22)[0]
				struct.pack_into("<H", data, 22, flags & ~(USE_FACTIONS | USE_PACKAGES | USE_SCRIPT))
				sub["hex"] = data.hex()
		#keep vanilla faces, outfits and stats, supply civilian factions and local packages
		snams = [records.hexsub(kind, data) for kind, data in neutral if kind == "SNAM"]
		if name == "DrvTrafficGhoul":
			snams.append(records.hexsub("SNAM", struct.pack("<IB3x", vanilla["ghoulfaction"][1], 0)))
		pkids = [records.hexsub(kind, data) for kind, data in neutral if kind == "PKID"]
		acbs_idx = next(i for i, s in enumerate(npc["subrecords"]) if s["type"] == "ACBS")
		npc["subrecords"][acbs_idx + 1:acbs_idx + 1] = snams
		aidt_idx = next(i for i, s in enumerate(npc["subrecords"]) if s["type"] == "AIDT")
		npc["subrecords"][aidt_idx + 1:aidt_idx + 1] = pkids
		old = next((r for r in npcs if r.get("editor_id") == name), None)
		if old is None:
			npcs.append(npc)
		else:
			old.update(npc)
	pool = next(r for r in records.group(manifest, "LVLN")["records"] if r.get("editor_id") == "DrvTrafficDrivers")
	pool["subrecords"] = [records.textsub("EDID", "DrvTrafficDrivers"), records.hexsub("OBND", bytes(12)),
		records.hexsub("LVLD", b"\x00"), records.hexsub("LVLF", b"\x03")]
	for name, weight in POOLS:
		fid = ids[name] if name in ids else vanilla[name.lower()][1]
		pool["subrecords"] += [records.hexsub("LVLO", struct.pack("<HHIHH", 1, 0, fid, 1, 0)) for _ in range(weight)]
	update_metadata(manifest)


def main():
	manifest = json.loads(records.MANIFEST.read_text())
	assert build_esp(manifest) == (records.ROOT / "dist/New Vegas Drivables.esm").read_bytes(), "manifest and ESM differ"
	apply(manifest)
	write_atomic(records.MANIFEST, (json.dumps(manifest, indent="\t") + "\n").encode())
	write_atomic(records.ROOT / "dist/New Vegas Drivables.esm", build_esp(manifest))
	print("traffic riders: 50% prospectors, 25% wastelanders, 15% mercenaries, 5% merchants, 5% ghouls")


if __name__ == "__main__":
	main()
