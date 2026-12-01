import argparse
import hashlib
import struct
import zlib
from pathlib import Path


FILES = {
	"meshes\\vehicles\\nv_nhp-patrol-car.nif": (
		"NV_NHP-Patrol-Car.nif",
		"1ce84c0a581ab3384caa9663e2bc98e3f1176a13d60b6f316445d227af86aac5",
	),
	"meshes\\vehicles\\nv_nhp-patrol-caraltc.nif": (
		"NV_NHP-Patrol-CarAltC.nif",
		"2dcf305f4955ea3d5a0b3619d6a73722428660b636f9bcd07d8a00b53a72bd25",
	),
}


def bsa_entries(data):
	magic, version, offset, flags, folder_count, file_count, folder_names_len, file_names_len, _ = struct.unpack_from("<4sIIIIIIII", data, 0)
	if magic != b"BSA\0" or version != 104:
		raise RuntimeError(f"unexpected BSA header {magic} v{version}")
	pos = offset
	folders = []
	for _ in range(folder_count):
		_, count, foff = struct.unpack_from("<QII", data, pos)
		folders.append((count, foff))
		pos += 16
	entries = []
	for count, foff in folders:
		#folder record offsets carry file_names_len added on
		p = foff - file_names_len
		namelen = data[p]
		folder = data[p + 1:p + namelen].decode("cp1252").lower()
		p += 1 + namelen
		for _ in range(count):
			_, size, off = struct.unpack_from("<QII", data, p)
			entries.append([folder, None, size, off])
			p += 16
	names_start = pos + folder_names_len + folder_count + file_count * 16
	names = data[names_start:names_start + file_names_len].split(b"\0")[:file_count]
	for entry, name in zip(entries, names):
		entry[1] = name.decode("cp1252").lower()
	return entries, flags


def extract(data, entries, flags, want):
	default_compressed = bool(flags & 0x4)
	embed_names = bool(flags & 0x100)
	for folder, name, size, off in entries:
		if folder + "\\" + name != want:
			continue
		compressed = default_compressed
		if size & 0x40000000:
			size &= ~0x40000000
			compressed = not default_compressed
		blob = data[off:off + size]
		if embed_names:
			blob = blob[1 + blob[0]:]
		if compressed:
			usize = struct.unpack_from("<I", blob)[0]
			blob = zlib.decompress(blob[4:])
			if len(blob) != usize:
				raise RuntimeError(f"{want}: decompressed {len(blob)} bytes, expected {usize}")
		return blob
	raise RuntimeError(f"{want} not found in BSA")


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument("--bsa", required=True)
	parser.add_argument("--output-dir", required=True)
	args = parser.parse_args()
	data = Path(args.bsa).read_bytes()
	entries, flags = bsa_entries(data)
	out_dir = Path(args.output_dir)
	out_dir.mkdir(parents=True, exist_ok=True)
	for want, (out_name, expected) in FILES.items():
		blob = extract(data, entries, flags, want)
		digest = hashlib.sha256(blob).hexdigest()
		if digest != expected:
			raise RuntimeError(f"{want} source mismatch {len(blob)} bytes {digest}")
		target = out_dir / out_name
		target.write_bytes(blob)
		print(f"wrote {target} ({len(blob)} bytes, {digest})")


if __name__ == "__main__":
	main()
