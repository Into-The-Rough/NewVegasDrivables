"""Author garage prize identities and the two Khan-owned Scramblers."""
import configparser
import json
import re
import struct

from add_world_distribution import ROOT, reference, sub
from make_esp import build_esp, manifest_blob_records, manifest_records, update_metadata, write_atomic

KHAN_FACTION = 0xE78C5
SCRAMBLERS = (
    (0x01000DC8, 0x01000DC9, 'DrvKhanDrugLabScramblerREF', (-78150, 78000, 4304, 0, 0, 0)),
    (0x01000DCA, 0x01000DCB, 'DrvKhanLonghouseScramblerREF', (-73400, 71300, 6144, 0, 0, 0)),
)
PRIZE_NAMES = {
    0x0124BA71: 'Nuka-Cola Monster Truck',
    0x0124BA72: 'Sunset Sarsaparilla Monster Truck',
    0x0124BA75: 'Supercharged Highwayman',
}


def apply(manifest):
    records = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    blobs = {fid for _, fid in manifest_blob_records(manifest)}
    persistent = records[0x846EA]['children'][0]['groups'][0]['records']
    for fid, parent, edid, pose in SCRAMBLERS:
        vehicle = reference(fid, edid, 0x01000DB4, pose, parent)
        vehicle['subrecords'].insert(-1, sub('XOWN', struct.pack('<I', KHAN_FACTION)))
        gate = reference(parent, edid.replace('REF', 'EnableParent'), 0x34, pose)
        for record in (vehicle, gate):
            key = int(record['form_id'], 16)
            assert key not in blobs
            assert key not in records or records[key]['editor_id'] == record['editor_id'], hex(key)
            existing = next((i for i, r in enumerate(persistent) if int(r['form_id'], 16) == key), None)
            if existing is None:
                assert key not in records, 'reference exists in another cell'
                persistent.append(record)
            else:
                persistent[existing] = record
    for fid, name in PRIZE_NAMES.items():
        record = records[fid]
        full = next(s for s in record['subrecords'] if s['type'] == 'FULL')
        full.pop('hex', None)
        full['text'] = name + '\0'
    update_metadata(manifest)


def configure(text):
    text = re.sub(r'(?ms)^\[Vehicle57\]\n.*?(?=^\[|\Z)', '', text)
    match = re.search(r'(?ms)^\[Vehicle13\]\n.*?(?=^\[|\Z)', text)
    rusty = match.group().replace(';clean paint twin, no bullet holes or scrapes\nsLiveryIDs=24BA75\n', '')
    assert not re.search(r'^sLiveryIDs=', rusty, re.M), 'unexpected Highwayman livery list'
    parser = configparser.ConfigParser(interpolation=None)
    parser.optionxform = str
    parser.read_string(rusty)
    values = dict(parser['Vehicle13'])
    values.update(sForm='New Vegas Drivables.esm|24BA75', sClass='Supercharged Chryslus touring sedan',
                  sTagline='Supercharged Highwayman. Twice the horsepower, clean bodywork, four seats and radio.',
                  sPrompt='Drive Supercharged Highwayman', fEngineTorque=f"{2 * float(values['fEngineTorque']):g}")
    text = text[:match.start()] + rusty + text[match.end():]
    return text.rstrip() + '\n\n[Vehicle57]\n' + ''.join(f'{key}={value}\n' for key, value in values.items())


def main():
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    apply(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t') + '\n').encode())
    write_atomic(ROOT / 'dist/New Vegas Drivables.esm', build_esp(manifest))
    config = ROOT / 'config/NewVegasDrivables.ini'
    config.write_text(configure(config.read_text()))
    print('authored two Khan Scramblers, independent enable parents, prize names and Supercharged Highwayman profile')


if __name__ == '__main__':
    main()
