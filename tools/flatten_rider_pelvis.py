import shutil
from pathlib import Path

from pyffi.formats.nif import NifFormat

ROOT = Path(__file__).resolve().parents[1]
PACK = ROOT / "mod/meshes/characters/_male/idleanims/drivables/horse_pack"
DEPLOY = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/meshes/characters/_male/idleanims/drivables/horse_pack")
#seated clips keep their hips on the saddle: loops sit at their own mean height,
#one-shots at the height they start from. mount, dismount, hits and deaths keep
#their authored hip motion
LOOPS = ("Idle", "Walk", "WalkBack", "WalkLeft", "WalkRight", "Trot", "TrotLeft", "TrotRight",
	"Canter", "CanterLeft", "CanterRight", "Gallop", "GallopLeft", "GallopRight",
	"Sprint", "SprintLeft", "SprintRight", "TurnLeft", "TurnRight")
ONE_SHOTS = ("JumpForward", "JumpCanter", "JumpGallop", "JumpSprint")


def flatten(path, use_mean):
	data = NifFormat.Data()
	with path.open("rb") as stream:
		data.read(stream)
	sequence = next(b for b in data.roots if isinstance(b, NifFormat.NiControllerSequence))
	blocks = {cb.node_name: cb for cb in sequence.controlled_blocks}
	keys = blocks[b"Bip01 Pelvis"].interpolator.data.translations.keys
	#pelvis and spine are siblings under NonAccum, the torso hangs off spine, so
	#both take the same per-frame shift or the body parts at the waist
	spine = blocks[b"Bip01 Spine"].interpolator.data.translations.keys
	if len(spine) != len(keys):
		raise SystemExit(f"{path.name}: spine has {len(spine)} keys, pelvis {len(keys)}")
	zs = [k.value.z for k in keys]
	level = sum(zs) / len(zs) if use_mean else zs[0]
	before = max(zs) - min(zs)
	if before < 0.01:
		return before, level, False
	for key, spineKey in zip(keys, spine):
		spineKey.value.z += level - key.value.z
		key.value.z = level
	with path.open("wb") as stream:
		data.write(stream)
	return before, level, True


def main():
	for name, use_mean in [(n, True) for n in LOOPS] + [(n, False) for n in ONE_SHOTS]:
		file = f"SpecialIdle_DrvHorse_Rider_{name}.kf"
		before, level, changed = flatten(PACK / file, use_mean)
		print(f"{name}: hip swing {before:.1f} -> level {level:.1f}{'' if changed else ' (already flat)'}")
		if changed:
			shutil.copy2(PACK / file, DEPLOY / file)


if __name__ == "__main__":
	main()
