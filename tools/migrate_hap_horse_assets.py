import shutil
from pathlib import Path

from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
SOURCE = Path("/mnt/d/Modding/VNV/mods/Test Water Towers")
MOD = ROOT / "mod"
DEPLOY = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables")
FOLDERS = ("meshes/Drivables/HAP_Horse", "textures/drivables/hap_horse")
SKIP_SUFFIXES = (".log", ".json")
OLD_KEY = b"Sound: TestHAPHorseFootstep"
NEW_KEY = b"Sound: DrvHorseFootstep"


def retag(path):
	with path.open("rb") as stream:
		raw = stream.read()
	if OLD_KEY not in raw:
		return False
	data = NifFormat.Data()
	data.read(open(path, "rb"))
	hits = 0
	for block in data.blocks:
		if not isinstance(block, NifFormat.NiTextKeyExtraData):
			continue
		for key in block.text_keys:
			if key.value == OLD_KEY:
				key.value = NEW_KEY
				hits += 1
	if not hits:
		raise SystemExit(f"{path}: key text present but no NiTextKeyExtraData match")
	with path.open("wb") as stream:
		data.write(stream)
	return True


def main():
	copied = retagged = 0
	for folder in FOLDERS:
		for source in sorted((SOURCE / folder).rglob("*")):
			if not source.is_file() or source.suffix.lower() in SKIP_SUFFIXES:
				continue
			relative = source.relative_to(SOURCE)
			target = MOD / relative
			target.parent.mkdir(parents=True, exist_ok=True)
			shutil.copy2(source, target)
			copied += 1
			if target.suffix.lower() in (".kf", ".nif") and retag(target):
				retagged += 1
			deployed = DEPLOY / relative
			deployed.parent.mkdir(parents=True, exist_ok=True)
			shutil.copy2(target, deployed)
	print(f"copied {copied} files, retagged {retagged}")


if __name__ == "__main__":
	main()
