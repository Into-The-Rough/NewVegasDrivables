#!/usr/bin/env python3
"""Install generated pilot data and its four persistent exterior markers."""
import argparse
import configparser
import hashlib
import json
import shutil
import struct
from pathlib import Path

from make_esp import manifest_records, manifest_blob_records, update_metadata, build_esp, write_atomic

ROOT = Path(__file__).resolve().parents[1]


def main(source):
    report=json.loads(source.read_text())
    if report['world'] != 'falloutnv.esm:0DA726':
        raise ValueError('this content installer is for the Novac-188 pilot')
    manifest_path=ROOT/'tools/esp_manifest.json'
    manifest=json.loads(manifest_path.read_text())
    records=list(manifest_records(manifest))
    existing={r.get('editor_id'):r for r in records}
    ids=[int(r['form_id'],16) for r in records]+[fid for _,fid in manifest_blob_records(manifest)]
    next_id=max(fid for fid in ids if fid>>24==1)+1
    world_cell=next(r for r in records if int(r['form_id'],16)==0x000846EA)
    persistent=world_cell['children'][0]['groups'][0]['records']
    config=configparser.ConfigParser();config.optionxform=str
    config['Trip']={'sQuest':f"New Vegas Drivables.esm:{int(existing['DrvBicycleJourney']['form_id'],16)&0xFFFFFF:06X}",
                    'sWorld':'FalloutNV.esm:0DA726','iRevision':'2','bApproved':'0'}
    for i,name in enumerate(('Novac','188')):
        config[name]={'iStopSeconds':'90'}
        for kind in ('parking','activity'):
            edid=f'DrvJourney{name}{kind.title()}'
            old=existing.get(edid)
            fid=int(old['form_id'],16) if old else next_id
            if not old:next_id+=1
            point=report[kind][i]
            record=dict(signature='REFR',form_id=f'{fid:08X}',editor_id=edid,flags='00000400',revision='00000000',version=15,unknown=0,
                        subrecords=[dict(type='EDID',text=edid+'\0'),dict(type='NAME',hex=struct.pack('<I',0x34).hex()),
                                    dict(type='DATA',hex=struct.pack('<6f',*point,0,0,0).hex())])
            persistent[:]=[r for r in persistent if int(r['form_id'],16)!=fid]
            persistent.append(record)
            config[name]['s'+kind.title()]=f'New Vegas Drivables.esm:{fid&0xFFFFFF:06X}'
    target=ROOT/'config/drivables/journeys'
    for direction,item in enumerate(report['files']):
        path=source.parent/item['name']
        if hashlib.sha256(path.read_bytes()).hexdigest()!=item['sha256']:
            raise ValueError('generated route changed after its report')
        shutil.copyfile(path,target/f'novac188-auto-{direction}.txt')
    with (target/'novac188-auto.ini').open('w') as stream:
        stream.write(';generated pilot content; enable/disable journeys in DrivablesTraffic.ini\n;manual pilot until gameplay acceptance: DrvStartEncounter DrvBicycleJourney\n')
        config.write(stream,space_around_delimiters=False)
    update_metadata(manifest)
    write_atomic(manifest_path,(json.dumps(manifest,indent='\t')+'\n').encode())
    write_atomic(ROOT/'dist/New Vegas Drivables.esm',build_esp(manifest))
    shutil.copyfile(source,ROOT/'docs/evidence/novac188-generated-20261016.json')
    print(dict(config['Novac']),dict(config['188']))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('report',type=Path)
    main(parser.parse_args().report)
