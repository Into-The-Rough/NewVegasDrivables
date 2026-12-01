import argparse
import hashlib
import json
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_CREATURE_ROOT = ROOT / "assets/work/hap-horse-spike/creature"
BASE_DIFFUSE = "textures\\drivables\\hap_horse\\horse_body_d.dds"
COATS = ("black", "gray", "gray2", "palomino", "white")


def parse_args():
	values = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
	parser = argparse.ArgumentParser()
	parser.add_argument("--input", type=Path,
		default=DEFAULT_CREATURE_ROOT / "horse.nif")
	parser.add_argument("--output-root", type=Path, default=DEFAULT_CREATURE_ROOT)
	parser.add_argument("--report", type=Path,
		default=DEFAULT_CREATURE_ROOT / "coat_nif_report.json")
	return parser.parse_args(values)


def sha256(path):
	digest = hashlib.sha256()
	with Path(path).open("rb") as stream:
		for chunk in iter(lambda: stream.read(1024 * 1024), b""):
			digest.update(chunk)
	return digest.hexdigest()


def read_nif(path):
	import nifgen.formats.nif as NifFormat
	with path.open("rb") as stream:
		return NifFormat.NifFile.from_stream(stream)


def texture_paths(data):
	from nifgen.formats.nif import classes as NifClasses
	return [
		str(texture)
		for root in data.roots
		for block in root.tree(unique=True)
		if isinstance(block, NifClasses.BSShaderTextureSet)
		for texture in block.textures
		if texture
	]


def main():
	from nifgen.formats.nif import classes as NifClasses
	args = parse_args()
	input_path = args.input.resolve()
	output_root = args.output_root.resolve()
	output_root.mkdir(parents=True, exist_ok=True)
	if not input_path.is_file():
		raise FileNotFoundError(input_path)
	base_paths = texture_paths(read_nif(input_path))
	if sum(path.lower() == BASE_DIFFUSE.lower() for path in base_paths) != 1:
		raise RuntimeError("base creature NIF does not have one canonical body diffuse")
	entries = []
	for slug in COATS:
		data = read_nif(input_path)
		replacement = (
			f"textures\\drivables\\hap_horse\\horse_body_{slug}_d.dds"
		)
		patched = 0
		for root in data.roots:
			for block in root.tree(unique=True):
				if not isinstance(block, NifClasses.BSShaderTextureSet):
					continue
				if block.textures and str(block.textures[0]).lower() == BASE_DIFFUSE.lower():
					block.textures[0] = replacement
					patched += 1
		if patched != 1:
			raise RuntimeError(f"{slug}: patched {patched} body texture sets")
		data.validate()
		output = output_root / f"horse_{slug}.nif"
		with output.open("wb") as stream:
			data.write(stream)
		paths = texture_paths(read_nif(output))
		lower_paths = [path.lower() for path in paths]
		if len(paths) != len(base_paths) or replacement.lower() not in lower_paths \
				or BASE_DIFFUSE.lower() in lower_paths:
			raise RuntimeError(f"{slug}: generated NIF texture contract failed")
		expected = sorted(
			replacement.lower() if path.lower() == BASE_DIFFUSE.lower()
			else path.lower() for path in base_paths)
		if sorted(lower_paths) != expected:
			raise RuntimeError(f"{slug}: generated NIF changed unrelated textures")
		entries.append({
			"slug": slug,
			"output": str(output),
			"sha256": sha256(output),
			"body_diffuse": replacement,
			"textures": sorted(paths),
		})
	report = {
		"schema": "drivables-hap-horse-coat-nifs-v1",
		"passed": True,
		"input": str(input_path),
		"input_sha256": sha256(input_path),
		"entries": entries,
	}
	args.report.parent.mkdir(parents=True, exist_ok=True)
	with args.report.open("w", encoding="utf-8", newline="\n") as stream:
		stream.write(json.dumps(report, indent=2))
	print(json.dumps(report, indent=2))


if __name__ == "__main__":
	main()
