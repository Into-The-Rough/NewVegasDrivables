"""Extract the alien craft donors from the vanilla FNV archives, hash-pinned.

usage: python3 tools/extract_alien_craft.py [--data <Fallout New Vegas\\Data>]

writes assets/work/alien_craft/source/. the level saucer is the Wild Wasteland
encounter static AlienShipCrashed 00174366, the nose-down crash-site copy of the
same topology is the wreck donor. the tractor beam wears Mothership Zeta's beam-up
column material and the dome wears the clear pane of Zeta's specimen case glass.
"""
import argparse
import hashlib
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from bsa_archive import BSAReader

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "assets/work/alien_craft/source"
DEFAULT_DATA = Path("/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data")

FILES = (
	("Fallout - Meshes.bsa", "meshes\\dlc05\\vehicles\\dlc05ufocrash.nif", "DLC05UFOCrash.nif",
		"375f7a525f03ba0faf48a318b1bf4aeeb97f9b500d83c84feca3c1a5a6f7b432"),
	("Fallout - Meshes.bsa", "meshes\\vehicles\\ufocrash.nif", "UFOCrash.nif",
		"05287dd68ca8880c9c1cd90274b72fb9d61692b3b8c12c5fb1b74899ab7bc7a3"),
	("Fallout - Textures.bsa", "textures\\dlc05\\vehicles\\dlc05ufocrasha.dds", "DLC05UFOcrashA.dds",
		"b492c77c6182f063f968c93ee26341cc92c1a57150bdc38c20d117d288a61991"),
	("Fallout - Textures2.bsa", "textures\\vehicles\\ufocrasha_n.dds", "UFOcrashA_n.dds", None),
	("Fallout - Textures2.bsa", "textures\\vehicles\\ufocrasha_m.dds", "UFOcrashA_m.dds", None),
	("Fallout - Textures.bsa", "textures\\dlc05\\vehicles\\dlc05ufocrashb.dds", "DLC05UFOcrashB.dds", None),
	("Fallout - Textures2.bsa", "textures\\vehicles\\ufocrashb_n.dds", "UFOcrashB_n.dds", None),
	("Fallout - Meshes.bsa", "meshes\\dlc05\\effects\\dlc05fxbeammeup.nif", "DLC05FXBeamMeUp.nif",
		"b237360cc38b8b1d8d3e3f135218ee0a44fde8979cb1cbd0b70d9bfe6128afcd"),
	("Fallout - Meshes.bsa", "meshes\\dlc05\\dungeons\\mz\\misc\\dlc05glassbuttercupmachineglass.nif",
		"DLC05GlassButterCupMachineGlass.nif", "43f8fc6c30713a9c068ec51509aec866c624ca9f302957df251a4aa6c09c5f60"),
)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument("--data", type=Path, default=DEFAULT_DATA)
	args = parser.parse_args()
	OUT.mkdir(parents=True, exist_ok=True)
	readers = {}
	for archive, path, name, expected in FILES:
		reader = readers.get(archive) or readers.setdefault(archive, BSAReader(str(args.data / archive)))
		blob = reader.extract(path)
		if blob is None:
			raise SystemExit(f"{archive}: {path} missing")
		digest = hashlib.sha256(blob).hexdigest()
		if expected and digest != expected:
			raise SystemExit(f"{path}: unexpected source {digest}")
		(OUT / name).write_bytes(blob)
		print(f"{name}: {len(blob)} bytes {digest}")


if __name__ == "__main__":
	main()
