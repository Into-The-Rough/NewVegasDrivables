import json
import struct
from pathlib import Path

from add_encounter_records import hexsub, textsub
from make_esp import build_esp, build_record, manifest_records, manifest_blob_records, update_metadata


ROOT = Path(__file__).resolve().parents[1]
FORM_ID = 0x01000CA0
EDITOR_ID = 'DrvCarRepairTools'


def main():
	path = ROOT / 'tools/esp_manifest.json'
	before_text = path.read_text()
	manifest = json.loads(before_text)
	before = {r['form_id']: build_record(r) for r in manifest_records(manifest)}
	item = {'signature': 'MISC', 'form_id': f'{FORM_ID:08X}', 'flags': '00000000',
		'revision': '00000000', 'version': 15, 'unknown': 0, 'editor_id': EDITOR_ID,
		'subrecords': [textsub('EDID', EDITOR_ID),
			hexsub('OBND', struct.pack('<6h', -18, -7, 0, 18, 7, 19)),
			textsub('FULL', 'Car Repair Tools'),
			textsub('MODL', 'drivables\\clutter\\car_repair_tools.nif'),
			textsub('ICON', 'drivables\\interface\\icons\\car_repair_tools.dds'),
			hexsub('DATA', struct.pack('<If', 100, 8.0))]}
	existing = next((r for r in manifest_records(manifest) if r.get('editor_id') == EDITOR_ID), None)
	if existing:
		if existing['form_id'] != item['form_id'] or existing['signature'] != 'MISC':
			raise ValueError('repair tools already exist with a different identity')
		existing.clear()
		existing.update(item)
	else:
		used = {int(r['form_id'], 16) for r in manifest_records(manifest)}
		used.update(id for _, id in manifest_blob_records(manifest))
		if FORM_ID in used:
			raise ValueError('repair tools form id is already occupied')
		next(g for g in manifest['groups'] if g.get('signature') == 'MISC')['records'].append(item)
	for r in manifest_records(manifest):
		if r['form_id'] != item['form_id']:
			assert build_record(r) == before[r['form_id']], r['form_id']
	update_metadata(manifest)
	data = build_esp(manifest)
	if path.read_text() != before_text:
		raise RuntimeError('manifest changed during import; rerun against the current version')
	path.write_text(json.dumps(manifest, indent='\t') + '\n')
	(ROOT / 'dist/New Vegas Drivables.esm').write_bytes(data)
	print(f"{FORM_ID:08X} {EDITOR_ID}: {manifest['record_count']} records; existing records preserved")


if __name__ == '__main__':
	main()
