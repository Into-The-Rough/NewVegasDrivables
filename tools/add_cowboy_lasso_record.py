#!/usr/bin/env python3
"""Add the equippable Cowboy Lasso WEAP record and hitching-rail world pickups to New Vegas Drivables.esm."""
import argparse
import json
import math
import struct
from pathlib import Path

from add_encounter_records import esm_records, group, record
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
WEAPON_ID = 0x01000E50
WEAPON_EDID = 'DrvCowboyLasso'
WEAPON_NAME = 'Cowboy Lasso'
DONOR_WEAP = 0x00004326  #WeapKnifeCombat (kWeapType_OneHandMelee)
WASTELAND_PERSISTENT = 0x846EA

#coiled lasso pickups placed beside major Mojave hitching rails
PICKUPS = (
	(0x01000E52, 'Goodsprings', (-68462.0, 3812.0, 8362.0, 15.0)),
	(0x01000E53, 'Novac', (20162.0, -33185.0, 6932.0, 40.0)),
	(0x01000E54, 'TradingPost188', (31824.0, 32312.0, 5479.0, 110.0)),
	(0x01000E55, 'MojaveOutpost', (-84595.0, -101148.0, 11018.0, 200.0)),
)


def make_weapon_record():
	donor = esm_records({('WEAP', DONOR_WEAP)})[('WEAP', DONOR_WEAP)]
	drop_types = {'MODT', 'MICO', 'EITM', 'REPL', 'WNAM'}
	subrecords = []
	for kind, payload in donor:
		if kind in drop_types:
			continue
		if kind == 'EDID':
			payload = (WEAPON_EDID + '\0').encode('ascii')
		elif kind == 'FULL':
			payload = (WEAPON_NAME + '\0').encode('ascii')
		elif kind == 'OBND':
			payload = struct.pack('<6h', -12, -12, -5, 12, 12, 5)
		elif kind == 'MODL':
			payload = b'drivables\\clutter\\cowboy_lasso.nif\0'
		elif kind == 'ICON':
			payload = b'drivables\\interface\\icons\\cowboy_lasso.dds\0'
		elif kind == 'DATA':
			assert len(payload) == 15
			#value=35, health=400, weight=2.0, damage=1, clip=0
			payload = struct.pack('<iifhB', 35, 400, 2.0, 1, 0)
		elif kind == 'DNAM':
			assert len(payload) == 204
			buf = bytearray(payload)
			#kWeapType_OneHandMelee (1), playable (clear non-playable bit 0x80)
			struct.pack_into('<I', buf, 0, 1)
			buf[12] &= ~0x80
			payload = bytes(buf)
		if kind in ('EDID', 'FULL', 'MODL', 'ICON'):
			subrecords.append({'type': kind, 'text': payload.decode('ascii')})
		else:
			subrecords.append({'type': kind, 'hex': payload.hex()})
	return record('WEAP', WEAPON_ID, WEAPON_EDID, subrecords)


def make_pickup_records():
	out = []
	for fid, key, (x, y, z, yaw) in PICKUPS:
		name = f'{WEAPON_EDID}{key}REF'
		out.append({
			'signature': 'REFR',
			'form_id': f'{fid:08X}',
			'editor_id': name,
			'flags': '00000400',
			'revision': '00000000',
			'version': 15,
			'unknown': 0,
			'subrecords': [
				{'type': 'EDID', 'text': name + '\0'},
				{'type': 'NAME', 'hex': struct.pack('<I', WEAPON_ID).hex()},
				{'type': 'DATA', 'hex': struct.pack('<6f', x, y, z, 0.0, 0.0, math.radians(yaw)).hex()},
			],
		})
	return out


def author(manifest):
	existing = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
	weap = make_weapon_record()
	if WEAPON_ID in existing and existing[WEAPON_ID].get('editor_id') != WEAPON_EDID:
		raise ValueError(f"{WEAPON_ID:08X} belongs to {existing[WEAPON_ID].get('editor_id')}")
	weapons = group(manifest, 'WEAP')['records']
	weapons[:] = [r for r in weapons if int(r['form_id'], 16) != WEAPON_ID]
	weapons.append(weap)
	weapons.sort(key=lambda r: int(r['form_id'], 16))

	persistent = existing[WASTELAND_PERSISTENT]['children'][0]['groups'][0]['records']
	for ref in make_pickup_records():
		fid = int(ref['form_id'], 16)
		if fid in existing and existing[fid].get('editor_id') != ref['editor_id']:
			raise ValueError(f"{fid:08X} belongs to {existing[fid].get('editor_id')}")
		if fid in existing:
			persistent[persistent.index(existing[fid])] = ref
		else:
			persistent.append(ref)
	update_metadata(manifest)


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('--check', action='store_true')
	args = parser.parse_args()
	original = MANIFEST.read_bytes()
	manifest = json.loads(original)
	before = {r['form_id']: build_record(r) for r in manifest_records(manifest)}
	managed = {f'{WEAPON_ID:08X}'} | {f'{fid:08X}' for fid, _, _ in PICKUPS}
	author(manifest)
	for r in manifest_records(manifest):
		if r['form_id'] not in managed and r['form_id'] in before:
			assert build_record(r) == before[r['form_id']], r['form_id']
	if args.check:
		#only the lasso's own records, other tools append to the same manifest and ESM
		committed = json.loads(original)
		placed = {r['form_id'] for r in group(committed, 'WEAP')['records'] if r['form_id'] == f'{WEAPON_ID:08X}'}
		persistent = {int(r['form_id'], 16): r for r in manifest_records(committed)}[WASTELAND_PERSISTENT]
		placed |= {r['form_id'] for r in persistent['children'][0]['groups'][0]['records']}
		authored = {r['form_id']: build_record(r) for r in manifest_records(manifest) if r['form_id'] in managed}
		dist = DEFAULT_DIST.read_bytes()
		for fid in sorted(managed):
			if fid not in placed or before.get(fid) != authored[fid] or authored[fid] not in dist:
				raise SystemExit(f'cowboy lasso record {fid} or dist ESM need rebuilding')
		print('cowboy lasso records and dist ESM match')
		return
	encoded = (json.dumps(manifest, indent='\t') + '\n').encode('utf-8')
	binary = build_esp(manifest)
	write_atomic(MANIFEST, encoded)
	write_atomic(DEFAULT_DIST, binary)
	print(f'authored WEAP {WEAPON_ID:08X} {WEAPON_EDID} + {len(PICKUPS)} hitching-rail pickups; {manifest["record_count"]} records')


if __name__ == '__main__':
	main()
