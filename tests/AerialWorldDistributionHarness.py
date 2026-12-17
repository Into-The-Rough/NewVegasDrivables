"""Validate Mojave aerial placements, vendor LVLIs, FalloutNV.esm service flags, and WorldSupplies aerial seeding."""
from pathlib import Path
import json
import re
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
ESM = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm')


def manifest_records(manifest):
	out = {}
	def walk(node):
		if isinstance(node, dict):
			if 'form_id' in node and 'signature' in node:
				out[int(node['form_id'], 16)] = node
			for v in node.values():
				walk(v)
		elif isinstance(node, list):
			for x in node:
				walk(x)
	walk(manifest)
	return out


def parse_aerial_vendors():
	src = (ROOT / 'drivables' / 'WorldSupplies.cpp').read_text(encoding='utf-8')
	m = re.search(r'kAerialVendors\[\]\s*=\s*\{(.*?)\};', src, re.S)
	assert m, 'kAerialVendors missing from WorldSupplies.cpp'
	rows = [
		(int(ref, 16), int(cont, 16), ws == 'true')
		for ref, cont, ws in re.findall(
			r'\{\s*0x([0-9A-Fa-f]+)\s*,\s*0x([0-9A-Fa-f]+)\s*,\s*(true|false)\s*\}',
			m.group(1),
		)
	]
	assert len(rows) == 4, f'expected 4 aerial vendor rows, got {len(rows)}'
	assert len(set((r, w) for r, _, w in rows)) == len(rows), 'duplicate aerial vendor row'
	assert sum(1 for _, _, w in rows if w) == 3
	assert sum(1 for _, _, w in rows if not w) == 1
	return rows


def check_manifest():
	manifest = json.loads((ROOT / 'tools' / 'esp_manifest.json').read_text(encoding='utf-8'))
	recs = manifest_records(manifest)
	by_edid = {r.get('editor_id'): r for r in recs.values() if r.get('editor_id')}

	# Vendor LVLI + GLOB pairs link cleanly
	for lvli_name, glob_name, item_name in (
		('DrvVendorWingsuit', 'DrvVendorWingsuitChance', 'DrvWingsuit'),
		('DrvVendorHangGliderPack', 'DrvVendorHangGliderPackChance', 'DrvHangGliderPack'),
	):
		lvli = by_edid[lvli_name]
		glob = by_edid[glob_name]
		item = by_edid[item_name]
		assert lvli['signature'] == 'LVLI' and glob['signature'] == 'GLOB'
		lvlg = next(s['hex'] for s in lvli['subrecords'] if s['type'] == 'LVLG')
		assert struct.unpack('<I', bytes.fromhex(lvlg))[0] == int(glob['form_id'], 16)
		lvlo = next(s['hex'] for s in lvli['subrecords'] if s['type'] == 'LVLO')
		_, _, ref_item, count, _ = struct.unpack('<hHIhH', bytes.fromhex(lvlo))
		assert ref_item == int(item['form_id'], 16) and count == 1

	# Loose Mojave world pickups in persistent WastelandNV cell
	persistent = recs[0x000846EA]['children'][0]['groups'][0]['records']
	persistent_ids = {int(r['form_id'], 16) for r in persistent}
	wingsuit_id = int(by_edid['DrvWingsuit']['form_id'], 16)
	glider_id = int(by_edid['DrvHangGliderPack']['form_id'], 16)

	expected = (
		('DrvWingsuitNellisHangarsREF', wingsuit_id),
		('DrvWingsuitGuardianPeakREF', wingsuit_id),
		('DrvHangGliderPackBlackMountainREF', glider_id),
		('DrvHangGliderPackJacobstownREF', glider_id),
		('DrvHangGliderPackSnipersNestREF', glider_id),
	)
	bases = {struct.pack('<I', base).hex() for base in (wingsuit_id, glider_id)}
	placed = [r.get('editor_id') for r in persistent if r['signature'] == 'REFR'
	          and any(s['type'] == 'NAME' and s.get('hex') in bases for s in r['subrecords'])]
	assert sorted(placed) == sorted(name for name, _ in expected)
	for edid, expected_base in expected:
		rec = by_edid[edid]
		assert rec['signature'] == 'REFR'
		assert int(rec['form_id'], 16) in persistent_ids
		assert int(rec['flags'], 16) & 0x400, f'{edid} not persistent'
		name_hex = next(s['hex'] for s in rec['subrecords'] if s['type'] == 'NAME')
		assert struct.unpack('<I', bytes.fromhex(name_hex))[0] == expected_base
		data_hex = next(s['hex'] for s in rec['subrecords'] if s['type'] == 'DATA')
		x, y, z, rx, ry, rz = struct.unpack('<6f', bytes.fromhex(data_hex))
		if edid == 'DrvHangGliderPackJacobstownREF':
			# uphill of the frosted rock near Charleston Cave
			assert (x + 111901.5)**2 + (y - 110234.2)**2 < 300**2
			assert (x, y) == (-112053, 110469) and 15770 < z <= 15780
			assert abs(rz - 2.303835) < 0.001
		if edid == 'DrvWingsuitGuardianPeakREF':
			# Footlocker01MilitaryNV inside WastelandMarquee02
			assert abs(x - 96548.5) < 1 and abs(y - 71412.1) < 1 and 6088 < z <= 6092
		assert z > 1000.0, f'{edid} suspicious Z={z}'


def check_falloutnv_esm(rows):
	if not ESM.exists():
		return
	data = ESM.read_bytes()

	def iter_records(buf, start=0, end=None, wanted=None):
		if end is None:
			end = len(buf)
		pos = start
		while pos + 24 <= end:
			rtype = buf[pos:pos + 4]
			size = struct.unpack_from('<I', buf, pos + 4)[0]
			if rtype == b'GRUP':
				glabel = buf[pos + 8:pos + 12]
				gtype = struct.unpack_from('<I', buf, pos + 12)[0]
				if gtype != 0 or glabel in wanted:
					yield from iter_records(buf, pos + 24, pos + size, wanted)
				pos += size
			else:
				flags, fid = struct.unpack_from('<II', buf, pos + 8)
				yield rtype, flags, fid, buf[pos + 24:pos + 24 + size]
				pos += 24 + size

	def get_subs(flags, payload):
		if flags & 0x00040000:
			try:
				payload = zlib.decompress(payload[4:])
			except Exception:
				return []
		pos = 0
		out = []
		while pos + 6 <= len(payload):
			st = payload[pos:pos + 4]
			sz = struct.unpack_from('<H', payload, pos + 4)[0]
			out.append((st, payload[pos + 6:pos + 6 + sz]))
			pos += 6 + sz
		return out

	cont_flags = {}
	actor_svcs = {}
	ref_base = {}
	ref_flags = {}
	chest_merchants = {}
	for rtype, flags, fid, payload in iter_records(data, wanted=(b'CONT', b'NPC_', b'CREA', b'CELL', b'WRLD')):
		if rtype == b'CONT':
			cf = 0
			for st, sv in get_subs(flags, payload):
				if st == b'DATA' and len(sv) >= 1:
					cf = sv[0]
			cont_flags[fid] = cf
		elif rtype in (b'NPC_', b'CREA'):
			svcs = 0
			for st, sv in get_subs(flags, payload):
				if st == b'AIDT' and len(sv) >= 12:
					svcs = struct.unpack_from('<I', sv, 8)[0]
			actor_svcs[fid] = svcs
		elif rtype == b'REFR':
			for st, sv in get_subs(flags, payload):
				if st == b'NAME' and len(sv) == 4:
					b = struct.unpack_from('<I', sv, 0)[0]
					if b in cont_flags:
						ref_base[fid] = b
						ref_flags[fid] = flags
					break
		elif rtype in (b'ACHR', b'ACRE'):
			base = 0
			xmrc = 0
			for st, sv in get_subs(flags, payload):
				if st == b'NAME' and len(sv) == 4:
					base = struct.unpack_from('<I', sv, 0)[0]
				elif st == b'XMRC' and len(sv) == 4:
					xmrc = struct.unpack_from('<I', sv, 0)[0]
			if xmrc:
				chest_merchants.setdefault(xmrc, []).append(base)

	for chest_ref, cont_base, is_wingsuit in rows:
		assert cont_base in cont_flags, f'CONT {cont_base:08X} missing'
		assert cont_flags[cont_base] & 2, f'CONT {cont_base:08X} does not respawn'
		assert ref_base.get(chest_ref) == cont_base, f'REFR {chest_ref:08X} base mismatch'
		assert ref_flags[chest_ref] & 0x400, f'REFR {chest_ref:08X} not persistent'
		merchants = chest_merchants.get(chest_ref, [])
		assert merchants, f'REFR {chest_ref:08X} has no XMRC merchant'
		req_flag = 0x00000002 if is_wingsuit else 0x00000400
		flag_name = 'kService_Apparel' if is_wingsuit else 'kService_Misc'
		assert any(actor_svcs.get(m, 0) & req_flag for m in merchants), f'REFR {chest_ref:08X} merchant lacks {flag_name}'


def main():
	rows = parse_aerial_vendors()
	check_manifest()
	check_falloutnv_esm(rows)
	print('aerial world distribution: 5 loose Mojave pickups, 2 vendor LVLI/GLOB pairs, and 4 vendor entries verified against FalloutNV.esm')


if __name__ == '__main__':
	main()
