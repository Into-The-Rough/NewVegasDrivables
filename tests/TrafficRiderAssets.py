"""Check the shipped traveller distribution and native leveled/template records."""
import copy
import json
import struct
import sys
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import add_hostile_encounter_records as hostile
import add_traffic_riders as author
from make_esp import build_esp, manifest_records, value_bytes


manifest = json.loads((ROOT / "tools/esp_manifest.json").read_text())
own = {r["editor_id"]: r for r in manifest_records(manifest) if r.get("editor_id")}
vanilla, by_id = hostile.esm_index({"NPC_", "LVLN", "FACT", "RACE"})
by_id.update({int(r["form_id"], 16): (r["signature"], int(r["form_id"], 16),
	[(s["type"], value_bytes(s)) for s in r["subrecords"]]) for r in own.values()})


def field(record, kind):
	return next((data for tag, data in record[2] if tag == kind), None)


def walk(fid, trail=()):
	assert fid not in trail, "template/list cycle"
	r = by_id[fid]
	name = field(r, "EDID").rstrip(b"\0").decode()
	assert not any(word in name.lower() for word in ("ncr", "dead", "unique", "refugee", "follower")), name
	if r[0] == "LVLN":
		assert field(r, "LVLD") == b"\0" and not field(r, "LVLF")[0] & 4
		assert not field(r, "LVLG"), "global chance-none overrides pool"
		leaves = set()
		for tag, data in r[2]:
			if tag != "LVLO":
				continue
			level, _, base, count, _ = struct.unpack("<HHIHH", data)
			assert level == count == 1, name
			leaves |= walk(base, trail + (fid,))
		return leaves
	assert r[0] == "NPC_", name
	assert not struct.unpack_from("<I", field(r, "ACBS"))[0] & 2, "essential actor"
	assert not field(r, "SCRI"), "scripted actor"
	assert all(struct.unpack_from("<I", data)[0] != vanilla["ncrfactionnv"][1]
		for tag, data in r[2] if tag == "SNAM"), "NCR-affiliated actor"
	race = field(r, "RNAM")
	if race:
		assert not struct.unpack_from("<I", field(by_id[struct.unpack("<I", race)[0]], "DATA"), 32)[0] & 4, "child"
	template = field(r, "TPLT")
	if template:
		walk(struct.unpack("<I", template)[0], trail + (fid,))
	return {fid}


pool = own["DrvTrafficDrivers"]
assert int(pool["form_id"], 16) == 0x01000B51, "existing saves keep the rider pool ID"
entries = Counter(struct.unpack("<HHIHH", value_bytes(s))[2] for s in pool["subrecords"] if s["type"] == "LVLO")
expected = {"VarProspectorAllGroups": 10, "DrvTrafficWastelander": 5, "VarMercenaryAllGroups": 3,
	"VarMerchantTravelerAllGroups": 1, "DrvTrafficGhoul": 1}
resolved = {int(own[name]["form_id"], 16) if name in own else vanilla[name.lower()][1]: weight
	for name, weight in expected.items()}
assert entries == resolved and sum(entries.values()) == 20
walk(int(pool["form_id"], 16))
for name, count in [("VarProspectorAllGroups", 18), ("VarWastelander", 26),
	("VarMercenaryAllGroups", 18), ("VarMerchantTravelerAllGroups", 8), ("VarWastelanderGhoul", 3)]:
	assert len(walk(vanilla[name.lower()][1])) == count, name
neutral = vanilla["nvprospectormale"]
for name, source in [("DrvTrafficWastelander", "VarWastelander"), ("DrvTrafficGhoul", "VarWastelanderGhoul")]:
	r = by_id[int(own[name]["form_id"], 16)]
	assert field(r, "TPLT") == struct.pack("<I", vanilla[source.lower()][1])
	assert struct.unpack_from("<H", field(r, "ACBS"), 22)[0] == 0x1DB
	factions = [data for tag, data in r[2] if tag == "SNAM"]
	wanted = [data for tag, data in neutral[2] if tag == "SNAM"]
	if name == "DrvTrafficGhoul":
		wanted.append(struct.pack("<IB3x", vanilla["ghoulfaction"][1], 0))
	assert factions == wanted
	assert [data for tag, data in r[2] if tag == "PKID"] == [data for tag, data in neutral[2] if tag == "PKID"]
	assert not field(r, "SCRI")
for script in ("DrvTrafficEncounterScript", "DrvBicycleJourneyScript"):
	assert "set rDrivers to DrvTrafficDrivers" in next(s["text"] for s in own[script]["subrecords"] if s["type"] == "SCTX")
again = copy.deepcopy(manifest)
author.apply(again)
assert again == manifest, "authoring must be idempotent"
assert build_esp(manifest) == (ROOT / "dist/New Vegas Drivables.esm").read_bytes(), "shipped ESM differs"
print("traffic riders: exact 50/25/15/5/5 mix, 73 vanilla variants, no NCR/children/scripts, civilian overrides, stable IDs and ESM roundtrip PASS")
