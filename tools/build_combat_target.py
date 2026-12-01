#!/usr/bin/env python3

import argparse
import hashlib
import io
import json
from pathlib import Path
import struct
import time
import zlib

if not hasattr(time, "clock"):
	time.clock = time.perf_counter

from pyffi.formats.nif import NifFormat
from bsa_archive import BSAReader
from add_combat_target_record import (CREA_ID, build_record, header_fields,
	record_count, records, subrecords, top_groups)


ROOT = Path(__file__).resolve().parents[1]
GAME_DATA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')
MODEL = b'Drivables\\CombatTarget\\skeleton.nif\0'
BODY_PART_ID = 0x01000B61
NO_COLLISION = 0x40


def esm_record(path, signature, form_id):
	with path.open('rb') as source:
		head = source.read(24)
		assert head[:4] == b'TES4'
		source.seek(24 + struct.unpack_from('<I', head, 4)[0])
		while group := source.read(24):
			assert group[:4] == b'GRUP'
			size = struct.unpack_from('<I', group, 4)[0]
			if group[8:12] != signature:
				source.seek(size - 24, 1)
				continue
			body = source.read(size - 24)
			offset = 0
			while offset < len(body):
				length, flags, fid = struct.unpack_from('<III', body, offset + 4)
				if fid == form_id:
					payload = body[offset + 24:offset + 24 + length]
					if flags & 0x40000:
						payload = zlib.decompress(payload[4:])
					return subrecords(signature + struct.pack('<IIIIHH', len(payload), 0, fid, 0, 15, 0) + payload)
				offset += 24 + length
	raise ValueError(f'missing {signature!r} {form_id:08X}')


def body_parts(values):
	result = []
	for key, value in values:
		if key == b'EDID': value = b'DrvCombatTargetBodyPartData\0'
		elif key == b'MODL': value = MODEL
		elif key in (b'BPNI', b'NAM4') and value.startswith(b'BASE Meshes\\'):
			value = b'BASE Meshes\\' + MODEL
		elif key == b'NAM1': value = b'\0'
		elif key == b'BPND':
			assert len(value) == 84
			value = bytearray(value)
			value[4] &= ~0x09  #severable and explodable; node identities and damage multipliers stay intact
			value[9:20] = bytes(11)
			value[28:40] = bytes(12)
			value[68:80] = bytes(12)
			value = bytes(value)
		result.append((key, value))
	return result


def rewrite_esp(data, parts, scale):
	result = bytearray(data)
	changes = []
	target_seen = body_seen = False
	for group_offset, group_size, signature in top_groups(data):
		for start, end, _, fid in records(data, group_offset, group_size):
			if fid not in (CREA_ID, BODY_PART_ID): continue
			values = subrecords(data[start:end])
			if fid == BODY_PART_ID:
				assert dict(values)[b'EDID'] == b'DrvCombatTargetBodyPartData\0', 'body-part form id already occupied'
				body_seen = True
				output = build_record(b'BPTD', fid, parts)
			else:
				target_seen = True
				assert dict(values)[b'EDID'] == b'DrvCombatTarget\0'
				updated = []
				for key, value in values:
					if key == b'NIFT': continue
					if key == b'MODL': value = MODEL
					elif key == b'NIFZ': value = b'\0\0'
					elif key == b'BNAM': value = struct.pack('<f', scale)
					elif key == b'PNAM': value = struct.pack('<I', BODY_PART_ID)
					updated.append((key, value))
				output = build_record(b'CREA', fid, updated)
			changes.append((start, end, output, group_offset, group_size))
	assert target_seen, 'combat target missing'
	if not body_seen:
		group_offset, group_size, _ = next(g for g in top_groups(data) if g[2] == b'BPTD')
		changes.append((group_offset + group_size, group_offset + group_size,
			build_record(b'BPTD', BODY_PART_ID, parts), group_offset, group_size))
	for start, end, output, group_offset, group_size in sorted(changes, reverse=True):
		result[start:end] = output
		struct.pack_into('<I', result, group_offset + 4, group_size + len(output) - (end - start))
	count_offset, next_id_offset = header_fields(result)
	struct.pack_into('<I', result, count_offset, record_count(result))
	next_id = struct.unpack_from('<I', result, next_id_offset)[0]
	struct.pack_into('<I', result, next_id_offset, max(next_id, (BODY_PART_ID & 0xFFFFFF) + 1))
	before = record_bytes(data)
	after = record_bytes(result)
	for key, value in before.items():
		if key not in (CREA_ID, BODY_PART_ID): assert after[key] == value, f'unrelated record changed: {key:08X}'
	return bytes(result)


def record_bytes(data):
	return {fid: bytes(data[start:end]) for off, size, _ in top_groups(data)
		for start, end, _, fid in records(data, off, size)}


def read_nif(raw):
	data = NifFormat.Data()
	data.read(io.BytesIO(raw))
	return data


def validate(esp, directory, scale, archive):
	records_by_id = record_bytes(esp)
	values = subrecords(records_by_id[CREA_ID])
	fields = dict(values)
	assert fields[b'MODL'] == MODEL
	assert fields[b'NIFZ'].strip(b'\0') == b'' and b'NIFT' not in fields
	assert abs(struct.unpack('<f', fields[b'BNAM'])[0] - scale) < 0.000001
	assert fields[b'PNAM'] == struct.pack('<I', BODY_PART_ID)
	assert struct.unpack_from('<I', fields[b'ACBS'])[0] & 2
	assert struct.unpack_from('<I', fields[b'DATA'], 4)[0] == 30000 and fields[b'AIDT'][0] == 0
	assert not ({b'INAM', b'VTCK', b'CNTO', b'PKID', b'CSCR', b'LNAM', b'SCRI'} & fields.keys())
	parts = subrecords(records_by_id[BODY_PART_ID])
	for key, value in parts:
		if key == b'NAM1': assert not value.strip(b'\0')
		if key == b'BPND':
			assert not (value[4] & 0x09)
			assert not any(value[9:20] + value[28:40] + value[68:80])
	data = read_nif((directory / 'skeleton.nif').read_bytes())
	blocks = list(data.get_global_iterator())
	assert not any(isinstance(b, NifFormat.NiGeometry) for b in blocks)
	assert not any('Particle' in type(b).__name__ for b in blocks)
	bodies = [b for b in blocks if isinstance(b, NifFormat.bhkRigidBody)]
	assert len(bodies) == 13
	assert all(b.havok_col_filter.flags_and_part_number & NO_COLLISION
		and b.havok_col_filter_copy.flags_and_part_number & NO_COLLISION for b in bodies)
	nodes = {b.name for b in blocks if isinstance(b, NifFormat.NiNode)}
	for key, value in parts:
		if key in (b'BPNN', b'BPNT') and value.strip(b'\0'):
			assert value.rstrip(b'\0') in nodes, f'missing combat node {value!r}'
	assert any(isinstance(b, NifFormat.BSBound) for b in blocks)
	prefix = 'meshes\\creatures\\protectron\\'
	animations = {name[len(prefix):].replace('\\', '/'): archive.extract(name)
		for name in archive.files if name.startswith(prefix) and name.endswith('.kf')}
	assert 'mtidle.kf' in animations
	for name, raw in animations.items(): assert (directory / name).read_bytes() == raw
	assert not [p for p in directory.rglob('*.nif') if p.name != 'skeleton.nif']
	return {'scale': scale, 'bodies': len(bodies), 'nodes': len(nodes), 'drawable_geometry': 0,
		'animations': len(animations), 'body_part_form': f'{BODY_PART_ID:08X}',
		'skeleton_sha256': hashlib.sha256((directory / 'skeleton.nif').read_bytes()).hexdigest()}


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument('--esp', type=Path, default=ROOT / 'dist/New Vegas Drivables.esm')
	parser.add_argument('--data', type=Path, default=GAME_DATA)
	parser.add_argument('--output', type=Path, default=ROOT / 'mod/meshes/drivables/combattarget')
	parser.add_argument('--scale', type=float, default=0.05)
	parser.add_argument('--validate-only', action='store_true')
	args = parser.parse_args()
	assert 0 < args.scale <= 1
	archive = BSAReader(args.data / 'Fallout - Meshes.bsa')
	if not args.validate_only:
		parts = body_parts(esm_record(args.data / 'FalloutNV.esm', b'BPTD', 0x00017F2C))
		output = rewrite_esp(args.esp.read_bytes(), parts, args.scale)
		data = read_nif(archive.extract('meshes\\creatures\\protectron\\skeleton.nif'))
		for block in data.get_global_iterator():
			if isinstance(block, NifFormat.bhkRigidBody):
				block.havok_col_filter.flags_and_part_number |= NO_COLLISION
				block.havok_col_filter_copy.flags_and_part_number |= NO_COLLISION
		args.output.mkdir(parents=True, exist_ok=True)
		with (args.output / 'skeleton.nif').open('wb') as stream: data.write(stream)
		prefix = 'meshes\\creatures\\protectron\\'
		for name in archive.files:
			if not name.startswith(prefix) or not name.endswith('.kf'): continue
			path = args.output / name[len(prefix):].replace('\\', '/')
			path.parent.mkdir(parents=True, exist_ok=True)
			path.write_bytes(archive.extract(name))
		validate(output, args.output, args.scale, archive)
		args.esp.write_bytes(output)
	report = validate(args.esp.read_bytes(), args.output, args.scale, archive)
	print(json.dumps(report, indent=2))


if __name__ == '__main__':
	main()
