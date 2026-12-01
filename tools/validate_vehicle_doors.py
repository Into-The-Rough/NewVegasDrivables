#!/usr/bin/env python3
"""validate the authored front doors on the supported road fleet."""

import argparse

from author_vehicle_doors import SPECS, validate


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("vehicles", nargs="*", choices=tuple(SPECS))
	args = parser.parse_args()
	for vehicle in args.vehicles or SPECS:
		validate(vehicle)


if __name__ == "__main__":
	main()
