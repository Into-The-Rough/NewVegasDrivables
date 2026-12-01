"""Add the towed trailer containers without changing existing world records."""
import json
import math
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp, write_atomic, update_metadata, manifest_records, manifest_blob_records

ROOT = Path(__file__).resolve().parents[1]
#form: editor id, name, model, build report
FORMS = {
	0x01000D10: ('DrvTrailerM8A1', 'Military Trailer M8A1', 'drivables\\trailer_m8a1\\trailer_m8a1.nif', 'assets/work/m8a1_trailer/build_report.json'),
	0x01000D11: ('DrvCartWooden', 'Wooden Cart', 'drivables\\wooden_cart\\wooden_cart.nif', 'assets/work/wooden_cart/build_report.json'),
}
DONOR = 0x01000BBB


def main():
	path = ROOT / 'tools/esp_manifest.json'
	manifest = json.loads(path.read_text())
	existing = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
	for form, (name, _, _, _) in FORMS.items():
		if form in existing and existing[form].get('editor_id') != name:
			raise ValueError(f'occupied form {form:08X}')
	assert not set(FORMS) & {f for _, f in manifest_blob_records(manifest)}
	records = next(g['records'] for g in manifest['groups'] if g['signature'] == 'CONT')
	for form, (name, full, model, report_path) in FORMS.items():
		report = json.loads((ROOT / report_path).read_text())
		r = deepcopy(existing[DONOR])
		r.update(form_id=f'{form:08X}', editor_id=name)
		low, high = report['minimum'], report['maximum']
		#cont bounds follow the engine's y-forward frame; the nif is x-forward
		bounds = (-high[1], low[0], low[2], -low[1], high[0], high[2])
		bounds = [math.floor(v) if i < 3 else math.ceil(v) for i, v in enumerate(bounds)]
		r['subrecords'] = [
			dict(type='EDID', text=name + '\0'), dict(type='OBND', hex=struct.pack('<6h', *bounds).hex()),
			dict(type='FULL', text=full + '\0'),
			dict(type='MODL', text=model + '\0'),
			next(s for s in r['subrecords'] if s['type'] == 'DATA')]
		records[:] = [old for old in records if int(old['form_id'], 16) != form]
		records.append(r)
	records.sort(key=lambda r: int(r['form_id'], 16))
	update_metadata(manifest)
	write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
	write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
	print('added trailer CONT ' + ', '.join(f'{f & 0xFFFFFF:06X} {n[0]}' for f, n in FORMS.items()))


if __name__ == '__main__':
	main()
