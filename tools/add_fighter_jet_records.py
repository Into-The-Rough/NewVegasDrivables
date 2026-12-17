"""Add the vanilla fighter rig and its dedicated 30 mm cannon without changing the exhibit."""
import json,math,struct
from copy import deepcopy
from pathlib import Path
from make_esp import manifest_records,manifest_blob_records,update_metadata,build_esp,write_atomic
from build_vertibird_hardpoints import donors,field,set_field,clone
from add_world_distribution import reference

ROOT=Path(__file__).resolve().parents[1]
HULL,HULK,GEAR,REF,GUN,PROJECTILE=range(0x01000DA0,0x01000DA6)
#long nellis strip ahead of the b-29, 205 right of its centreline where all three wheel tracks miss the craters, pointing along the runway
POSE=(38759.4,134563.2,4350.0,0.0,0.0,math.radians(25)-math.pi/2)


def main():
    path=ROOT/'tools/esp_manifest.json';manifest=json.loads(path.read_text())
    assert build_esp(manifest)==(ROOT/'dist/New Vegas Drivables.esm').read_bytes(),'export the current ESP before adding records'
    existing={int(r['form_id'],16):r for r in manifest_records(manifest)}
    blobs={fid for _,fid in manifest_blob_records(manifest)}
    report=json.loads((ROOT/'mod/meshes/drivables/fighter_jet/build_report.json').read_text())
    gear=json.loads((ROOT/'mod/meshes/drivables/fighter_jet/gear_collision_report.json').read_text())
    added=[]
    for fid,edid,title,mesh,sig,bounds in [
        (HULL,'DrvFighterJet','Fighter Jet','fighter_jet_onebody.nif','CONT',report['bounds']),
        (HULK,'DrvFighterJetHulk','Fighter Jet Wreck','fighter_jet_wreck.nif','CONT',report['bounds']),
        (GEAR,'DrvFighterJetGearCollision','','fighter_jet_gear_collision.nif','MSTT',gear['bounds'])]:
        rec=clone(existing[0x01000C1B if sig=='CONT' else 0x01000C1E],fid,edid)
        rec['subrecords']=[{'type':'EDID','text':edid+'\0'},
            {'type':'OBND','hex':struct.pack('<6h',*bounds).hex()},
            {'type':'MODL','text':'drivables\\fighter_jet\\'+mesh+'\0'},
            {'type':'DATA','hex':'0000000000' if sig=='CONT' else '00'}]
        if title:rec['subrecords'].insert(2,{'type':'FULL','text':title+'\0'})
        added.append(rec)
    vanilla=donors();weapon=clone(vanilla[0x433F],GUN,'DrvFighterJet30mmCannon')
    set_field(weapon,'FULL',b'30 mm Rotary Cannon\0')
    dnam=bytearray(field(weapon,'DNAM'));donor_proj=struct.unpack_from('<I',dnam,36)[0]
    dnam[12]|=0xA0
    struct.pack_into('<ff',dnam,16,0,0);struct.pack_into('<I',dnam,36,PROJECTILE)
    dnam[42]=1
    set_field(weapon,'DNAM',dnam)
    data=bytearray(field(weapon,'DATA'));struct.pack_into('<h',data,12,30);set_field(weapon,'DATA',data)
    weapon['subrecords']=[s for s in weapon['subrecords'] if s['type'] not in ('SCRI','NNAM','SNAM','XNAM','NAM7','TNAM','UNAM')]
    inam=next(i for i,s in enumerate(weapon['subrecords']) if s['type']=='INAM')
    weapon['subrecords'].insert(inam,{'type':'NNAM','text':'ProjectileNode\0'})
    projectile=clone(vanilla[donor_proj],PROJECTILE,'DrvFighterJet30mmProjectile')
    data=bytearray(field(projectile,'DATA'));assert len(data)==84
    struct.pack_into('<fff',data,4,0,63000,70000)
    struct.pack_into('<I',data,64,GUN);set_field(projectile,'DATA',data)
    added.extend([weapon,projectile])
    for rec in added:
        fid=int(rec['form_id'],16)
        assert fid not in blobs
        assert fid not in existing or existing[fid].get('editor_id')==rec['editor_id']
        group=next(g for g in manifest['groups'] if g['signature']==rec['signature'])
        group['records'][:]=[r for r in group['records'] if r['form_id']!=rec['form_id']]+[rec]
    edid='DrvNellisFighterJetREF'
    assert REF not in existing or existing[REF].get('editor_id')==edid
    persistent=existing[0x000846EA]['children'][0]['groups'][0]['records']
    placed=reference(REF,edid,HULL,POSE)
    placed["flags"]="00000400"
    persistent[:]=[r for r in persistent if int(r['form_id'],16)!=REF]+[placed]
    after={int(r['form_id'],16):r for r in manifest_records(manifest)}
    ours={HULL,HULK,GEAR,REF,GUN,PROJECTILE,0x000846EA}
    for fid,rec in existing.items():
        if fid not in ours:assert after[fid]==rec,hex(fid)
    update_metadata(manifest)
    write_atomic(path,(json.dumps(manifest,indent='\t')+'\n').encode())
    write_atomic(ROOT/'dist/New Vegas Drivables.esm',build_esp(manifest))
    print('fighter jet records DA0–DA5; Nellis apron; vanilla exhibit unchanged')

if __name__=='__main__':main()
