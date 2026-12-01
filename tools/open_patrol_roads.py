#!/usr/bin/env python3
"""Vanilla placements that close a patrol road to the traffic are disabled by an override in the plugin: the reference
is written again as a persistent, initially disabled record of its worldspace's persistent cell, as the other scenery
overrides are, so the road reads open to the runtime and the model alike."""
import struct
import sys
from pathlib import Path

from add_world_distribution import ESM, WORLD_CELLS, sub
from make_esp import build_esp, manifest_records, update_metadata, write_atomic

ROOT = Path(__file__).resolve().parents[1]
INITIALLY_DISABLED = 0x800
PERSISTENT = 0x400

#form id, worldspace, why it goes
CLOSURES = (
	(0x00172569, 0xDA726, 'NVHighwaySign02 fallen across I-15 at Primm, a 205 unit gap for a 175 unit car, closes goodsprings-primm and sloan-primm'),
)


def apply(manifest, esm):
	records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
	for fid, world, why in CLOSURES:
		native, subs = esm.read_record(fid)
		assert native.type == 'REFR', f'{fid:08X} is not a placed reference'
		cell = WORLD_CELLS[world]
		persistent = records[cell]['children'][0]['groups'][0]['records']
		override = {'signature': 'REFR', 'form_id': f'{fid:08X}',
			'flags': f'{(native.flags | PERSISTENT | INITIALLY_DISABLED) & ~0x40000:08X}', 'revision': '00000000', 'version': 15, 'unknown': 0,
			'subrecords': [sub(s.type, s.data) for s in subs]}
		old = records.get(fid)
		if old:
			assert old in persistent, f'{fid:08X} already overridden elsewhere in the plugin'
			persistent[persistent.index(old)] = override
		else:
			persistent.append(override)
		records[fid] = override
		print(f'open patrol roads: {fid:08X} disabled, {why}')
	update_metadata(manifest)


def main():
	sys.path.insert(0, '/mnt/d/plugins/dialogue-editor')
	from esp_parser import PluginFile
	import json
	path = ROOT / 'tools/esp_manifest.json'
	manifest = json.loads(path.read_text())
	apply(manifest, PluginFile(str(ESM)))
	write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
	write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))


if __name__ == '__main__':
	main()
