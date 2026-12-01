"""Retype a NIF root block from NiNode to BSFadeNode.

FindReferenceFor3D (0x56F930) walks the picked node's parent chain calling the
IsFadeNode virtual, which only BSFadeNode answers, so a NiNode-rooted model can
never be mapped back to its TESObjectREFR: no console selection, no activation.
BSFadeNode serialises exactly like NiNode, so only the header block-type entry
changes and the block data is copied through untouched.
"""

import struct
import sys
from pathlib import Path


def read_header(raw):
	offset = raw.index(b"\n") + 1
	version, = struct.unpack_from("<I", raw, offset)
	offset += 5  # version + endian byte
	offset += 4  # user version
	block_count, = struct.unpack_from("<I", raw, offset)
	offset += 8  # block count + bs version
	for _ in range(3):  # author, process script, export script
		offset += 1 + raw[offset]
	type_count, = struct.unpack_from("<H", raw, offset)
	offset += 2
	types_start = offset
	types = []
	for _ in range(type_count):
		length, = struct.unpack_from("<I", raw, offset)
		offset += 4
		types.append(raw[offset:offset + length].decode("cp1252"))
		offset += length
	index_start = offset
	index = list(struct.unpack_from(f"<{block_count}H", raw, offset))
	return version, types, types_start, index, index_start


def pack_types(types):
	out = bytearray(struct.pack("<H", len(types)))
	for name in types:
		encoded = name.encode("cp1252")
		out += struct.pack("<I", len(encoded)) + encoded
	return bytes(out)


def retype_root(path):
	raw = Path(path).read_bytes()
	version, types, types_start, index, index_start = read_header(raw)
	if version != 0x14020007:
		raise RuntimeError(f"{path}: unexpected nif version {version:#x}")

	root_type = index[0]
	if types[root_type] == "BSFadeNode":
		return False
	if types[root_type] != "NiNode":
		raise RuntimeError(f"{path}: root is {types[root_type]}, not NiNode")

	if index.count(root_type) == 1:
		types[root_type] = "BSFadeNode"
	else:
		types.append("BSFadeNode")
		index[0] = len(types) - 1

	header_start = types_start - 2
	patched = (
		raw[:header_start]
		+ pack_types(types)
		+ struct.pack(f"<{len(index)}H", *index)
		+ raw[index_start + 2 * len(index):]
	)
	Path(path).write_bytes(patched)
	return True


if __name__ == "__main__":
	for target in sys.argv[1:]:
		print(f"{target}: {'retyped' if retype_root(target) else 'already BSFadeNode'}")
