"""Add the monster truck and its wreck without changing existing world records."""
import json
import math
import struct
from copy import deepcopy
from pathlib import Path

from make_esp import build_esp, write_atomic, update_metadata, manifest_records, manifest_blob_records

ROOT = Path(__file__).resolve().parents[1]
FORMS = {0x01000CDA: 'DrvHummerMonsterTruck', 0x01000CDB: 'DrvHummerMonsterTruckHulk', 0x01000CDC: 'DrvHummerPassengerIdle'}


def main():
    path = ROOT/'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    existing = {int(r['form_id'], 16): r for r in manifest_records(manifest)}
    for form, name in FORMS.items():
        if form in existing and existing[form].get('editor_id') != name:
            raise ValueError(f'occupied form {form:08X}')
    assert not set(FORMS) & {f for _, f in manifest_blob_records(manifest)}
    report = json.loads((ROOT/'assets/work/hummer-h1-monster-truck/build_report.json').read_text())
    records = next(g['records'] for g in manifest['groups'] if g['signature'] == 'CONT')
    for (form, name), key in zip(FORMS.items(), ('live', 'wreck')):
        r = deepcopy(existing[0x01000BBB if key == 'live' else 0x01000BBC])
        r.update(form_id=f'{form:08X}', editor_id=name)
        low, high = report[key]['minimum'], report[key]['maximum']
        #cont bounds follow the engine's y-forward frame; the nif is x-forward
        bounds = (-high[1], low[0], low[2], -low[1], high[0], high[2])
        bounds = [math.floor(v) if i < 3 else math.ceil(v) for i, v in enumerate(bounds)]
        model = 'drivables\\hummer\\hummer_' + ('onebody.nif' if key == 'live' else 'hulk.nif')
        r['subrecords'] = [
            dict(type='EDID', text=name+'\0'), dict(type='OBND', hex=struct.pack('<6h', *bounds).hex()),
            dict(type='FULL', text='Hummer H1 Monster Truck'+(' Wreck' if key == 'wreck' else '')+'\0'),
            dict(type='MODL', text=model+'\0'), next(s for s in r['subrecords'] if s['type'] == 'DATA')]
        records[:] = [old for old in records if int(old['form_id'], 16) != form]
        records.append(r)
    records.sort(key=lambda r: int(r['form_id'], 16))
    passenger = deepcopy(existing[0x01000C13])
    passenger.update(form_id='01000CDC', editor_id='DrvHummerPassengerIdle')
    for sub in passenger['subrecords']:
        if sub['type']=='EDID': sub['text']='DrvHummerPassengerIdle\0'
        if sub['type']=='MODL': sub['text']='Characters\\_male\\IdleAnims\\Drivables\\car_pack\\hummer\\SpecialIdle_DrvCar_Passenger_Idle.kf\0'
    idles=next(g['records'] for g in manifest['groups'] if g['signature']=='IDLE')
    idles[:]=[r for r in idles if int(r['form_id'],16)!=0x01000CDC]
    idles.append(passenger);idles.sort(key=lambda r:int(r['form_id'],16))
    update_metadata(manifest)
    write_atomic(path, (json.dumps(manifest, indent='\t')+'\n').encode())
    write_atomic(ROOT/'dist/New Vegas Drivables.esm', build_esp(manifest))
    print('added Hummer CONT 000CDA and wreck CONT 000CDB, passenger IDLE 000CDC')


if __name__ == '__main__':
    main()
