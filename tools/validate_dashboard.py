#!/usr/bin/env python3

import re
import xml.etree.ElementTree as ET
from pathlib import Path

from PIL import Image


ROOT = Path(__file__).resolve().parents[1]
XML = ROOT / "mod" / "menus" / "prefabs" / "Drivables" / "DrivablesDashboard.xml"
TEXTURES = ROOT / "mod" / "textures" / "drivables" / "interface" / "dashboard"
CONFIG_MENU = ROOT / "drivables" / "ConfigMenu.cpp"


def fail(message):
	raise SystemExit(f"dashboard validation: FAIL: {message}")


def parse_fragment():
	text = XML.read_text(encoding="utf-8")
	for entity, value in (("&nosystemcolor;", "0"), ("&left;", "0"), ("&center;", "1"), ("&right;", "2"), ("&true;", "1"), ("&false;", "0")):
		text = text.replace(entity, value)
	try:
		return ET.fromstring(f"<root>{text}</root>")
	except ET.ParseError as error:
		fail(f"prefab does not parse: {error}")


def string_array(source, name):
	match = re.search(rf'{name}\[\]\s*=\s*\{{([^}}]+)\}}', source)
	return re.findall(r'"([^"]+)"', match.group(1)) if match else []


def main():
	root = parse_fragment()
	tiles = {tile.get("name"): tile for tile in root}
	if len(tiles) != len(root):
		fail("prefab tile names are not unique")
	cluster = tiles.get("vehCluster")
	if cluster is None or cluster.findtext("_scale") != "1":
		fail("road cluster does not expose its scale trait")
	if cluster.findtext("_fuelAvailable") != "1" or "_fuelAvailable" not in ET.tostring(tiles["vehFuelNeedle"], encoding="unicode"):
		fail("fuel needle is not gated by fuel availability")
	if cluster.findtext("_speedometer") != "1" or cluster.findtext("_baseWidth") != "300":
		fail("default road geometry and speedometer visibility changed")
	for name in ("vehSpeedNeedle", "vehRpmPointer", "vehSpeedD0", "vehSpeedD1", "vehSpeedD2", "vehGearGlyph"):
		if "_speedometer" not in ET.tostring(tiles[name].find("visible"), encoding="unicode"):
			fail(f"{name} is not hidden with the boat speedometer")
	for name in ("vehFuelNeedle", "vehCondNeedle"):
		if "_speedometer" in ET.tostring(tiles[name].find("visible"), encoding="unicode"):
			fail(f"{name} incorrectly depends on speedometer visibility")
	stamina = tiles.get("vehHorseStamina")
	if stamina is None or stamina.findtext("visible") != "0":
		fail("horse stamina must exist as a hidden independent HUD panel")
	if stamina.findtext("locus") != "1":
		fail("horse stamina panel must establish a local coordinate origin")
	stamina_children = {tile.get("name"): tile for tile in stamina}
	for name in ("vehHorseStaminaBack", "vehHorseStaminaFill"):
		if name not in stamina_children:
			fail(f"missing {name}")
	rose = tiles.get("vehTankRose")
	if rose is None or rose.findtext("visible") != "0":
		fail("tank rose must exist hidden until a turret ride shows it")
	for name in ("vehTankTurret", "vehTankReloadBack", "vehTankReloadFill"):
		tile = tiles.get(name)
		if tile is None or "vehTankRose" not in ET.tostring(tile.find("visible"), encoding="unicode"):
			fail(f"{name} must follow the tank rose's visibility")
	for name in ("vehTankMslLamp", "vehTankMslSpent"):
		tile = tiles.get(name)
		if tile is None or tile.findtext("visible") != "0":
			fail(f"{name} must exist as a lamp the runtime lights")
	if "_ang" not in ET.tostring(tiles["vehTankTurret"], encoding="unicode"):
		fail("tank turret pointer has no bearing trait")
	if "_fill" not in ET.tostring(tiles["vehTankReloadFill"].find("width"), encoding="unicode"):
		fail("tank reload fill does not scale with its fill trait")
	if "ActionPoints" in tiles:
		fail("dashboard prefab must not shadow the vanilla AP tile")
	for name in (
		"vehSpeedNeedle", "vehRpmPointer", "vehFuelNeedle", "vehCondNeedle",
		"vehLampFuel", "vehLampEng", "vehLampBoost", "vehLampBoostSpent",
		"vehSpeedD0", "vehSpeedD1", "vehSpeedD2", "vehGearGlyph",
	):
		tile = tiles.get(name)
		if tile is None:
			fail(f"missing {name}")
		for trait in ("width", "height", "x", "y"):
			value = ET.tostring(tile.find(trait), encoding="unicode")
			if "_scale" not in value:
				fail(f"{name}:{trait} does not follow compact scale")

	for style in ("bakelite", "chrome", "utility"):
		mph = TEXTURES / f"cluster_{style}.dds"
		kmh = TEXTURES / f"cluster_{style}_kmh.dds"
		for path in (mph, kmh, TEXTURES / f"cluster_{style}_nofuel.dds", TEXTURES / f"cluster_{style}_nofuel_kmh.dds"):
			if not path.is_file():
				fail(f"missing {path.name}")
			with Image.open(path) as image:
				if image.size != (300, 178) or image.format != "DDS":
					fail(f"{path.name} is not the authored 300x178 DDS face")
		if mph.read_bytes() == kmh.read_bytes():
			fail(f"{style} metric face duplicates the MPH face")
		for suffix in ("_boat", "_nofuel_boat"):
			path = TEXTURES / f"cluster_{style}{suffix}.dds"
			if not path.is_file():
				fail(f"missing {path.name}")
			with Image.open(path) as image:
				if image.size != (104, 178) or image.format != "DDS":
					fail(f"{path.name} does not fit the boat's gauge panel")

	menu = CONFIG_MENU.read_text(encoding="utf-8")
	if string_array(menu, "kUnitChoices") != ["MPH", "KM/H"]:
		fail("native speed-unit choices do not match runtime order")
	if string_array(menu, "kDashboardChoices") != ["FULL", "COMPACT", "OFF"]:
		fail("native road-dashboard choices do not match runtime order")

	radio = (ROOT / "drivables" / "VehicleRadio.cpp").read_text(encoding="utf-8")
	if 'return "Radio off"' in radio:
		fail("radio power-off still emits a HUD message")

	print("dashboard validation: PASS")


if __name__ == "__main__":
	main()
