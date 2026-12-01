"""Rollover support hulls: every table is its model's build report hull, ids resolve, the Formula racer stands on its own body."""
import configparser
import json
import re
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
CPP = (ROOT / "drivables/ParkedVehicles.cpp").read_text(encoding="utf-8")
REPORTS = {
	"kHotrodSupportHull": "hotrod-replacement",
	"kBuggySupportHull": "apocalyptic-off-road-buggy",
	"kBuggy736SupportHull": "buggy-type-736",
	"kCorvegaSupportHull": "corvega",
	"kTruckFlatbedSupportHull": "truck_flatbed",
	"kTruckArmySupportHull": "truck_army",
	"kTruckFireSupportHull": "truck_fire",
	"kFormulaSupportHull": "nyc_formula",
}
FORMULA_MESHES = ROOT / "mod/meshes/drivables/formula"
failures = 0


def check(result, name):
	global failures
	print(("PASS " if result else "FAIL ") + name)
	if not result:
		failures += 1


def table(symbol):
	match = re.search(r"SupportPoint\s+%s\[\]\s*=\s*\{(.*?)\};" % symbol, CPP, re.S)
	assert match, symbol
	number = r"\s*(-?[\d.]+)f\s*"
	rows = re.findall(r"\{%s,%s,%s\}" % (number, number, number), match.group(1))
	return np.array([[float(value) for value in row] for row in rows])


def cases():
	body = CPP[CPP.index("bool ResolveSupportHull("):]
	body = body[:body.index("default:")]
	return {int(case): symbol for case, symbol in re.findall(r"case\s+(\d+):\s*supportHull\s*=\s*(\w+);", body)}


def transform(block):
	r = block.rotation
	rotation = np.array([[r.m_11, r.m_12, r.m_13], [r.m_21, r.m_22, r.m_23], [r.m_31, r.m_32, r.m_33]], float)
	return rotation, np.array([block.translation.x, block.translation.y, block.translation.z], float), float(block.scale)


def gather(block, rotation, translation, scale, out):
	local_rotation, local_translation, local_scale = transform(block)
	if isinstance(block, (NifFormat.NiTriShape, NifFormat.NiTriStrips)):
		vertices = np.array([[v.x, v.y, v.z] for v in block.data.vertices], float)
		out.append(scale * ((local_scale * (vertices @ local_rotation) + local_translation) @ rotation) + translation)
	elif isinstance(block, NifFormat.NiNode):
		child_rotation = local_rotation @ rotation
		child_translation = scale * (local_translation @ rotation) + translation
		for child in block.children:
			if child is not None:
				gather(child, child_rotation, child_translation, scale * local_scale, out)


def vertices(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.read(stream)
	out = []
	for root in data.roots:
		if isinstance(root, NifFormat.NiNode):
			gather(root, np.eye(3), np.zeros(3), 1.0, out)
	return np.vstack(out)


def main():
	switch = cases()
	tables = {symbol: table(symbol) for symbol in switch.values()}
	check(set(switch.values()) == set(REPORTS), "every support hull table has a build report on record")
	for symbol, folder in REPORTS.items():
		report = json.loads((ROOT / "assets/work" / folder / "build_report.json").read_text(encoding="utf-8"))
		hull = np.round(np.array(report["support_hull"], float), 3)
		points = tables.get(symbol)
		check(points is not None and points.shape == hull.shape and np.allclose(points, hull, atol=2e-3),
			"%s is the support hull of %s/build_report.json" % (symbol, folder))

	ini = configparser.ConfigParser(strict=False, interpolation=None, inline_comment_prefixes=None)
	ini.optionxform = str
	ini.read(ROOT / "config/NewVegasDrivables.ini", encoding="utf-8")
	vehicles = [name for name in ini.sections() if re.fullmatch(r"Vehicle\d+", name)]
	ids = {name: int(ini[name].get("iRolloverSupportHull", "0"), 0) for name in vehicles}
	check(all(not value or value in switch for value in ids.values()), "every iRolloverSupportHull resolves to a table")
	formula = [name for name in vehicles if ini[name].get("sPrompt", "").strip() == "Drive Formula Racer"]
	check(len(formula) == 1, "one profile is the Formula racer")
	if len(formula) == 1:
		check(switch.get(ids[formula[0]]) == "kFormulaSupportHull",
			"[%s] iRolloverSupportHull selects kFormulaSupportHull, not %s" % (formula[0], switch.get(ids[formula[0]])))

	points = tables["kFormulaSupportHull"]
	body = vertices(FORMULA_MESHES / "formula.nif")
	nearest = np.array([np.min(np.linalg.norm(body - point, axis=1)) for point in points])
	check(nearest.max() < .01, "every Formula hull point is a vertex of formula.nif (worst %.4f)" % nearest.max())
	for mesh in ("formula.nif", "formula_onebody.nif"):
		cloud = body if mesh == "formula.nif" else vertices(FORMULA_MESHES / mesh)
		low, high = cloud.min(axis=0), cloud.max(axis=0)
		check(bool(np.all(points >= low - .01) and np.all(points <= high + .01)),
			"Formula hull lies inside the %s bounds" % mesh)
		span, reach = high - low, points.max(axis=0) - points.min(axis=0)
		check(bool(np.all(np.abs(span - reach) < 1)),
			"Formula hull covers the %s length, width and height (%s of %s)" % (mesh,
				"/".join("%.1f" % v for v in reach), "/".join("%.1f" % v for v in span)))
	hotrod = tables["kHotrodSupportHull"]
	hotrod_reach = hotrod.max(axis=0) - hotrod.min(axis=0)
	formula_reach = points.max(axis=0) - points.min(axis=0)
	check(points.shape != hotrod.shape or not np.allclose(points, hotrod, atol=.5),
		"Formula hull is not the hotrod's points")
	check(abs(formula_reach[0] - hotrod_reach[0]) > 5,
		"Formula hull length %.1f is not the hotrod's %.1f" % (formula_reach[0], hotrod_reach[0]))
	check(abs(points[:, 2].min()) < .01, "Formula hull stands on the tyre bottoms at zero")
	if failures:
		raise SystemExit("%d rollover support hull checks failed" % failures)
	print("rollover support hulls passed")


if __name__ == "__main__":
	main()
