"""Author the Fusion Flea's records in New Vegas Drivables.esm from its finished meshes.

usage: python3 tools/register_fusion_flea.py [--check]
run tools/add_arena_loans.py afterwards, it parks one at the Thunderdome arrival and rebuilds the plugin.
"""
import argparse
import json
import math
from pathlib import Path
import struct

from author_kit.pyffi_compat import load_nif
from make_esp import manifest_records, manifest_blob_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / 'tools/esp_manifest.json'
MESHES = ROOT / 'mod/meshes/drivables/fusion_flea'
CAR, HULK, CANOPY = range(0x01000E17, 0x01000E1A)
ACTIVATION_SCRIPT = 0x01000E40


def bounds(path):
	N = load_nif()
	mesh = N.Data()
	with path.open('rb') as stream:
		mesh.read(stream)
	root = mesh.roots[0]
	low, high = [math.inf] * 3, [-math.inf] * 3
	for geo in root.tree():
		if not isinstance(geo, N.NiTriBasedGeom) or not geo.data or geo.name in (b'HeadlightConeL', b'HeadlightConeR'):
			continue
		matrix = (geo.get_transform(root) * root.get_transform()).as_list()
		for vert in geo.data.vertices:
			for col in range(3):
				value = vert.x * matrix[0][col] + vert.y * matrix[1][col] + vert.z * matrix[2][col] + matrix[3][col]
				low[col] = min(low[col], value)
				high[col] = max(high[col], value)
	return tuple(map(math.floor, low)) + tuple(map(math.ceil, high))


def model(signature, number, editor, mesh, box, name=None, script=None):
	fields = [dict(type='EDID', text=editor + '\0'), dict(type='OBND', hex=struct.pack('<6h', *box).hex())]
	if name:
		fields.append(dict(type='FULL', text=name + '\0'))
	fields.append(dict(type='MODL', text=mesh + '\0'))
	if script:
		fields.append(dict(type='SCRI', hex=struct.pack('<I', script).hex()))
	fields.append(dict(type='DATA', hex=bytes(5 if signature == 'CONT' else 1).hex()))
	return dict(signature=signature, form_id=f'{number:08X}', flags='00000000', revision='00000000', version=15, unknown=0,
		subrecords=fields, editor_id=editor)


def records():
	body = 'fusion_flea_onebody.nif'
	canopy = 'fusion_flea_canopy.nif'
	folder = 'drivables\\fusion_flea\\'
	return [
		model('CONT', CAR, 'DrvFusionFlea', folder + body, bounds(MESHES / body), 'Fusion Flea', ACTIVATION_SCRIPT),
		model('CONT', HULK, 'DrvFusionFleaHulk', r'Vehicles\Car10Hulk.nif', (-141, -68, 1, 135, 67, 112), 'Fusion Flea Wreck'),
		model('MSTT', CANOPY, 'DrvFusionFleaCanopy', folder + canopy, bounds(MESHES / canopy)),
	]


def main():
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('--check', action='store_true')
	args = parser.parse_args()
	manifest = json.loads(MANIFEST.read_text(encoding='utf-8'))
	wanted = records()
	ours = {int(r['form_id'], 16) for r in wanted}
	if args.check:
		found = {int(r['form_id'], 16): r for r in manifest_records(manifest) if int(r['form_id'], 16) in ours}
		if [found.get(int(r['form_id'], 16)) for r in wanted] != wanted:
			raise SystemExit('stale Fusion Flea records in the manifest')
		print('Fusion Flea records: current')
		return
	taken = {int(r['form_id'], 16) for r in manifest_records(manifest)} - ours
	taken |= {form_id for _, form_id in manifest_blob_records(manifest)}
	if ours & taken:
		raise RuntimeError('a Fusion Flea form id is already used')
	names = {r.get('editor_id') for r in manifest_records(manifest) if int(r['form_id'], 16) not in ours}
	if names & {r['editor_id'] for r in wanted}:
		raise RuntimeError('a Fusion Flea editor id is already used')
	for signature in ('CONT', 'MSTT'):
		group = next(g['records'] for g in manifest['groups'] if g['signature'] == signature)
		group[:] = [r for r in group if int(r['form_id'], 16) not in ours] + [r for r in wanted if r['signature'] == signature]
	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent='\t') + '\n').encode())
	print(', '.join(f"{r['signature']} {r['form_id']} {r['editor_id']}" for r in wanted))


if __name__ == '__main__':
	main()
