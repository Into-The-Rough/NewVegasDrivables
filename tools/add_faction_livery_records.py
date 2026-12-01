"""Register cosmetic alternatives with the same vehicle behavior as their donors."""
from copy import deepcopy
import json
from pathlib import Path
import re

from make_esp import build_esp, write_atomic, update_metadata, manifest_records, manifest_blob_records

ROOT = Path(__file__).resolve().parents[1]
VARIANTS = (
    (47, 0x01000D90, 0x01000D10, 'DrvTrailerM8A1NCR', 'NCR Military Trailer',
     r'drivables\trailer_m8a1\trailer_m8a1_ncr.nif'),
    (20, 0x01000D91, 0x01000B49, 'DrvVertibirdBrotherhood', 'Brotherhood Vertibird',
     r'drivables\vertibird\vertibird_brotherhood.nif'),
    (54, 0x01000DC2, 0x01000DC0, 'DrvBalloonNCR', 'NCR Observation Balloon',
     r'drivables\balloon\balloon_ncr.nif'),
    (54, 0x01000DC3, 0x01000DC0, 'DrvBalloonLegion', 'Legion Observation Balloon',
     r'drivables\balloon\balloon_legion.nif'),
    (54, 0x01000DC4, 0x01000DC0, 'DrvBalloonBrotherhood', 'Brotherhood Observation Balloon',
     r'drivables\balloon\balloon_brotherhood.nif'),
)


def main():
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    blobs = {form for _, form in manifest_blob_records(manifest)}
    containers = next(g['records'] for g in manifest['groups'] if g['signature'] == 'CONT')
    ini_path = ROOT / 'config/NewVegasDrivables.ini'
    ini = ini_path.read_text()
    for profile, form, donor, editor, name, model in VARIANTS:
        assert form not in blobs
        assert form not in records or records[form].get('editor_id') == editor
        record = deepcopy(records[donor])
        record.update(form_id=f'{form:08X}', editor_id=editor)
        text = {'EDID': editor, 'FULL': name, 'MODL': model}
        #write only the three identity fields; retain the donor's bounds and container data
        record['subrecords'] = [dict(type=s['type'], text=text[s['type']] + '\0')
                                if s['type'] in text else deepcopy(s)
                                for s in records[donor]['subrecords']]
        index = next((i for i, r in enumerate(containers) if int(r['form_id'], 16) == form), len(containers))
        if index < len(containers):
            containers[index] = record
        else:
            containers.append(record)
        pattern = rf'^\[Vehicle{profile}\]\n.*?(?=^\[|\Z)'
        block = re.search(pattern, ini, re.M | re.S).group(0)
        existing = re.search(r'^sLiveryIDs=(.*)$', block, re.M)
        lows = existing.group(1).split(',') if existing else []
        low = f'{form & 0xFFFFFF:06X}'
        if low not in lows:
            lows.append(low)
        assert len(lows) <= 4, 'profile livery capacity exceeded'
        line = 'sLiveryIDs=' + ','.join(lows)
        if existing:
            block = re.sub(r'^sLiveryIDs=.*$', line, block, flags=re.M)
        else:
            block = re.sub(r'(^sForm=.*$)', lambda m: m.group(0) + '\n' + line, block, flags=re.M)
        ini = re.sub(pattern, lambda _: block, ini, flags=re.M | re.S)
    update_metadata(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
    ini_path.write_text(ini, newline='\n')
    for _, form, _, editor, _, _ in VARIANTS:
        print(f'registered {editor} ({form & 0xFFFFFF:06X}) as a garage livery')


if __name__ == '__main__':
    main()
