#!/usr/bin/env python3

import argparse
import json
from pathlib import Path
import re

from make_esp import write_atomic


ROOT = Path(__file__).resolve().parents[1]
REPORTS = {
	"interceptor": ROOT / "assets/work/interceptor/parts_report.json",
	"desoto": ROOT / "assets/work/desoto/damage_profiles.json",
	"jeep_army": ROOT / "assets/work/jeep_army/damage_profiles.json",
}
DOORS = ("DoorFL", "DoorFR", "DoorRL", "DoorRR")
PARTS = {
	"interceptor": {"DoorFL", "DoorFR", "Hood", "BumperFront", "BumperRear"},
	"desoto": {"DoorFL", "DoorFR", "DoorRL", "DoorRR", "DeSotoBoot", "Hood", "BumperFront", "BumperRear"},
	"jeep_army": {"Hood", "BumperFront", "BumperRear"},
}


def vector(values):
	return "{" + ", ".join(f"{v:.6f}f" for v in values) + "}"


def replace_profile(source, form, row):
	start = source.index("kProfiles[] = {") + len("kProfiles[] = {")
	indent = source[source.rfind("\n", 0, start) + 1:start].split("static")[0].split("inline")[0]
	depth = 0
	entry = None
	for i in range(start, len(source)):
		if source[i] == "{":
			if depth == 0:
				entry = i
			depth += 1
		elif source[i] == "}":
			if depth == 0:
				prefix = source[:i].rstrip()
				if not prefix.endswith((",", "{")):
					prefix += ","
				return prefix + "\n" + indent + "\t" + row + ",\n" + indent + source[i:]
			depth -= 1
			if depth == 0 and re.match(r"\{\s*0x0*" + f"{form:X}" + r"\s*,", source[entry:i + 1]):
				return source[:entry] + row + source[i + 1:]
	raise ValueError("profile array is unterminated")


def generate():
	paths = {name: ROOT / "drivables" / filename for name, filename in (
		("doors", "GeneratedDoorProfiles.h"), ("bonnets", "BonnetProfiles.h"),
		("bumpers", "BumperProfiles.h"), ("lamps", "RearLightProfiles.h"), ("boots", "BootProfiles.h"))}
	content = {name: path.read_text() for name, path in paths.items()}
	for car, path in REPORTS.items():
		report = json.loads(path.read_text())
		form = report["profile"]
		parts = {part["node"]: part for part in report["parts"]}
		assert set(parts) == PARTS[car]
		regions = []
		door_nodes = tuple(node for node in DOORS if node in parts)
		for node in door_nodes:
			p = parts[node]
			regions.append("{" + ", ".join(vector(p[key]) for key in
				("hit_minimum", "hit_maximum", "center_offset")) + "}")
		tail = ""
		if door_nodes[2:]:
			props = ", ".join(f"0x{parts[n]['prop']:06X}" for n in door_nodes[2:])
			markers = ", ".join(json.dumps(parts[n]["marker"]) for n in door_nodes[2:])
			tail = f", 15, {{{props}}}, {{{markers}}}"
		if door_nodes:
			row = f"{{0x{form:06X}, {{{', '.join(regions)}}}{tail}}}"
			content["doors"] = replace_profile(content["doors"], form, row)
		if "DeSotoBoot" in parts:
			p = parts["DeSotoBoot"]
			constant = "kDesotoCenterOffset"
			declaration = f"\tinline constexpr float {constant}[3] = {vector(p['center_offset'])};"
			if constant in content["boots"]:
				content["boots"] = re.sub(r"\tinline constexpr float " + constant + r"\[3\] = .*;", declaration, content["boots"])
			else:
				content["boots"] = content["boots"].replace("\tinline constexpr Profile kProfiles[] = {", declaration + "\n\tinline constexpr Profile kProfiles[] = {")
			row = f'{{0x{form:06X}, 0x{p["prop"]:06X}, "DeSotoBoot", "{p["marker"]}", {constant}, 58, -145}}'
			content["boots"] = replace_profile(content["boots"], form, row)
		p = parts["Hood"]
		constant = "k" + "".join(word.title() for word in car.split("_")) + "CenterOffset"
		declaration = f"\tinline constexpr float {constant}[3] = {vector(p['center_offset'])};"
		if constant in content["bonnets"]:
			content["bonnets"] = re.sub(r"\tinline constexpr float " + constant + r"\[3\] = .*;",
				declaration, content["bonnets"])
		else:
			content["bonnets"] = content["bonnets"].replace("\tinline constexpr Profile kProfiles[] = {",
				declaration + "\n\tinline constexpr Profile kProfiles[] = {")
		row = f'{{0x{form:06X}, 0x{p["prop"]:06X}, "Hood", "{p["marker"]}", {constant}, '
		row += f'{p["hit_minimum"][0]:.6f}f, 1.2f, false, 750}}'
		content["bonnets"] = replace_profile(content["bonnets"], form, row)
		rows = []
		for node, health in (("BumperFront", 90), ("BumperRear", 80)):
			p = parts[node]
			row = f'{{0x{p["prop"]:06X}, "{node}", "{p["marker"]}", '
			row += ", ".join(vector(p[key]) for key in ("pivot", "center_offset", "minimum", "maximum"))
			row += f", {{1, 0, 0, 0, 1, 0, 0, 0, 1}}, {health}.0f}}"
			rows.append(row)
		row = f"{{0x{form:06X}, 2, {{{', '.join(rows)}}}}}"
		content["bumpers"] = replace_profile(content["bumpers"], form, row)
		lamps = report["rear_lights"]["parts"]
		assert 1 <= len(lamps) <= 2
		rows = ["{" + vector(p["minimum"]) + ", " + vector(p["maximum"]) + "}" for p in lamps]
		row = f"{{0x{form:06X}, {len(lamps)}, {{{', '.join(rows)}}}}}"
		content["lamps"] = replace_profile(content["lamps"], form, row)
	return {paths[name]: text.encode() for name, text in content.items()}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	for path, data in generate().items():
		if args.check:
			assert path.read_bytes() == data, f"{path.name} differs from authored part geometry"
		else:
			write_atomic(path, data)
	print("imported car damage profiles match authored parts" if args.check else "registered imported car parts")


if __name__ == "__main__":
	main()
