#!/usr/bin/env python3
"""Write a truck's parked support hull table from its build report into ParkedVehicles.cpp."""
import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CPP = ROOT / "drivables/ParkedVehicles.cpp"


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--report", required=True)
	parser.add_argument("--symbol", required=True)
	parser.add_argument("--after", default="kTruckFlatbedSupportHull", help="existing table the new one follows")
	parser.add_argument("--case", type=int, required=True, help="iRolloverSupportHull value that selects the table")
	parser.add_argument("--check", action="store_true")
	args = parser.parse_args()
	hull = json.loads(Path(args.report).read_text(encoding="utf-8"))["support_hull"]
	rows = "\n".join("\t\t{ %.3ff, %.3ff, %.3ff }," % tuple(point) for point in hull)
	table = "\tstatic const DrivingDynamics::SupportPoint %s[] = {\n%s\n\t};\n" % (args.symbol, rows.rstrip(","))
	cpp = CPP.read_text(encoding="utf-8")
	pattern = re.compile(r"\tstatic const DrivingDynamics::SupportPoint %s\[\] = \{.*?\n\t\};\n" % args.symbol, re.S)
	if pattern.search(cpp):
		updated = pattern.sub(lambda _: table, cpp)
	else:
		anchor = re.compile(r"(\tstatic const DrivingDynamics::SupportPoint %s\[\] = \{.*?\n\t\};\n)" % args.after, re.S)
		match = anchor.search(cpp)
		assert match, args.after
		updated = cpp[:match.end()] + table + cpp[match.end():]
	case = "\t\t\tcase %d:\n\t\t\t\tsupportHull = %s;\n\t\t\t\tsupportHullCount = sizeof(%s) / sizeof(%s[0]);\n\t\t\t\tbreak;\n" % (
		args.case, args.symbol, args.symbol, args.symbol)
	if ("case %d:" % args.case) not in updated:
		marker = "\t\t\tdefault:\n\t\t\t\treturn false;\n"
		assert updated.count(marker) == 1, "support hull switch default not found"
		updated = updated.replace(marker, case + marker)
	if args.check:
		if updated != cpp:
			raise SystemExit("ParkedVehicles.cpp support hull is stale for " + args.symbol)
		print(args.symbol, "up to date")
		return
	CPP.write_text(updated, encoding="utf-8", newline="\n")
	print("%s: %d points, case %d" % (args.symbol, len(hull), args.case))


if __name__ == "__main__":
	main()
