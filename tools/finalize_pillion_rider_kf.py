import argparse

from pyffi.formats.nif import NifFormat
from rider_kf import strip_weapon_track

from finalize_motorcycle_rider_kf import copy_rotation, load_nif, write
from own_pillion_root import own_root


SEQUENCE = b"SpecialIdle_DrvPillion"
SOURCE_SEQUENCE = b"SpecialIdle_DrvMotorcycleRider"
ARM_CONTROLS = {
	b"Bip01 L UpperArm", b"Bip01 L Forearm", b"Bip01 L Hand",
	b"Bip01 R UpperArm", b"Bip01 R Forearm", b"Bip01 R Hand",
}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--raw", required=True)
	parser.add_argument("--template", required=True)
	parser.add_argument("--output", required=True)
	args = parser.parse_args()
	raw = load_nif(args.raw)
	template = load_nif(args.template)
	if len(raw.roots) != 1 or not isinstance(
			raw.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("raw pillion must contain one NiControllerSequence")
	if len(template.roots) != 1 or not isinstance(
			template.roots[0], NifFormat.NiControllerSequence):
		raise RuntimeError("pillion template must contain one NiControllerSequence")
	sequence = template.roots[0]
	strip_weapon_track(sequence)
	if sequence.name != SOURCE_SEQUENCE:
		raise RuntimeError(f"unexpected template sequence {sequence.name!r}")
	raw_links = {link.get_node_name(): link for link in raw.roots[0].controlled_blocks}
	links = {link.get_node_name(): link for link in sequence.controlled_blocks}
	if not ARM_CONTROLS <= raw_links.keys() or not ARM_CONTROLS <= links.keys():
		raise RuntimeError("pillion arm controls do not match the motorcycle template")
	for name in ARM_CONTROLS:
		copy_rotation(raw_links[name].interpolator, links[name].interpolator, 2.0)
	sequence.name = SEQUENCE
	own_root(sequence)
	write(template, args.output)
	print(f"wrote {args.output} with {len(sequence.controlled_blocks)} controls")


if __name__ == "__main__":
	main()
