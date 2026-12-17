#!/usr/bin/env python3
"""Add the patrol car's door debris records."""

import argparse
import copy
import json
import math
import struct
from pathlib import Path
from build_patrol_door import MODEL
from build_vehicle_onebody import load
from make_esp import DEFAULT_MANIFEST, manifest_records, update_metadata, write_atomic

DOORS=(('01000B9B','DrvPatrolDoorLeft','left'),('01000BAA','DrvPatrolDoorRight','right'))


def add(manifest):
    records=list(manifest_records(manifest))
    template=next(r for r in records if r.get('editor_id')=='DrvHighwaymanDoorLeft')
    for form_id,editor_id,side in DOORS:
        record=copy.deepcopy(template)
        prop=load(MODEL.with_name(f'patrol_car_door_{side}.nif'))
        points=[v for s in prop.roots[0].children if not s.name.startswith(b'DrvDirt') for v in s.data.vertices]
        bounds=[math.floor(min(getattr(v,a) for v in points)) for a in 'xyz']
        bounds += [math.ceil(max(getattr(v,a) for v in points)) for a in 'xyz']
        record.update(form_id=form_id,editor_id=editor_id)
        record['subrecords']=[{'type':'EDID','text':editor_id+'\0'},
            {'type':'OBND','hex':struct.pack('<6h',*bounds).hex()},
            {'type':'MODL','text':f'drivables\\patrol_car\\patrol_car_door_{side}.nif\0'},
            {'type':'DATA','text':'\0'}]
        existing=next((r for r in manifest_records(manifest) if r['form_id']==form_id),None)
        if existing:
            assert existing.get('editor_id')==record['editor_id'],'door FormID already owned'
            existing.update(record)
        else:
            group=next(g for g in manifest['groups'] if g['signature']=='MSTT')
            group['records'].append(record)
            group['records'].sort(key=lambda r:int(r['form_id'],16))
    update_metadata(manifest)


if __name__=='__main__':
    parser=argparse.ArgumentParser();parser.add_argument('--manifest',type=Path,default=DEFAULT_MANIFEST)
    args=parser.parse_args();before=args.manifest.read_bytes();manifest=json.loads(before)
    add(manifest)
    assert args.manifest.read_bytes()==before,'manifest changed during asset read; retry'
    write_atomic(args.manifest,(json.dumps(manifest,indent='\t')+'\n').encode())
    print('Patrol door MSTT',', '.join(form_id for form_id,_,_ in DOORS))
