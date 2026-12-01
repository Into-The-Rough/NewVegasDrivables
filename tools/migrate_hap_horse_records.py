import shutil
import struct
import sys
from pathlib import Path

sys.path.insert(0, "/mnt/d/plugins/esp-mcp-server")
from espfmt.parser import PluginFile, Subrecord

ROOT = Path(__file__).resolve().parents[1]
SOURCE = Path("/mnt/d/Modding/VNV/mods/Test Water Towers/TestHAPHorse.esp")
DIST = ROOT / "dist/New Vegas Drivables.esm"
DEPLOY = Path("/mnt/d/Modding/VNV/mods/New Vegas Drivables/New Vegas Drivables.esm")
OLD_PREFIX = "TestHAPHorse"
NEW_PREFIX = "DrvHorse"


def rename(text):
	return text.replace(OLD_PREFIX, NEW_PREFIX)


def main():
	src = PluginFile(str(SOURCE))
	dst = PluginFile(str(DIST))
	for edid in src.edid_index:
		if rename(edid) in dst.edid_index:
			raise SystemExit(f"{rename(edid)} already exists in {DIST.name}")
	order = sorted(src.records)
	mapping = {}
	for fid in order:
		info = src.records[fid]
		mapping[fid] = dst.create_record(info.type, None, info.flags)
	for fid in order:
		info, subs = src.read_record(fid)
		copied = []
		for sr in subs:
			data = bytes(sr.data)
			if sr.type == "EDID":
				data = rename(data.rstrip(b"\0").decode("ascii")).encode("ascii") + b"\0"
			elif sr.type == "SCTX":
				data = rename(data.decode("ascii")).encode("ascii")
			elif len(data) == 4:
				value = struct.unpack("<I", data)[0]
				if value in mapping:
					data = struct.pack("<I", mapping[value])
			copied.append(Subrecord(sr.type, data))
		dst.modify_subrecords(mapping[fid], copied)
		print(f"{info.type} {fid:08X} {info.edid} -> {mapping[fid]:08X} {rename(info.edid)}")
	dst.save()
	shutil.copy2(DIST, DEPLOY)
	print("ini form ids:")
	for fid in order:
		if src.records[fid].type == "CREA":
			print(f"  {src.records[fid].edid}: {fid & 0xFFFFFF:06X} -> {mapping[fid] & 0xFFFFFF:06X}")


if __name__ == "__main__":
	main()
