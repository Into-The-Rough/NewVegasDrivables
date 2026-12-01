import argparse
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / 'esp-mcp-server'))
from espfmt.parser import PluginFile

MASTERS = ['FalloutNV.esm', 'DeadMoney.esm', 'HonestHearts.esm', 'OldWorldBlues.esm',
	'LonesomeRoad.esm', 'GunRunnersArsenal.esm', 'CaravanPack.esm', 'ClassicPack.esm',
	'MercenaryPack.esm', 'TribalPack.esm']
TERMS = ['scrap', 'duct tape', 'glue', 'wrench', 'hammer', 'screwdriver', 'fission battery',
	'sensor module', 'conductor', 'turpentine', 'repair kit', 'leather belt', 'paint gun',
	'firehose', 'machine part', 'spare part', 'oil can', 'motorcycle', 'tool kit', 'toolbox',
	'repair tool', 'welding', 'solder', 'steam gauge', 'pilot light', 'vacuum cleaner',
	'pressure cooker', 'medical brace', 'abraxo']


def main():
	parser = argparse.ArgumentParser()
	parser.add_argument('--data', type=Path, default=Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data'))
	parser.add_argument('--output', type=Path, default=ROOT / 'assets/work/car-repair-tools/repair_item_audit.json')
	args = parser.parse_args()
	result = {'masters': [], 'items': [], 'recipe': None}
	for filename in MASTERS:
		plugin = PluginFile(str(args.data / filename))
		result['masters'].append({'file': filename, 'records': len(plugin.records)})
		for r in plugin.records.values():
			if r.type not in ('MISC', 'ALCH') or not any(t in (r.full_name or '').lower() for t in TERMS):
				continue
			_, subs = plugin.read_record(r.form_id)
			values = {s.type: s.data for s in subs}
			row = {'master': filename, 'form_id': f'{r.form_id:08X}', 'edid': r.edid,
				'name': r.full_name, 'type': r.type, 'flags': f'{r.flags:08X}', 'has_script': 'SCRI' in values}
			if r.type == 'MISC' and len(values.get('DATA', b'')) == 8:
				row['value'], row['weight'] = struct.unpack('<If', values['DATA'])
			elif r.type == 'ALCH' and len(values.get('DATA', b'')) == 4:
				row['weight'] = struct.unpack('<f', values['DATA'])[0]
				row['value'] = struct.unpack_from('<I', values['ENIT'])[0]
			result['items'].append(row)
		if filename == 'FalloutNV.esm':
			r, subs = plugin.read_record(plugin.edid_index['RecipeWeaponRepairKit'])
			values = {s.type: s.data for s in subs}
			data = struct.unpack('<4I', values['DATA'])
			assert data[0] == 39  #nvse GameAPI.h eActorVal_Repair
			recipe = {'form_id': f'{r.form_id:08X}', 'skill': 'Repair', 'skill_av': data[0],
				'skill_required': data[1], 'category': plugin.records[data[2]].full_name,
				'subcategory': plugin.records[data[3]].full_name, 'inputs': [], 'outputs': []}
			target = None
			for s in subs:
				if s.type in ('RCIL', 'RCOD'):
					id = struct.unpack('<I', s.data)[0]
					target = {'form_id': f'{id:08X}', 'name': plugin.records[id].full_name}
					recipe['inputs' if s.type == 'RCIL' else 'outputs'].append(target)
				elif s.type == 'RCQY':
					target['count'] = struct.unpack('<I', s.data)[0]
			result['recipe'] = recipe
	args.output.write_text(json.dumps(result, indent=2) + '\n')
	print(f"audited {len(MASTERS)} masters; {len(result['items'])} matching item records")


if __name__ == '__main__':
	main()
