import argparse
import shutil
import tarfile
from pathlib import Path


def extract(package, out_root):
	out_root.mkdir(parents=True, exist_ok=True)
	extracted = []
	with tarfile.open(package, "r:gz") as tar:
		members = {}
		for member in tar.getmembers():
			parts = Path(member.name).parts
			if len(parts) != 2:
				continue
			members.setdefault(parts[0], {})[parts[1]] = member
		for guid, files in sorted(members.items()):
			if "pathname" not in files or "asset" not in files:
				continue
			pathname = tar.extractfile(files["pathname"]).read()
			rel = pathname.decode("utf-8").splitlines()[0].strip()
			if not rel or rel.startswith("/") or ".." in rel:
				raise ValueError(f"unsafe pathname in {guid}: {rel!r}")
			target = out_root / rel
			target.parent.mkdir(parents=True, exist_ok=True)
			with tar.extractfile(files["asset"]) as src, open(target, "wb") as dst:
				shutil.copyfileobj(src, dst)
			extracted.append(rel)
	return extracted


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("package")
	parser.add_argument("--out", required=True)
	args = parser.parse_args()
	extracted = extract(Path(args.package), Path(args.out))
	for rel in extracted:
		print(rel)
	print(f"{len(extracted)} assets extracted")


if __name__ == "__main__":
	main()
