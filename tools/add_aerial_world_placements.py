#!/usr/bin/env python3
"""Place loose DrvWingsuit and DrvHangGliderPack pickups across the Mojave and author vendor LVLI/GLOB forms."""
import argparse
import json
import math
import struct
from pathlib import Path

from add_encounter_records import group, record
from make_esp import (
	DEFAULT_DIST,
	build_esp,
	build_record,
	manifest_records,
	update_metadata,
	write_atomic,
)

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / 'tools/esp_manifest.json'
WASTELAND_PERSISTENT = 0x846EA

HANG_GLIDER_PACK_ID = 0x01000E75
WINGSUIT_ID = 0x01000E77

VENDOR_WINGSUIT_ID = 0x01000E80
VENDOR_WINGSUIT_CHANCE_ID = 0x01000E81
VENDOR_GLIDER_ID = 0x01000E82
VENDOR_GLIDER_CHANCE_ID = 0x01000E83

#non-respawning Mojave world pickups placed at ground-truthed launch ridges and aviation sites
RETIRED_PICKUPS = {'DrvWingsuitJeanSkyDivingREF', 'DrvWingsuitJacobstownREF', 'DrvHangGliderPackMojaveOutpostREF'}
PICKUPS = (
	(0x01000E79, WINGSUIT_ID, 'DrvWingsuitNellisHangarsREF', (35760.0, 146110.0, 4352.0, 145.0)),
	(0x01000E7B, WINGSUIT_ID, 'DrvWingsuitGuardianPeakREF', (96548.5, 71412.1, 6090.0, 60.0)),
	(0x01000E7C, HANG_GLIDER_PACK_ID, 'DrvHangGliderPackBlackMountainREF', (3510.0, 7265.0, 9150.0, 120.0)),
	(0x01000E7E, HANG_GLIDER_PACK_ID, 'DrvHangGliderPackJacobstownREF', (-112053.0, 110469.0, 15776.0, 132.0)),
	(0x01000E7F, HANG_GLIDER_PACK_ID, 'DrvHangGliderPackSnipersNestREF', (50885.0, -89140.0, 3648.0, 300.0)),
)

VENDOR_LISTS = (
	(VENDOR_WINGSUIT_ID, 'DrvVendorWingsuit', VENDOR_WINGSUIT_CHANCE_ID, 'DrvVendorWingsuitChance', WINGSUIT_ID, 0.0),
	(VENDOR_GLIDER_ID, 'DrvVendorHangGliderPack', VENDOR_GLIDER_CHANCE_ID, 'DrvVendorHangGliderPackChance', HANG_GLIDER_PACK_ID, 0.0),
)


def sub(kind, data):
	return {'type': kind, 'hex': data.hex()}


def upsert(manifest, records, new):
	fid = int(new['form_id'], 16)
	old = records.get(fid)
	if old and (old['signature'] != new['signature'] or old.get('editor_id') != new.get('editor_id')):
		raise ValueError(f'occupied form id {fid:08X}: {old.get("editor_id")}')
	target = group(manifest, new['signature'])['records']
	target[:] = [r for r in target if int(r['form_id'], 16) != fid]
	target.append(new)
	target.sort(key=lambda r: int(r['form_id'], 16))
	records[fid] = new


def author(manifest):
	records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
	assert HANG_GLIDER_PACK_ID in records and records[HANG_GLIDER_PACK_ID].get('editor_id') == 'DrvHangGliderPack'
	assert WINGSUIT_ID in records and records[WINGSUIT_ID].get('editor_id') == 'DrvWingsuit'

	for lvli_id, lvli_edid, glob_id, glob_edid, item_id, chance_none in VENDOR_LISTS:
		chance = record('GLOB', glob_id, glob_edid, [
			{'type': 'EDID', 'text': glob_edid + '\0'},
			sub('FNAM', b'f'),
			sub('FLTV', struct.pack('<f', chance_none)),
		])
		lvli = record('LVLI', lvli_id, lvli_edid, [
			{'type': 'EDID', 'text': lvli_edid + '\0'},
			sub('OBND', bytes(12)),
			sub('LVLD', bytes([int(chance_none)])),
			sub('LVLF', bytes([0])),
			sub('LVLG', struct.pack('<I', glob_id)),
			sub('LVLO', struct.pack('<hHIhH', 1, 0, item_id, 1, 0)),
		])
		upsert(manifest, records, chance)
		upsert(manifest, records, lvli)

	persistent = records[WASTELAND_PERSISTENT]['children'][0]['groups'][0]['records']
	persistent[:] = [r for r in persistent if r.get('editor_id') not in RETIRED_PICKUPS]
	for fid, base_id, edid, (x, y, z, yaw_deg) in PICKUPS:
		old = records.get(fid)
		if old and (old['signature'] != 'REFR' or old.get('editor_id') != edid):
			raise ValueError(f'occupied form id {fid:08X}: {old.get("editor_id")}')
		ref = {
			'signature': 'REFR',
			'form_id': f'{fid:08X}',
			'editor_id': edid,
			'flags': '00000400',
			'revision': '00000000',
			'version': 15,
			'unknown': 0,
			'subrecords': [
				{'type': 'EDID', 'text': edid + '\0'},
				sub('NAME', struct.pack('<I', base_id)),
				sub('DATA', struct.pack('<6f', x, y, z, 0.0, 0.0, math.radians(yaw_deg))),
			],
		}
		if fid in records:
			persistent[persistent.index(records[fid])] = ref
		else:
			persistent.append(ref)
		records[fid] = ref

	update_metadata(manifest)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('--check', action='store_true')
	args = parser.parse_args()
	original = MANIFEST.read_bytes()
	manifest = json.loads(original)
	before = {r['form_id']: build_record(r) for r in manifest_records(manifest)}
	managed = (
		{f'{fid:08X}' for fid, _, _, _ in PICKUPS}
		| {f'{lid:08X}' for lid, _, _, _, _, _ in VENDOR_LISTS}
		| {f'{gid:08X}' for _, _, gid, _, _, _ in VENDOR_LISTS}
	)
	author(manifest)
	for r in manifest_records(manifest):
		if r['form_id'] not in managed and r['form_id'] in before:
			assert build_record(r) == before[r['form_id']], r['form_id']
	encoded = (json.dumps(manifest, indent='\t') + '\n').encode('utf-8')
	binary = build_esp(manifest)
	if args.check:
		if original != encoded or DEFAULT_DIST.read_bytes() != binary:
			raise SystemExit('aerial world placement records or dist ESM need rebuilding')
		print('aerial world placement records and dist ESM match')
		return
	write_atomic(MANIFEST, encoded)
	write_atomic(DEFAULT_DIST, binary)
	print(f'authored {len(PICKUPS)} aerial pickups + {len(VENDOR_LISTS)} vendor LVLI/GLOB pairs; {manifest["record_count"]} records')


if __name__ == '__main__':
	main()
