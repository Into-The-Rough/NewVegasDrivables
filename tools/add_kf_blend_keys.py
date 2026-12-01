#!/usr/bin/env python3
"""put BlendIn/BlendOut text keys on KF clips in place, frames at 30 fps"""
import sys
from pyffi.formats.nif import NifFormat


def add_blend_keys(path, frames):
	data = NifFormat.Data()
	with open(path, "rb") as stream:
		data.read(stream)
	sequence = data.roots[0]
	keys = [(key.time, key.value) for key in sequence.text_keys.text_keys]
	keys = [key for key in keys
		if not key[1].startswith((b"BlendIn:", b"BlendOut:"))]
	keys = [keys[0], (0.0, b"BlendIn: %d" % frames),
		(0.0, b"BlendOut: %d" % frames), *keys[1:]]
	sequence.text_keys.num_text_keys = len(keys)
	sequence.text_keys.text_keys.update_size()
	for key, (time, value) in zip(sequence.text_keys.text_keys, keys):
		key.time = time
		key.value = value
	with open(path, "wb") as stream:
		data.write(stream)
	return len(keys)


def main():
	frames = int(sys.argv[1])
	for path in sys.argv[2:]:
		count = add_blend_keys(path, frames)
		print(f"{path}: {count} keys")


if __name__ == "__main__":
	main()
