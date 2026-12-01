#!/usr/bin/env python3

from pathlib import Path
import xml.etree.ElementTree as ET


root = Path(__file__).resolve().parents[1]
prefab = root / "mod/menus/prefabs/Drivables/DrivablesServiceCard.xml"
registration = root / "mod/uio/public/DrivablesServiceCard.txt"

xml = prefab.read_text(encoding="utf-8")
raw_xml = xml
for entity, value in {
    "&nosystemcolor;": "0",
    "&right;": "2",
    "&center;": "1",
}.items():
    xml = xml.replace(entity, value)
xml = xml.replace("_VUI+", "_VUIPlus")

card = ET.fromstring(xml)
assert card.tag == "rect"
assert card.attrib.get("name") == "vehServiceCard"
assert card.findtext("visible", "").strip() == "0"
assert not card.findall(".//id")

names = [element.attrib["name"] for element in card.iter() if "name" in element.attrib]
assert len(names) == len(set(names))
tiles = {element.attrib["name"]: element for element in card.iter()
         if "name" in element.attrib}

required = {
    "vehServiceProof",
    "vehServiceAccent",
    "vehServiceStyleBakelite",
    "vehServiceStyleChrome",
    "vehServiceStyleUtility",
    "vehServiceStyleHolo",
    "vehServiceEyebrow",
    "vehServiceName",
    "vehServiceClass",
    "vehServiceFooterPanel",
    "vehServiceFooter",
    "vehServiceStyleMark",
}
for index in range(6):
    required.add(f"vehServiceRow{index}")
assert required.issubset(names)
assert card.findtext("font", "").strip() == "2"
assert card.findtext("width", "").strip() == "470"
assert card.findtext("height", "").strip() == "384"
assert tiles["vehServiceProof"].findtext("alpha", "").strip() == "0"

text_fields = {"vehServiceEyebrow", "vehServiceName", "vehServiceClass",
               "vehServiceFooter"}
for name in text_fields:
    tile = tiles[name]
    assert tile.tag == "text"
    assert int(tile.findtext("depth", "0")) >= 4
    assert int(tile.findtext("brightness", "0")) == 255
    assert int(tile.findtext("alpha", "0")) >= 180
    assert int(tile.findtext("font", "9")) <= 2

assert tiles["vehServiceEyebrow"].findtext("visible", "").strip() == "0"
assert raw_xml.count('<include src="card_info.xml"/>') == 6

row_y = [52, 96, 140, 184, 228, 272]
for index in range(6):
    row = tiles[f"vehServiceRow{index}"]
    assert row.tag == "rect"
    include = row.find("include")
    assert include is not None and include.attrib.get("src") == "card_info.xml"
    assert row.findtext("visible", "").strip() == "0"
    assert int(row.findtext("y", "-1")) == row_y[index]
    assert row.findtext("height", "").strip() == "44"
    assert row.findtext("font", "").strip() == "2"
    assert row.findtext("_Font", "").strip() == "2"
    assert row.findtext("alpha", "").strip() == "255"
    assert row.findtext("brightness", "").strip() == "255"
    assert row.findtext("_line_alpha", "").strip() == "150"
    assert row.findtext("_VUIPlusNoLabel", "").strip() == "0"
    assert row.findtext("_VUIPlusNoBlink", "").strip() == "1"
    assert row.findtext("_VUIPlusNoWrap", "").strip() == "1"
    assert row.find("_title") is not None
    assert row.find("_value") is not None
    width = ET.tostring(row.find("width"), encoding="unicode")
    assert 'src="parent()"' in width and 'trait="width"' in width
    assert "<div>2</div>" not in width
    assert row.findtext("x", "").strip() == "0"

assert "vehServiceRow0Label" not in raw_xml
assert tiles["vehServiceStyleMark"].findtext("visible", "").strip() == "0"

lines = [line.strip() for line in registration.read_text(encoding="utf-8").splitlines()
         if line.strip()]
assert lines == [
    r"Drivables\DrivablesServiceCard.xml::MessageMenu",
    "true",
]

print("service card prefab contract passed")
