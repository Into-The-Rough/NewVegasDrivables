"""Give every driven vehicle container a script that hands activation to the engine itself.

A quick loot menu offers any named, unlocked, unscripted container with items in it and takes
the activate key for itself, so a car with cargo could not be driven or serviced. Loot menus
leave a container alone when its script answers OnActivate for the action ref and has a GameMode
block. Trailers, the cart and wrecks stay plain containers: their activation is their storage."""
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / 'tools/esp_manifest.json'
ESM = ROOT / 'dist/New Vegas Drivables.esm'
COMPILER = Path('/mnt/d/plugins/dialogue-editor')


def pack_vehicles():
	"""each add-on pack's vehicles file, under the name its pack.ini gives it"""
	for pack in sorted((ROOT / 'mod/config/NewVegasDrivables/addons').glob('*/pack.ini')):
		for line in pack.read_text(encoding='utf-8', errors='replace').splitlines():
			if line.strip().startswith('sVehicles='):
				yield pack.parent / line.split('=', 1)[1].strip()


PROFILES = [ROOT / 'config/NewVegasDrivables.ini', *pack_vehicles()]
SCRIPT_ID = 0x01000E40
NAME = 'DrvVehicleActivationScript'
#the engine runs OnActivate inside the activation and Activate goes on to the container's own activation in the same call
SOURCE = f"""scn {NAME}

Begin OnActivate
	if IsActionRef player
		Activate
	endif
End

Begin GameMode
End
"""

sys.path.insert(0, str(ROOT / 'tools'))
from make_esp import manifest_records, update_metadata, build_esp, write_atomic


def driven_hulls():
	"""local ids of the hull and livery forms of every profile that is not a trailer"""
	hulls = set()
	for path in PROFILES:
		section = None
		for line in path.read_text(encoding='utf-8', errors='replace').splitlines() + ['[end]']:
			line = line.strip()
			if line.startswith('['):
				if section and section['name'].startswith('Vehicle') and not section['trailer']:
					hulls |= section['forms']
				section = {'name': line.strip('[]'), 'trailer': False, 'forms': set()}
			elif section and '=' in line and not line.startswith(';'):
				key, value = line.split('=', 1)
				if key == 'bTrailer':
					section['trailer'] = value.strip() == '1'
				elif key in ('sForm', 'sLiveryIDs'):
					section['forms'] |= {int(part.strip().split('|')[-1], 16) for part in value.split(',') if part.strip()}
	return hulls


def typed_commands():
	"""opcode to name and parameter count of every command that takes parameters"""
	typed = json.loads((COMPILER / 'geck_param_types.json').read_text(encoding='utf-8'))
	return {info['opcode']: (name, len(info['params'])) for name, info in typed.items() if info.get('params')}


def uncounted(scda):
	"""commands that take parameters and were compiled without their count word"""
	typed, found, at = typed_commands(), [], 0
	while at + 4 <= len(scda):
		opcode, length = struct.unpack_from('<HH', scda, at)
		at += 4
		if opcode == 0x1C:
			opcode, length = struct.unpack_from('<HH', scda, at)
			at += 4
		if opcode >= 0x1000 and length == 0 and opcode in typed:
			found.append(typed[opcode][0])
		at += length
	return found


def script_record():
	sys.path.insert(0, str(COMPILER))
	from script_compiler import ScriptCompiler, load_opcodes
	opcodes = load_opcodes()
	#geck writes a count word for a command that takes parameters, given or not, and the compiler's bare table has no counts
	for name, count in typed_commands().values():
		entry = opcodes['commands'].get(name.lower())
		if entry and not entry.get('params'):
			entry['params'] = count
	compiler = ScriptCompiler(opcodes, lambda edid: None)
	result = compiler.compile_full(SOURCE)
	assert not uncounted(result.scda), uncounted(result.scda)
	built = ScriptCompiler.build_full_subrecords(result, script_type=0)
	subrecords = [{'type': kind, 'text': data.decode('ascii')} if kind in ('EDID', 'SCTX', 'SCVR') else {'type': kind, 'hex': data.hex()}
		for kind, data in built]
	return {'signature': 'SCPT', 'form_id': f'{SCRIPT_ID:08X}', 'flags': '00000000', 'revision': '00000000', 'version': 15,
		'unknown': 0, 'subrecords': subrecords, 'editor_id': NAME}


def main():
	manifest = json.loads(MANIFEST.read_text(encoding='utf-8'))
	assert build_esp(manifest) == ESM.read_bytes(), 'export the current ESP before adding records'
	by_id = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
	assert SCRIPT_ID not in by_id or by_id[SCRIPT_ID].get('editor_id') == NAME
	scripts = next(g for g in manifest['groups'] if g['signature'] == 'SCPT')['records']
	scripts[:] = [r for r in scripts if int(r['form_id'], 16) != SCRIPT_ID] + [script_record()]
	link = {'type': 'SCRI', 'hex': struct.pack('<I', SCRIPT_ID).hex()}
	hulls = driven_hulls()
	marked = []
	for record in manifest_records(manifest):
		if record.get('signature') != 'CONT':
			continue
		subrecords = [s for s in record['subrecords'] if s['type'] != 'SCRI']
		if int(record['form_id'], 16) & 0xFFFFFF in hulls:
			#SCRI follows the model and precedes the contents and DATA
			at = next(i for i, s in enumerate(subrecords) if s['type'] in ('CNTO', 'DATA'))
			subrecords.insert(at, dict(link))
			marked.append(record['editor_id'])
		record['subrecords'][:] = subrecords
	missing = hulls - {int(r['form_id'], 16) & 0xFFFFFF for r in manifest_records(manifest) if r.get('signature') == 'CONT'}
	#living mounts are creatures and take no script
	creatures = {int(r['form_id'], 16) & 0xFFFFFF for r in manifest_records(manifest) if r.get('signature') == 'CREA'}
	assert not missing - creatures, [f'{m:06X}' for m in sorted(missing - creatures)]
	update_metadata(manifest)
	write_atomic(MANIFEST, (json.dumps(manifest, indent='\t') + '\n').encode())
	write_atomic(ESM, build_esp(manifest))
	print(f'{NAME} {SCRIPT_ID:08X} on {len(marked)} vehicle containers: ' + ' '.join(sorted(marked)))


if __name__ == '__main__':
	main()
