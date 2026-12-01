import argparse
import math
from pathlib import Path

from pyffi.formats.nif import NifFormat

#j3x drivable motorcycle sit pose, authored directly on the vanilla fnv rig.
#strips non-vanilla bones, renames the sequence so blender binds it as a
#named action, and normalises timing so the importer sees a plain 2s loop.
DROP = {b"breast.L", b"breast.R"}
TEMPLATE = b"J3xSitTemplate"
DURATION = 2.0


def load_nif(path):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.inspect(stream)
		stream.seek(0)
		data.read(stream)
	return data


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--source", required=True)
	parser.add_argument("--output", required=True)
	args = parser.parse_args()

	data = load_nif(args.source)
	sequences = [root for root in data.roots
		if isinstance(root, NifFormat.NiControllerSequence)]
	if len(sequences) != 1:
		raise RuntimeError("source must contain one NiControllerSequence")
	sequence = sequences[0]

	kept = [link for link in sequence.controlled_blocks
		if link.get_node_name() not in DROP]
	if len(kept) != sequence.num_controlled_blocks - len(DROP):
		raise RuntimeError(
			f"expected to drop {len(DROP)} controls, kept {len(kept)} of {sequence.num_controlled_blocks}")
	sequence.num_controlled_blocks = len(kept)
	sequence.controlled_blocks.update_size()
	for slot, link in zip(sequence.controlled_blocks, kept):
		for attr in ("interpolator", "controller", "priority", "string_palette",
			"node_name_offset", "controller_type_offset"):
			if hasattr(slot, attr) and hasattr(link, attr):
				setattr(slot, attr, getattr(link, attr))
		slot.node_name = link.node_name
		slot.controller_type = link.controller_type

	sequence.name = TEMPLATE
	sequence.start_time = 0.0
	sequence.stop_time = DURATION
	sequence.cycle_type = NifFormat.CycleType.CYCLELOOP
	tk = sequence.text_keys
	if tk:
		tk.num_text_keys = 2
		tk.text_keys.update_size()
		tk.text_keys[0].time = 0.0
		tk.text_keys[0].value = b"start"
		tk.text_keys[1].time = DURATION
		tk.text_keys[1].value = b"end"

	for link in sequence.controlled_blocks:
		interp = link.interpolator
		if not isinstance(interp, NifFormat.NiTransformInterpolator):
			raise RuntimeError(f"unexpected interpolator for {link.get_node_name()!r}")
		transform = interp.data
		if not transform:
			continue
		for axis in (transform.xyz_rotations or []):
			for key in axis.keys:
				if not math.isfinite(key.value):
					raise RuntimeError(f"bad euler key on {link.get_node_name()!r}")
			if axis.num_keys:
				axis.keys[0].time = 0.0
		if transform.translations.num_keys:
			transform.translations.num_keys = 1
			transform.translations.keys.update_size()
			transform.translations.keys[0].time = 0.0

	out = Path(args.output)
	out.parent.mkdir(parents=True, exist_ok=True)
	with open(out, "wb") as stream:
		data.write(stream)
	print(f"wrote {out} with {sequence.num_controlled_blocks} controls")


if __name__ == "__main__":
	main()
