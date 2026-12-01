#!/usr/bin/env python3

import json
import re
import struct
import xml.etree.ElementTree as ET
from pathlib import Path

from add_horse_feed_record import EDITOR_ID, horse_feed_record
from export_esp_manifest import export_manifest
from make_esp import DEFAULT_DIST, DEFAULT_MANIFEST, build_esp, manifest_records


ROOT = Path(__file__).resolve().parents[1]
WHEEL = ROOT / "mod/menus/Drivables/HorseCommandWheel.xml"
ICON_PREFAB = ROOT / "mod/menus/prefabs/horse_icon_wheel.xml"
ICON_ROOT = ROOT / "mod/textures/interface/drivables/horsewheel"
ICON_NAMES = ("active", "feed", "follow", "wait", "ride", "untether",
	"saddlebags", "pet", "stimpak")


def main():
	manifest = json.loads(DEFAULT_MANIFEST.read_text(encoding="utf-8"))
	records = [record for record in manifest_records(manifest)
		if record.get("editor_id") == EDITOR_ID]
	if records != [horse_feed_record()]:
		raise ValueError(f"{EDITOR_ID} record is missing or differs")
	built = build_esp(manifest)
	dist_records = [record for record in manifest_records(export_manifest(DEFAULT_DIST))
		if record.get("editor_id") == EDITOR_ID]
	if dist_records != [horse_feed_record()]:
		raise ValueError(f"dist ESP {EDITOR_ID} record is missing or differs")

	xml = WHEEL.read_text(encoding="utf-8")
	prefab = ICON_PREFAB.read_text(encoding="utf-8")
	parsed = re.sub(r"&[-A-Za-z0-9_]+;", "0", xml)
	root = ET.fromstring(parsed)
	prefab_root = ET.fromstring("<root>" +
		re.sub(r"&[-A-Za-z0-9_]+;", "0", prefab) + "</root>")
	ids = [int(value) for value in re.findall(r"<id>\s*(\d+)\s*</id>", xml)]
	if sorted(ids) != list(range(19)):
		raise ValueError(f"wheel tile IDs differ: {sorted(ids)}")
	for required in ("CWM_Button_Feed", "CWM_Button_Saddlebags", "CWM_Button_Stimpak",
		"CWM_HealthFill", "CWM_StaminaFill"):
		if not any(tile.get("name") == required for tile in root.iter()):
			raise ValueError(f"wheel is missing {required}")
	if xml.count('<include src="horse_icon_wheel.xml"/>') != 8:
		raise ValueError("wheel must use the compact icon prefab for eight commands")
	prefab_images = list(prefab_root.findall("image"))
	if len(prefab_images) != 4 or any(
		image.findtext("width", "").strip() != "112" or
		image.findtext("height", "").strip() != "112"
		for image in prefab_images):
		raise ValueError("horse icon prefab must contain four 112x112 images")
	for name in ICON_NAMES:
		for state in ("off", "on"):
			filename = f"{name}_{state}.dds"
			if f"Interface\\Drivables\\HorseWheel\\{filename}" not in xml:
				raise ValueError(f"wheel does not reference {filename}")
			path = ICON_ROOT / filename
			header = path.read_bytes()[:128]
			if len(header) != 128 or header[:4] != b"DDS ":
				raise ValueError(f"invalid DDS header: {path}")
			height, width = struct.unpack_from("<II", header, 12)
			if (width, height) != (512, 512) or header[84:88] != b"DXT5":
				raise ValueError(f"invalid horse wheel texture: {path}")
	print(f"horse care assets valid ({len(built)} bytes, tile IDs 0-18, "
		f"{len(ICON_NAMES) * 2} icons)")


if __name__ == "__main__":
	main()
