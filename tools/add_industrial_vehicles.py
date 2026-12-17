#!/usr/bin/env python3
"""Author repairable original machines and the optional Long 15 patch."""
import argparse
from copy import deepcopy
import json
import math
from pathlib import Path
import struct
import sys
import numpy as np
from scipy.spatial.transform import Rotation
from make_esp import build_esp, manifest_records, manifest_blob_records, update_metadata, write_atomic, value_bytes
from add_world_distribution import reference, sub

ROOT = Path(__file__).resolve().parents[1]
GAME = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')
LONG15 = Path('/mnt/d/Modding/VNV/mods/Long 15 - NCR Expansion/Long15Reloaded.esm')
MANIFEST = ROOT / 'tools/esp_manifest.json'
PATCH = ROOT / 'optional/Long15/New Vegas Drivables - Long15.esp'
SITES = (
    ('ElDoradoCleaner', 0x157C91, None),
    ('QuarryNorthLoader', 0xE73A7, 0xE73A6),
    ('QuarryWestLoader', 0xE791A, 0xE791B),
    ('QuarrySouthLoader', 0xE791C, 0xE791D),
    ('SloanEastLoader', 0xE7442, 0xE7443),
    ('HeliosEastLoader', 0xE7463, 0xE7464),
    ('GypsumLoader', 0x12B677, 0x12B676),
)
LONG_SITES = (('Long15ConstructionLoader', 0x6002A50, 0x6002A51), ('Long15JunkyardLoader', 0x60078EB, 0x60078EA))
CLEANER_POSE = (33089.37890625, 16970.365234375, 4630.3525390625, 0.0680818036198616, 0.0560966283082962, 1.5407644510269165)


def group(fid, kind, **children):
    return {'header_hex': struct.pack('<4I', fid, kind, 0, 0).hex(), **children}


def top(signature, records):
    return {'signature': signature, 'header_hex': (signature.encode() + bytes(12)).hex(), 'records': records}


def native(plugin, fid):
    record, subs = plugin.read_record(fid)
    return dict(signature=record.type, form_id=f'{fid:08X}', flags=f'{record.flags & ~0x40000:08X}', revision='00000000',
                version=15, unknown=0, subrecords=[sub(s.type, s.data) for s in subs if s.type != 'OFST'])


def replace(record, signature, data):
    subs = record['subrecords']
    entry = sub(signature, data)
    for i, s in enumerate(subs):
        if s['type'] == signature:
            subs[i] = entry
            subs[i + 1:] = [x for x in subs[i + 1:] if x['type'] != signature]
            return
    if record.get('signature') == 'REFR' and signature == 'XESP':
        for i, s in enumerate(subs):
            if s['type'] in ('XSCL', 'DATA'):
                subs.insert(i, entry)
                return
    subs.append(entry)


def pose(record):
    return struct.unpack('<6f', next(value_bytes(s) for s in record['subrecords'] if s['type'] == 'DATA'))


def runtime_pose(original, translation, position=None):
    #native reference Euler angles invert the nif column-vector rotation convention
    rotation = Rotation.from_euler('XYZ', -np.asarray(original[3:])).as_matrix()
    source_to_runtime = np.diag([-1., -1., 1.])
    authored_rotation = rotation @ source_to_runtime
    origin = np.asarray(position if position is not None else original[:3]) - authored_rotation @ np.asarray(translation)
    angles = -Rotation.from_matrix(authored_rotation).as_euler('XYZ')
    return (*origin, *angles)


def add_sites(plugin, sites, prefix, activator_prefix, persistent, originals_prefix=None):
    def remap(fid):
        return (originals_prefix | (fid & 0xFFFFFF)) if originals_prefix is not None else fid
    for i, (name, cabin, base) in enumerate(sites):
        live = prefix | (0x800 + 2*i if originals_prefix is not None else 0xD50 + 2*i)
        parent = live + 1
        source = native(plugin, cabin)
        if not base:
            replace(source, 'DATA', struct.pack('<6f', *CLEANER_POSE))
        source_pose = pose(source)
        crawler = native(plugin, base) if base else None
        base_pose = pose(crawler) if crawler else None
        authored_pose = runtime_pose(source_pose, [0,0,69.77627563] if base else [0,-0.4608306885,44.1837043762], base_pose[:3] if base else None)
        persistent.extend([
            reference(parent, 'Drv' + name + 'Enable', 0x34, authored_pose),
            reference(live, 'Drv' + name + 'REF', activator_prefix | (0xD42 if base else 0xD40), authored_pose, parent),
        ])
        source['form_id'] = f'{remap(cabin):08X}'
        source['flags'] = f'{int(source["flags"],16) | 0x400:08X}'
        replace(source, 'NAME', struct.pack('<I', activator_prefix | (0xD49 if base else 0xD48)))
        replace(source, 'XESP', struct.pack('<II', parent, 1))
        persistent.append(source)
        if crawler:
            crawler['form_id'] = f'{remap(base):08X}'
            crawler['flags'] = f'{int(crawler["flags"],16) | 0x400:08X}'
            replace(crawler, 'XESP', struct.pack('<II', parent, 1))
            persistent.append(crawler)


def model_bounds(folder, hulk=False):
    report = json.loads((ROOT / f'assets/work/{folder}/build_report.json').read_text())
    bounds = report.get('hulk_bounds' if hulk else 'game_bounds')
    if bounds is None:
        bounds = dict(minimum=report['bounds'][0], maximum=report['bounds'][1])
    return [math.floor(v) for v in bounds['minimum']] + [math.ceil(v) for v in bounds['maximum']]


def records(manifest, esm):
    existing = {int(r['form_id'],16): r for r in manifest_records(manifest)}
    groups = {g['signature']: g['records'] for g in manifest['groups']}
    def put(record):
        fid = int(record['form_id'],16)
        if fid in existing and existing[fid].get('editor_id') != record.get('editor_id'):
            raise ValueError(f'occupied industrial id {fid:08X}')
        target = groups[record['signature']]
        target[:] = [r for r in target if int(r['form_id'],16) != fid]
        target.append(record)
    for local, folder, title in [(0xD40,'street_cleaner','Street Cleaner'), (0xD42,'bucket_loader','Bucket Loader')]:
        for hulk in (False,True):
            edid = 'Drv' + title.replace(' ','') + ('Hulk' if hulk else '')
            record = deepcopy(existing[0x1000C67 if hulk else 0x1000C66])
            record.update(form_id=f'{0x1000000 | local + hulk:08X}', editor_id=edid)
            record['subrecords'] = [sub('EDID', (edid+'\0').encode()), sub('OBND',struct.pack('<6h',*model_bounds(folder,hulk))),
                sub('FULL',(title+(' Wreck' if hulk else '')+'\0').encode()),
                sub('MODL',f'drivables\\{folder}\\{folder}_{"hulk" if hulk else "onebody"}.nif\0'.encode()),
                *[deepcopy(s) for s in record['subrecords'] if s['type']=='DATA']]
            put(record)
    for local, sourceid, edid, title in [(0xD48,0x20058,'DrvStreetCleanerUnrepaired','Street Cleaner'), (0xD49,0xE67C7,'DrvBucketLoaderUnrepaired','Bucket Loader')]:
        source = native(esm, sourceid)
        obnd = [s for s in source['subrecords'] if s['type'] == 'OBND']
        modl = [s for s in source['subrecords'] if s['type'] == 'MODL']
        record = dict(signature='ACTI',form_id=f'{0x1000000|local:08X}',editor_id=edid,flags='00000000',revision='00000000',version=15,unknown=0,
            subrecords=[sub('EDID',(edid+'\0').encode()),*obnd,sub('FULL',(title+'\0').encode()),*modl,sub('XATO',b'Inspect\0')])
        put(record)
    for local, title, model in [(0xD4A,'StreetCleaner','drivables\\street_cleaner\\SpecialIdle_DrvStreetCleaner.kf'), (0xD4B,'BucketLoader','drivables\\bucket_loader\\SpecialIdle_DrvBucketLoader.kf')]:
        record = deepcopy(existing[0x1000B2B])
        record.update(form_id=f'{0x1000000|local:08X}',editor_id='Drv'+title+'BodyIdle')
        replace(record,'EDID',('Drv'+title+'BodyIdle\0').encode())
        replace(record,'MODL',(model+'\0').encode())
        put(record)
    occupied = {fid for _,fid in manifest_blob_records(manifest)}
    wanted = set(range(0x1000D40,0x1000D5E)) | {c for _,c,b in SITES} | {b for _,c,b in SITES if b}
    if occupied & wanted: raise ValueError('industrial IDs collide with a world blob')
    persistent = existing[0x846EA]['children'][0]['groups'][0]['records']
    persistent[:] = [r for r in persistent if int(r['form_id'],16) not in wanted]
    add_sites(esm,SITES,0x1000000,0x1000000,persistent)
    update_metadata(manifest)


def long_patch(plugin):
    world = native(plugin,0x6000BF8)
    #these world fields are all FalloutNV forms; refuse silently copying a DLC/local link
    for s in world['subrecords']:
        if s['type'] in ('CNAM','NAM2','NAM3','INAM'):
            assert struct.unpack('<I',value_bytes(s))[0] >> 24 == 0
    world['form_id'] = '01000BF8'
    persistent_id = next(fid for fid in plugin.worldspace_cells[0x6000BF8] if plugin.records[fid].flags & 0x400)
    cell = native(plugin,persistent_id)
    cell_id = 0x1000000 | (persistent_id & 0xFFFFFF)
    cell['form_id'] = f'{cell_id:08X}'
    placements = []
    add_sites(plugin,LONG_SITES,0x3000000,0x2000000,placements,0x1000000)
    cell['children'] = [group(cell_id,6,records=[],groups=[group(cell_id,8,records=placements)])]
    world['children'] = [group(0x1000BF8,1,records=[cell])]
    header = dict(signature='TES4',form_id='00000000',flags='00000000',revision='00000000',version=15,unknown=0,
        subrecords=[sub('HEDR',struct.pack('<fII',1.34,0,0x804)),sub('CNAM',b'Into The Rough\0')])
    for name in ('FalloutNV.esm','Long15Reloaded.esm','New Vegas Drivables.esm'):
        header['subrecords'].extend([sub('MAST',(name+'\0').encode()),sub('DATA',bytes(8))])
    result = {'format':'DrivablesNVSE ESP manifest v1','record_count':0,'header':header,'groups':[top('WRLD',[world])]}
    update_metadata(result)
    return result


def main():
    args = argparse.ArgumentParser()
    args.add_argument('--check',action='store_true')
    options = args.parse_args()
    sys.path.insert(0,'/mnt/d/plugins/esp-mcp-server')
    from espfmt.parser import PluginFile
    manifest = json.loads(MANIFEST.read_text())
    records(manifest,PluginFile(str(GAME/'FalloutNV.esm')))
    patch = long_patch(PluginFile(str(LONG15)))
    outputs = {MANIFEST:(json.dumps(manifest,indent='\t')+'\n').encode(), ROOT/'dist/New Vegas Drivables.esm':build_esp(manifest),
        ROOT/'tools/industrial_long15_manifest.json':(json.dumps(patch,indent='\t')+'\n').encode(), PATCH:build_esp(patch)}
    for path,data in outputs.items():
        if options.check:
            assert path.read_bytes()==data, str(path)+' needs rebuilding'
        else:
            path.parent.mkdir(parents=True,exist_ok=True)
            write_atomic(path,data)
    print('industrial vehicles: 1 cleaner, 6 Mojave loaders, 2 optional Long 15 loaders')


if __name__ == '__main__': main()
