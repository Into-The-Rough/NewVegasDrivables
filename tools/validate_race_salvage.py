"""Check the packaged FNV geometry, scoring clearance, collision and ESP delta."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess

import numpy as np
from build_race_salvage import ROOT, DATA, MODELS, TEXTURES, read, N
from bsa_archive import BSAReader
from make_esp import build_esp, build_record, manifest_records


def shapes(data):
    return [b for b in data.get_global_iterator() if isinstance(b,N.NiTriShape)]


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--baseline',default='5be463eb')
    parser.add_argument('--deployed',action='store_true')
    args=parser.parse_args()
    manifest=json.loads((ROOT/'assets/work/race-salvage/manifest.json').read_text())
    archive=BSAReader(str(DATA/'Fallout - Meshes.bsa'))
    vanilla=read(archive.extract('meshes/clutter/trackFlag.NIF'))
    collision=vanilla.roots[0].collision_object.body.get_hash()
    textures=[BSAReader(str(DATA/('Fallout - '+name+'.bsa'))) for name in ('Textures','Textures2')]
    assert len(manifest['models'])==len(list(MODELS.glob('*.nif')))==9
    for row in manifest['models']:
        path=ROOT/row['file'];raw=path.read_bytes();data=read(raw)
        assert hashlib.sha256(raw).hexdigest()==row['sha256'],path
        assert (data.version,data.user_version,data.user_version_2)==(0x14020007,11,34),path
        assert len(shapes(data))==2
        assert not any(isinstance(b,N.NiAlphaProperty) for b in data.get_global_iterator())
        if row['retains_vanilla_collision']:
            assert data.roots[0].collision_object.body.get_hash()==collision
        else:
            assert not any(type(b).__name__.startswith('bhk') for b in data.get_global_iterator())
        triangles=0
        for shape in shapes(data):
            geom=shape.data
            v=np.array([[p.x,p.y,p.z] for p in geom.vertices])
            n=np.array([[p.x,p.y,p.z] for p in geom.normals])
            uv=np.array([[p.u,p.v] for p in geom.uv_sets[0]])
            faces=np.array(geom.get_triangles())
            assert len(v)<65536 and faces.min()>=0 and faces.max()<len(v)
            assert np.isfinite(v).all() and np.isfinite(n).all() and np.isfinite(uv).all()
            assert np.allclose(np.linalg.norm(n,axis=1),1,atol=1e-4)
            assert uv.min()>=0 and uv.max()<=1
            tri=v[faces];normal=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0])
            area=np.linalg.norm(normal,axis=1)
            assert area.min()>1e-9,(path,'degenerate triangle')
            dots=np.sum(normal[:,None,:]/area[:,None,None]*n[faces],axis=2)
            assert dots.min()>.65,(path,'normal disagrees with winding',dots.min())
            #check each disconnected solid, not just agreement between normals and reversed winding.
            parents={tuple(p):tuple(p) for p in v}
            def root(p):
                while parents[p]!=p:
                    parents[p]=parents[parents[p]];p=parents[p]
                return p
            for t in tri:
                a=root(tuple(t[0]))
                for p in t[1:]:parents[root(tuple(p))]=a
            volumes={}
            for t,volume in zip(tri,np.einsum('ij,ij->i',tri[:,0],np.cross(tri[:,1],tri[:,2]))/6):
                key=root(tuple(t[0]));volumes[key]=volumes.get(key,0)+volume
            assert min(volumes.values())>0,(path,'inward solid',min(volumes.values()))
            axis=1 if row['retains_vanilla_collision'] else 0
            across=tri[:,:,axis]-(.497757 if axis==1 else 0)
            beam=267.576996 if axis==1 else 400
            below=np.max(tri[:,:,2],axis=1)<beam-4 if path.stem.startswith('finish') else np.ones(len(tri),bool)
            outside=(across.min(axis=1)>=row['gate_half_width']) | (across.max(axis=1)<=-row['gate_half_width'])
            assert outside[below].all(),(path,'solid intrudes into scoring corridor')
            for prop in shape.properties:
                paths=list(prop.texture_set.textures) if isinstance(prop,N.BSShaderPPLightingProperty) else [prop.file_name] if isinstance(prop,N.BSShaderNoLightingProperty) else []
                for texture in paths:
                    if not texture:continue
                    tex=texture.decode().replace('\\','/')
                    assert (ROOT/'mod'/tex).exists() or any(a.has_file(tex) for a in textures),tex
            if shape.name==b'SalvagedSteel':
                assert len(geom.tangents)==len(v) and len(geom.bitangents)==len(v)
            triangles+=len(faces)
        assert triangles==row['triangles']
        print(path.name,triangles,'triangles; clearance, normals, materials and collision passed',flush=True)
    for width in (400,440,900):
        amber=shapes(read((MODELS/f'gate_{width}_amber.nif').read_bytes()))
        green=shapes(read((MODELS/f'gate_{width}_green.nif').read_bytes()))
        for a,g in zip(amber,green):
            assert a.data.get_triangles()==g.data.get_triangles()
            assert [v.as_tuple() for v in a.data.vertices]==[v.as_tuple() for v in g.data.vertices]
            assert [v.as_tuple() for v in a.data.normals]==[v.as_tuple() for v in g.data.normals]
    for file,fourcc in [('salvage_d.dds',b'DXT1'),('salvage_n.dds',b'DXT5')]:
        raw=(TEXTURES/file).read_bytes()
        assert raw[:4]==b'DDS ' and struct.unpack_from('<II',raw,12)==(1024,1024)
        assert struct.unpack_from('<I',raw,28)[0]==11 and raw[84:88]==fourcc
    current=json.loads((ROOT/'tools/esp_manifest.json').read_text())
    old=json.loads(subprocess.check_output(['git','show',args.baseline+':tools/esp_manifest.json'],cwd=ROOT))
    old_records={r['form_id']:build_record(r) for r in manifest_records(old)}
    new_records={r['form_id']:build_record(r) for r in manifest_records(current)}
    assert set(new_records)-set(old_records)=={'01000C69'}
    assert all(new_records.get(k)==v for k,v in old_records.items())
    assert (ROOT/'dist/New Vegas Drivables.esm').read_bytes()==build_esp(current)
    for asset in json.loads((ROOT/'docs/race-assets/manifest.json').read_text())['assets']:
        source=asset['source']
        if '.bsa' in source.lower():continue
        path=Path(source.replace('D:\\','/mnt/d/').replace('\\','/'))
        assert hashlib.sha256(path.read_bytes()).hexdigest()==asset['sha256'],path
    if args.deployed:
        installed=Path('/mnt/d/Modding/VNV/mods/New Vegas Drivables')
        files=[(ROOT/row['file'],installed/Path(row['file']).relative_to('mod')) for row in manifest['models']]
        files += [(path,installed/path.relative_to(ROOT/'mod')) for path in TEXTURES.glob('*.dds')]
        files += [(ROOT/'dist/New Vegas Drivables.esm',installed/'New Vegas Drivables.esm')]
        files += [(ROOT/'mod/config/DrivablesRaceAssets.ini',installed/'config/DrivablesRaceAssets.ini')]
        files += [(ROOT/'Release'/('NewVegasDrivables.'+ext),installed/'NVSE/Plugins'/('NewVegasDrivables.'+ext)) for ext in ('dll','pdb')]
        for source,target in files:assert source.read_bytes()==target.read_bytes(),target
        print('all 15 deployment files match the release/package outputs')
    print('amber/green geometry identical; DDS mipchains valid; only one new ESP record; source submod meshes unchanged')


if __name__=='__main__':main()
