#!/usr/bin/env python3
import argparse
import struct
from pathlib import Path


def subrecords(record):
	size = struct.unpack_from("<I", record, 4)[0]
	body = record[24:24 + size]
	result = []
	offset = 0
	while offset < len(body):
		name = body[offset:offset + 4]
		length = struct.unpack_from("<H", body, offset + 4)[0]
		result.append((name, body[offset + 6:offset + 6 + length]))
		offset += 6 + length
	assert offset == len(body)
	return result


def record(data, signature, form_id):
	needle = struct.pack("<I", form_id)
	position = 0
	while True:
		position = data.find(needle, position)
		assert position >= 0, f"{signature.decode()} {form_id:08X} missing"
		start = position - 12
		if start >= 0 and data[start:start + 4] == signature:
			size = struct.unpack_from("<I", data, start + 4)[0]
			return data[start:start + 24 + size]
		position += 1


def one(subs, name):
	values = [value for key, value in subs if key == name]
	assert len(values) == 1, f"{name.decode()} count is {len(values)}"
	return values[0]


def validate_esp(path):
	data = path.read_bytes()
	for form_id, editor_id, texture in (
		(0x01000B20, b"DrvTyreSkidTXST\0", b"drivables\\effects\\tyre_skid_d.dds\0"),
		(0x01000B4F, b"DrvTyreChurnTXST\0", b"drivables\\effects\\tyre_churn_d.dds\0"),
	):
		txst = subrecords(record(data, b"TXST", form_id))
		assert one(txst, b"EDID") == editor_id
		assert one(txst, b"OBND") == b"\0" * 12
		assert one(txst, b"TX00") == texture
		assert one(txst, b"TX01") == b"decals\\decalflatnormal.dds\0"
		values = struct.unpack("<7fBB2x4B", one(txst, b"DODT"))
		assert values[:7] == (9.0, 24.0, 60.0, 900.0, 48.0, 0.0, 0.0)
		assert values[7:] == (0, 6, 255, 255, 255, 255)
		assert one(txst, b"DNAM") == b"\1\0"


def validate_dds(path):
	data = path.read_bytes()
	assert len(data) == 349680
	assert data[:4] == b"DDS "
	assert struct.unpack_from("<I", data, 4)[0] == 124
	assert struct.unpack_from("<I", data, 12)[0] == 512
	assert struct.unpack_from("<I", data, 16)[0] == 512
	assert struct.unpack_from("<I", data, 28)[0] == 10
	assert struct.unpack_from("<I", data, 76)[0] == 32
	assert data[84:88] == b"DXT5"


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--esp", default="dist/New Vegas Drivables.esm")
	parser.add_argument("--dds", default="mod/textures/drivables/effects/tyre_skid_d.dds")
	parser.add_argument("--churn-dds",
		default="mod/textures/drivables/effects/tyre_churn_d.dds")
	args = parser.parse_args()
	validate_esp(Path(args.esp))
	validate_dds(Path(args.dds))
	validate_dds(Path(args.churn_dds))
	print("skid mark assets passed")


if __name__ == "__main__":
	main()
