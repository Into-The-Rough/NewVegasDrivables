#!/usr/bin/env python3
"""Add only the authored bumper debris records."""

import copy
import json
import math
import struct
from build_vehicle_bumpers import SPECS, model_path, load
from make_esp import DEFAULT_MANIFEST, manifest_records, update_metadata, write_atomic


def add(manifest):
    for car,spec in SPECS.items():
        for part in spec['parts']:
            records=list(manifest_records(manifest))
            record=copy.deepcopy(next(r for r in records if r.get('editor_id')=='DrvHighwaymanBonnet'))
            form=f'{0x01000000|part["prop"]:08X}';editor='Drv'+part['stem']
            filename=car+('_bumper_front.nif' if part['node']=='BumperFront' else '_bumper_rear.nif')
            prop_path=model_path(car).with_name(filename)
            if not prop_path.exists():
                print(car,part['node'],'prop not built yet, skipped');continue
            prop=load(prop_path)
            points=[v for s in prop.roots[0].children for v in s.data.vertices]
            bounds=[math.floor(min(getattr(v,a) for v in points)) for a in 'xyz']
            bounds += [math.ceil(max(getattr(v,a) for v in points)) for a in 'xyz']
            record.update(form_id=form,editor_id=editor)
            record['subrecords']=[{'type':'EDID','text':editor+'\0'},
                {'type':'OBND','hex':struct.pack('<6h',*bounds).hex()},
                {'type':'MODL','text':f'drivables\\{car}\\{filename}\0'},
                {'type':'DATA','text':'\0'}]
            existing=next((r for r in records if r['form_id']==form),None)
            if existing:
                assert existing.get('editor_id')==editor,'bumper FormID already owned'
                existing.update(record)
            else:
                group=next(g for g in manifest['groups'] if g['signature']=='MSTT')
                group['records'].append(record);group['records'].sort(key=lambda r:int(r['form_id'],16))
    update_metadata(manifest)


if __name__=='__main__':
    before=DEFAULT_MANIFEST.read_bytes();manifest=json.loads(before);add(manifest)
    assert DEFAULT_MANIFEST.read_bytes()==before,'manifest changed; retry'
    write_atomic(DEFAULT_MANIFEST,(json.dumps(manifest,indent='\t')+'\n').encode())
    print(f'{sum(len(s["parts"]) for s in SPECS.values())} bumper records updated')
