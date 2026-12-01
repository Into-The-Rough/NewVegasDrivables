import json
import struct
from pathlib import Path

from add_encounter_records import group, hexsub, record, textsub
from make_esp import build_esp, build_record, manifest_blob_records, manifest_records, update_metadata, write_atomic


ROOT = Path(__file__).resolve().parents[1]
TOOLBOX = 0x01000CA0
RECIPES = (
	(0x01000CA1, 'DrvRecipeCarRepairTools1', 'Car Repair Tools (1)',
		((0x00031944, 2), (0x0013B2B1, 1), (0x0013B2B2, 1))),
	(0x01000CA2, 'DrvRecipeCarRepairTools2', 'Car Repair Tools (2)',
		((0x00031944, 3), (0x0002210A, 2))),
)


def recipe(form_id, editor_id, name, inputs):
	#healing powder uses ffffffff/0 for no skill gate; categories are vanilla workbench/misc
	subs = [textsub('EDID', editor_id), textsub('FULL', name),
		hexsub('DATA', struct.pack('<4I', 0xFFFFFFFF, 0, 0x0013B2C1, 0x0013E11B))]
	for item, count in inputs:
		subs.extend((hexsub('RCIL', struct.pack('<I', item)), hexsub('RCQY', struct.pack('<I', count))))
	subs.extend((hexsub('RCOD', struct.pack('<I', TOOLBOX)), hexsub('RCQY', struct.pack('<I', 1))))
	return record('RCPE', form_id, editor_id, subs)


def main():
	path = ROOT / 'tools/esp_manifest.json'
	before_text = path.read_text()
	manifest = json.loads(before_text)
	before = {r['form_id']: build_record(r) for r in manifest_records(manifest)}
	items = {r.get('editor_id'): r for r in manifest_records(manifest)}
	assert items['DrvCarRepairTools']['form_id'] == f'{TOOLBOX:08X}'
	used = {int(r['form_id'], 16) for r in manifest_records(manifest)}
	used.update(form_id for _, form_id in manifest_blob_records(manifest))
	for args in RECIPES:
		new = recipe(*args)
		existing = items.get(new['editor_id'])
		if existing:
			if existing['form_id'] != new['form_id'] or existing['signature'] != 'RCPE':
				raise ValueError('recipe editor id already has a different identity')
			existing.clear()
			existing.update(new)
		else:
			if args[0] in used:
				raise ValueError(f'recipe id {args[0]:08X} is occupied')
			group(manifest, 'RCPE')['records'].append(new)
			used.add(args[0])
	changed = {f'{r[0]:08X}' for r in RECIPES}
	for r in manifest_records(manifest):
		if r['form_id'] not in changed:
			assert build_record(r) == before[r['form_id']], r['form_id']
	update_metadata(manifest)
	data = build_esp(manifest)
	if path.read_text() != before_text:
		raise RuntimeError('manifest changed during recipe authoring; rerun against current version')
	write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
	write_atomic(ROOT / 'dist/New Vegas Drivables.esm', data)
	print(f"two workbench/misc recipes, same toolbox output; {manifest['record_count']} records")


if __name__ == '__main__':
	main()
