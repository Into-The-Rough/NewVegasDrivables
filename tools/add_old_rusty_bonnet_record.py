#!/usr/bin/env python3
"""Add the matching Old Rusty bonnet debris without replacing other records."""

import argparse
import copy
import json
import math
import struct
from pathlib import Path
from build_old_rusty_bonnet import PROP, PROP_LOW
from build_vehicle_onebody import load
from make_esp import DEFAULT_MANIFEST, manifest_records, update_metadata, write_atomic

FORM_ID=f'{0x01000000|PROP_LOW:08X}'


def add(manifest):
    records=list(manifest_records(manifest))
    record=copy.deepcopy(next(r for r in records if r.get('editor_id')=='DrvHighwaymanBonnet'))
    prop=load(PROP)
    points=[v for s in prop.roots[0].children for v in s.data.vertices]
    bounds=[math.floor(min(getattr(v,a) for v in points)) for a in 'xyz']
    bounds += [math.ceil(max(getattr(v,a) for v in points)) for a in 'xyz']
    record.update(form_id=FORM_ID,editor_id='DrvOldRustyBonnet')
    record['subrecords']=[{'type':'EDID','text':'DrvOldRustyBonnet\0'},
        {'type':'OBND','hex':struct.pack('<6h',*bounds).hex()},
        {'type':'MODL','text':'drivables\\old_rusty_car\\old_rusty_car_bonnetprop.nif\0'},
        {'type':'DATA','text':'\0'}]
    existing=next((r for r in records if r['form_id']==FORM_ID),None)
    if existing:
        assert existing.get('editor_id')==record['editor_id'], 'bonnet FormID already owned'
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
    assert args.manifest.read_bytes()==before, 'manifest changed during asset read; retry'
    write_atomic(args.manifest,(json.dumps(manifest,indent='\t')+'\n').encode())
    print('Old Rusty bonnet MSTT',FORM_ID)
