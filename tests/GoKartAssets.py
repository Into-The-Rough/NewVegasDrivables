"""Check the eight race karts against the shared runtime asset contracts."""
import configparser
import hashlib
import json
import math
import os
import sys
import wave
from pathlib import Path
if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable,[sys.executable]+sys.argv,dict(os.environ,PYTHONHASHSEED='0'))
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'))
from pyffi.formats.nif import NifFormat
from build_vehicle_onebody import load,world_map,transform_point
from validate_hotrod_wheel_lighting import validate_shape
from make_go_kart_textures import COLOURS
from add_formula_records import walk_records
from make_esp import build_esp


def main():
    pack=ROOT/'mod/config/NewVegasDrivables/addons/racing.karts'
    config=configparser.ConfigParser(interpolation=None);config.optionxform=str;config.read(pack/'vehicles.ini')
    manifest=json.loads((ROOT/'tools/esp_manifest.json').read_text())
    assert build_esp(manifest)==(ROOT/'dist/New Vegas Drivables.esm').read_bytes()
    records={r['editor_id']:r for g in manifest['groups'] for r in walk_records(g) if r.get('editor_id')}
    common=None;results={}
    for i,colour in enumerate(COLOURS):
        profile=dict(config['Vehicle '+colour]);form=profile.pop('sForm');profile.pop('sPrompt')
        assert form==f'New Vegas Drivables.esm|{0xD00+i:06X}'
        assert common is None or common==profile, 'unequal race tune';common=profile
        assert profile['sClass']=='Go-kart' and profile['bBoost']=='1' and profile['bFuel']=='0'
        record=records['DrvGoKart'+colour.capitalize()]
        assert int(record['form_id'],16)==0x01000D00+i
        model=next(s['text'].rstrip('\0') for s in record['subrecords'] if s['type']=='MODL')
        path=ROOT/'mod/meshes'/model.replace('\\','/')
        data=load(path);root=data.roots[0];blocks=list(data.get_global_iterator())
        nodes={b.name.decode():b for b in root.tree() if getattr(b,'name',None)}
        assert all(name in nodes for name in ['Body','RotControl','SteerFL','SteerFR','HeadlightL','HeadlightR','BrakeLights','ReverseLights'])
        rigid=[b for b in blocks if isinstance(b,NifFormat.bhkRigidBody)]
        assert len(rigid)==1 and abs(rigid[0].mass-float(profile['fMass']))<.001
        for side in ('L','R'):
            assert ('HeadlightCone'+side) in nodes and ('HeadlightGlow'+side) in nodes
            assert ('BrakeLights'+side) in nodes and ('ReverseLights'+side) in nodes
        worlds=world_map(root)
        for wheel in ('WheelFL','WheelFR','WheelRL','WheelRR'):
            node=next(n for n in nodes['RotControl'].tree() if getattr(n,'name',None)==wheel.encode() and isinstance(n,NifFormat.NiNode))
            shape=next(n for n in node.tree() if isinstance(n,NifFormat.NiTriShape) and n.name==wheel.encode())
            result=validate_shape(shape)
            points=[transform_point(worlds[id(shape)],v) for v in shape.data.vertices]
            radius=(max(p[2] for p in points)-min(p[2] for p in points))/2
            axle=wheel[5]
            assert abs(radius-float(profile['wheelRadiusUnit'+axle]))<.01
            assert abs(min(p[2] for p in points))<.01, (colour,wheel,'tyre floats or sinks')
            assert 'TireSmoke'+wheel[5:] in nodes and 'TireDust'+wheel[5:] in nodes
        textures=[t.decode() for b in blocks if isinstance(b,NifFormat.BSShaderTextureSet) for t in b.textures if t]
        textures += [b.file_name.decode() for b in blocks if isinstance(b,NifFormat.NiSourceTexture) and b.file_name]
        assert any('kart_'+colour+'_d.dds' in t for t in textures)
        assert all((ROOT/'mod'/t.replace('\\','/')).is_file() for t in textures)
        results[colour]={'editor_id':record['editor_id'],'form':form,'wheels':4,'mass':rigid[0].mass}
    audio=json.loads((ROOT/'docs/audio/go_kart_manifest.json').read_text())
    for clip in audio['clips']:
        path=ROOT/'mod'/audio['runtime_directory']/clip['file']
        assert hashlib.sha256(path.read_bytes()).hexdigest()==clip['sha256']
        with wave.open(str(path)) as f:assert (f.getnchannels(),f.getsampwidth(),f.getframerate())==(1,2,44100)
    assert 'config.monsterTruck || !_stricmp(config.rideClass, "Go-kart")' in (ROOT/'drivables/ConfigMenu.cpp').read_text()
    output={'passed':True,'colours':results,'audio_files':len(audio['clips'])}
    (ROOT/'assets/work/go_kart/validation_report.json').write_text(json.dumps(output,indent=2)+'\n')
    print('PASS: eight equal race profiles, ESP, wheel radii/ground contact/outward normals/skin winding, tyre FX, lights, collision, textures and kart audio')


if __name__=='__main__':main()
