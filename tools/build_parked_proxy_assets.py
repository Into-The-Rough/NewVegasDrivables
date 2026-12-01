#!/usr/bin/env python3

import hashlib
import shutil
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1] / "mod" / "meshes" / "drivables"
PROXIES = (
	("buggy", "buggy"),
	("bicycle", "bicycle"),
	("motorcycle", "motorcycle"),
	("old_rusty_car", "old_rusty_car"),
	("buggy_736", "buggy_736"),
	("patrol_car", "patrol_car"),
	("golf_cart", "golf_cart"),
	("death_car", "death_car"),
	("hoverbike", "hoverbike"),
)


def digest(path):
	return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
	for folder, stem in PROXIES:
		source = ROOT / folder / f"{stem}_physproxy.nif"
		target = ROOT / folder / f"{stem}_parkedproxy.nif"
		if not source.is_file():
			raise SystemExit(f"missing {source}")
		shutil.copyfile(source, target)
		if digest(source) != digest(target):
			raise SystemExit(f"copy verification failed for {target}")
		print(target.relative_to(ROOT.parents[2]))


if __name__ == "__main__":
	main()
