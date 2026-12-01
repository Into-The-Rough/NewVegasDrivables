import struct
from pathlib import Path

from add_hopper_records import (build_record, find_record, header_fields,
	record_count, rewrite_record, subrecords)


IDLES = (
	(0x01000C12, "DrvDogPassengerIdle",
		r"Creatures\Dog\IdleAnims\Drivables\SpecialIdle_DrvDogPassenger.kf"),
	(0x01000C13, "DrvChariotPassengerIdle",
		r"Characters\_male\IdleAnims\Drivables\SpecialIdle_DrvChariotPassenger.kf"),
)


def main():
	root = Path(__file__).resolve().parents[1]
	path = root / "dist/New Vegas Drivables.esm"
	data = path.read_bytes()
	for form_id, editor_id, model in IDLES:
		try:
			existing = find_record(data, b"IDLE", form_id)
		except ValueError as error:
			if "is missing" not in str(error):
				raise
		else:
			if dict(subrecords(existing)).get(b"EDID") != editor_id.encode() + b"\0":
				raise RuntimeError(f"{form_id:08X} belongs to another record")
		record = build_record(b"IDLE", form_id, (
			(b"EDID", editor_id.encode() + b"\0"),
			(b"MODL", model.encode() + b"\0"),
			(b"ANAM", b"\0" * 8),
			(b"DATA", struct.pack("<BBBBHBB", 0x47, 0, 0, 0, 0, 1, 0)),
		))
		data, inserted = rewrite_record(data, b"IDLE", form_id, record)
		print(f"{'added' if inserted else 'updated'} {editor_id} {form_id:08X}")
	result = bytearray(data)
	count_offset, next_offset = header_fields(result)
	struct.pack_into("<I", result, count_offset, record_count(result))
	next_id = struct.unpack_from("<I", result, next_offset)[0]
	struct.pack_into("<I", result, next_offset, max(next_id, 0xC14))
	path.write_bytes(result)


if __name__ == "__main__":
	main()
