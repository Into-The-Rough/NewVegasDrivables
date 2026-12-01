#!/usr/bin/env python3

import hashlib
import json
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp


ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/esp_manifest.json"
FLEET = {
	0x01000ADB: (0x01000B06, "Buggy", "drivables\\buggy\\buggy_onebody.nif"),
	0x01000ADF: (0x01000B07, "Hotrod", "drivables\\hotrod\\hotrod_onebody.nif"),
	0x01000AF3: (0x01000B09, "Old Rusty Car", "drivables\\old_rusty_car\\old_rusty_car_onebody.nif"),
	0x01000AF8: (0x01000B0A, "Type 736 Buggy", "drivables\\buggy_736\\buggy_736_onebody.nif"),
	0x01000AFB: (0x01000B0B, "Corvega Atomic V8", "drivables\\corvega\\corvega_onebody.nif"),
	0x01000AFE: (0x01000B0C, "Flatbed Truck", "drivables\\truck_flatbed\\truck_flatbed_onebody.nif"),
	0x01000B03: (0x01000B0D, "Highwayman", "drivables\\highwayman\\highwayman_onebody.nif"),
	0x01000B10: (0x01000B12, "Patrol Car", "drivables\\patrol_car\\patrol_car_onebody.nif"),
	0x01000B14: (0x01000B16, "Golf Cart", "drivables\\golf_cart\\golf_cart_onebody.nif"),
	0x01000B17: (0x01000B1A, "Death Car", "drivables\\death_car\\death_car_onebody.nif"),
}
SPECIAL = {
	0x01000AE6: (0x01000B1F, "Rusty Bicycle", "drivables\\bicycle\\bicycle_onebody.nif"),
	0x01000AE9: (0x01000B1E, "Motorcycle", "drivables\\motorcycle\\motorcycle_onebody.nif"),
	0x01000AEF: (None, "Skateboard", "drivables\\skateboard\\skateboard_onebody.nif"),
	0x01000AF6: (None, "Unicycle", "drivables\\unicycle\\unicycle_onebody.nif"),
	0x01000B01: (None, "Wheelchair", "drivables\\wheelchair\\wheelchair_onebody.nif"),
	0x01000B26: (None, "Hopper", "drivables\\hopper\\hopper_onebody.nif"),
	0x01000B2A: (None, "Pogo Stick", "drivables\\pogo\\pogo_onebody.nif"),
	0x01000B2D: (0x01000B36, "Hover Bike", "drivables\\hoverbike\\hoverbike_onebody.nif"),
	0x01000BAD: (None, "Motor Chariot", "drivables\\motor_chariot\\motor_chariot_onebody.nif"),
}
PARKED_PROXIES = {
	0x01000B05, 0x01000B08, 0x01000B0F, 0x01000B1C,
	0x01000B2E, 0x01000B2F, 0x01000B30, 0x01000B31,
	0x01000B32, 0x01000B33, 0x01000B34, 0x01000B35,
	0x01000B37,
}


def item(record, signature):
	values = [entry for entry in record["subrecords"] if entry["type"] == signature]
	if len(values) != 1:
		raise ValueError(f'{record["form_id"]} has {len(values)} {signature} subrecords')
	return deepcopy(values[0])


def main():
	manifest = json.loads(MANIFEST.read_text(encoding="utf-8"))
	groups = {group["signature"]: group for group in manifest["groups"]}
	creatures = groups["CREA"]["records"]
	containers = groups["CONT"]["records"]
	creature_by_id = {int(record["form_id"], 16): record for record in creatures}
	container_by_id = {int(record["form_id"], 16): record for record in containers}

	for public_id, (proxy_id, name, model) in FLEET.items():
		proxy = container_by_id.get(proxy_id)
		if proxy:
			proxy["subrecords"] = [entry for entry in proxy["subrecords"]
				if entry["type"] not in {"FULL", "MODL"}]
			proxy["subrecords"].insert(2, {"type": "FULL", "text": name + "\0"})
			proxy["subrecords"].insert(3, {"type": "MODL", "text": model + "\0"})

		if public_id in creature_by_id:
			source = creature_by_id[public_id]
			creatures.remove(source)
		elif public_id in container_by_id:
			source = container_by_id[public_id]
			containers.remove(source)
		else:
			raise ValueError(f"missing public vehicle {public_id:08X}")
		template = proxy or source

		public = {
			"signature": "CONT",
			"form_id": f"{public_id:08X}",
			"flags": template["flags"],
			"revision": template["revision"],
			"version": template["version"],
			"unknown": template["unknown"],
			"subrecords": [item(source, "EDID"), item(template, "OBND"),
				{"type": "FULL", "text": name + "\0"},
				{"type": "MODL", "text": model + "\0"}, item(template, "DATA")],
			"editor_id": item(source, "EDID")["text"].rstrip("\0"),
		}
		containers.append(public)

	container_template = container_by_id.get(0x01000B06) or container_by_id.get(0x01000ADB)
	if not container_template:
		raise ValueError("missing one-body container template")
	for public_id, (proxy_id, name, model) in SPECIAL.items():
		if public_id in creature_by_id:
			source = creature_by_id[public_id]
			creatures.remove(source)
		elif public_id in container_by_id:
			source = container_by_id[public_id]
			containers.remove(source)
		else:
			raise ValueError(f"missing special vehicle {public_id:08X}")
		template = source if source["signature"] == "CONT" else container_template
		if proxy_id is not None:
			proxy = container_by_id.get(proxy_id)
			if proxy:
				proxy["subrecords"] = [entry for entry in proxy["subrecords"]
					if entry["type"] not in {"FULL", "MODL"}]
				proxy["subrecords"].insert(2, {"type": "FULL", "text": name + "\0"})
				proxy["subrecords"].insert(3, {"type": "MODL", "text": model + "\0"})
				template = proxy
		public = {
			"signature": "CONT",
			"form_id": f"{public_id:08X}",
			"flags": template["flags"],
			"revision": template["revision"],
			"version": template["version"],
			"unknown": template["unknown"],
			"subrecords": [item(source, "EDID"), item(source, "OBND"),
				{"type": "FULL", "text": name + "\0"},
				{"type": "MODL", "text": model + "\0"}, item(template, "DATA")],
			"editor_id": item(source, "EDID")["text"].rstrip("\0"),
		}
		containers.append(public)

	obsolete = PARKED_PROXIES | {
		proxy_id for proxy_id, name, model in (*FLEET.values(), *SPECIAL.values())
		if proxy_id is not None
	}
	containers[:] = [record for record in containers
		if int(record["form_id"], 16) not in obsolete]
	containers.sort(key=lambda record: int(record["form_id"], 16))
	record_count = sum(len(group["records"]) for group in manifest["groups"])
	manifest["record_count"] = record_count
	hedr = next(entry for entry in manifest["header"]["subrecords"]
		if entry["type"] == "HEDR")
	version, _old_count, next_id = struct.unpack("<fII", bytes.fromhex(hedr["hex"]))
	hedr["hex"] = struct.pack("<fII", version, record_count, next_id).hex()
	manifest["expected_sha256"] = ""
	output = build_esp(manifest)
	manifest["expected_sha256"] = hashlib.sha256(output).hexdigest()
	MANIFEST.write_text(json.dumps(manifest, indent="\t") + "\n", encoding="utf-8")
	print(f"authored {len(FLEET) + len(SPECIAL)} direct one-body vehicle forms")


if __name__ == "__main__":
	main()
