"""Package the authored race kit as FNV NIFs, DDS textures and one finish STAT."""
import hashlib
import io
import json
from pathlib import Path
import struct
import subprocess
import time

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter

time.clock = time.perf_counter
from pyffi.formats.nif import NifFormat as N
from bsa_archive import BSAReader
from make_esp import update_metadata, build_esp


ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'assets/work/race-salvage'
SOURCE = ROOT/'assets/source/race-salvage'
MODELS = ROOT/'mod/meshes/drivables/race/salvage'
TEXTURES = ROOT/'mod/textures/drivables/race/salvage'
DATA = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')
FINISH_ID = 0x01000C69


def win(path):return str(path).replace('/mnt/d/','D:/').replace('/','\\')


def texture_maps():
    TEXTURES.mkdir(parents=True,exist_ok=True)
    rgb=Image.open(SOURCE/'salvage_d.png').convert('RGB').resize((1024,1024),Image.Resampling.LANCZOS)
    rgb.save(WORK/'salvage_d.png')
    #derive only fine relief from the albedo; never turn broad painted markings into dents.
    intensity=np.asarray(rgb.convert('L'),dtype=np.float32)/255
    detail=gaussian_filter(intensity,.8)-gaussian_filter(intensity,5)
    dy,dx=np.gradient(detail)
    vectors=np.stack((-dx*1.6,dy*1.6,np.ones_like(dx)),axis=2)
    vectors/=np.linalg.norm(vectors,axis=2,keepdims=True)
    normal=np.uint8(np.clip((vectors*.5+.5)*255+.5,0,255))
    alpha=np.full((1024,1024,1),35,dtype=np.uint8)
    Image.fromarray(np.concatenate((normal,alpha),axis=2)).save(WORK/'salvage_n.png')
    texconv='/mnt/d/plugins/concrete-barriers-fnv/tools/vendor/texconv.exe'
    for suffix,fmt in [('d','BC1_UNORM'),('n','BC3_UNORM')]:
        subprocess.run([texconv,'-nologo','-y','-dx9','-m','0','-f',fmt,'-sepalpha',
            '-o',win(TEXTURES),win(WORK/f'salvage_{suffix}.png')],check=True)


def read(raw):
    data=N.Data();data.read(io.BytesIO(raw));return data


def export(item,colour,template,unlit):
    data=read(template)
    root=data.roots[0]
    root.name=b'DrvSalvageRace'
    root.num_children=0;root.children.update_size()
    if not item['native']:
        root.collision_object=None
        root.num_extra_data_list=0;root.extra_data_list.update_size()
    template_data=read(template)
    shader=next(b for b in template_data.get_global_iterator() if isinstance(b,N.BSShaderPPLightingProperty))
    for part in item['meshes']:
        shape=N.NiTriShape();geom=N.NiTriShapeData()
        shape.name=b'CagedLamps' if part['glow'] else b'SalvagedSteel'
        shape.flags=14;shape.data=geom
        geom.num_vertices=len(part['vertices'])
        assert geom.num_vertices<65536
        geom.has_vertices=True;geom.has_normals=True
        geom.num_uv_sets=geom.bs_num_uv_sets=1
        geom.vertices.update_size();geom.normals.update_size();geom.uv_sets.update_size()
        for i,(v,n,uv) in enumerate(zip(part['vertices'],part['normals'],part['uv'])):
            for axis,value in zip('xyz',v):setattr(geom.vertices[i],axis,value)
            for axis,value in zip('xyz',n):setattr(geom.normals[i],axis,value)
            geom.uv_sets[0][i].u,geom.uv_sets[0][i].v=uv
        geom.set_triangles(part['faces'])
        geom.update_center_radius()
        material=N.NiMaterialProperty()
        material.alpha=1;material.glossiness=12;material.emit_multi=1
        material.diffuse_color.r=material.diffuse_color.g=material.diffuse_color.b=1
        material.ambient_color.r=material.ambient_color.g=material.ambient_color.b=1
        if part['glow']:
            prop=unlit
            prop.shader_flags.sf_vertex_alpha=False
            prop.shader_flags_2.sf_2_vertex_colors=True
            geom.has_vertex_colors=True;geom.vertex_colors.update_size()
            for c in geom.vertex_colors:c.r,c.g,c.b,c.a=(*colour,1)
            material.emissive_color.r=material.emissive_color.g=material.emissive_color.b=1
        else:
            prop=shader
            prop.texture_set.textures[0]=b'textures\\drivables\\race\\salvage\\salvage_d.dds'
            prop.texture_set.textures[1]=b'textures\\drivables\\race\\salvage\\salvage_n.dds'
            material.specular_color.r=material.specular_color.g=material.specular_color.b=.18
            shape.update_tangent_space()
        shape.add_property(material);shape.add_property(prop)
        root.add_child(shape)
    suffix='' if item['finish'] else ('_green' if colour[1]>.7 else '_amber')
    path=MODELS/(item['name']+suffix+'.nif')
    with path.open('wb') as stream:data.write(stream)
    return path


def add_finish_record(bounds):
    path=ROOT/'tools/esp_manifest.json'
    before=path.read_text();manifest=json.loads(before)
    group=next(g for g in manifest['groups'] if g['signature']=='STAT')
    record=dict(signature='STAT',form_id=f'{FINISH_ID:08X}',flags='00000000',revision='00000000',version=15,unknown=0,
        subrecords=[dict(type='EDID',text='DrvSalvageCopyFinish\0'),
            dict(type='OBND',hex=struct.pack('<6h',*map(int,np.floor(bounds[0])),*map(int,np.ceil(bounds[1]))).hex()),
            dict(type='MODL',text='drivables\\race\\salvage\\finish_copy.nif\0')])
    previous=next((r for g in manifest['groups'] for r in g.get('records',[]) if r['form_id']==record['form_id']),None)
    if previous:
        assert previous['subrecords'][0]==record['subrecords'][0],'finish form id already owned'
        group['records'].remove(previous)
    group['records'].append(record)
    update_metadata(manifest)
    assert path.read_text()==before,'manifest changed during build'
    path.write_text(json.dumps(manifest,indent='\t')+'\n')
    (ROOT/'dist/New Vegas Drivables.esm').write_bytes(build_esp(manifest))


def main():
    MODELS.mkdir(parents=True,exist_ok=True)
    texture_maps()
    archive=BSAReader(str(DATA/'Fallout - Meshes.bsa'))
    template=archive.extract('meshes/clutter/trackFlag.NIF')
    old=read((Path('/mnt/d/Modding/VNV/mods/Ivanpah Raceway/meshes/Drivables/IvanpahRaceway/Race/amber.nif')).read_bytes())
    unlit=next(b for b in old.get_global_iterator() if isinstance(b,N.BSShaderNoLightingProperty))
    rows=[]
    for item in json.loads((WORK/'geometry.json').read_text()):
        variants=[(.98,.47,.065)] if item['finish'] else [(.98,.47,.065),(.075,.90,.24)]
        for colour in variants:
            path=export(item,colour,template,unlit)
            data=read(path.read_bytes())
            vertices=np.concatenate([p['vertices'] for p in item['meshes']])
            bounds=[vertices.min(axis=0).tolist(),vertices.max(axis=0).tolist()]
            rows.append(dict(file=str(path.relative_to(ROOT)),sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                triangles=sum(len(p['faces']) for p in item['meshes']),shapes=len(item['meshes']),bounds=bounds,
                gate_half_width=item['half_width'],retains_vanilla_collision=item['native']))
            if item['native']:
                original=read(template).roots[0].collision_object.body.get_hash()
                assert data.roots[0].collision_object.body.get_hash()==original,'finish collision changed'
                add_finish_record(bounds)
            else:assert not any(type(b).__name__.startswith('bhk') for b in data.get_global_iterator())
            print(path.name,rows[-1]['triangles'],'triangles',flush=True)
    (WORK/'manifest.json').write_text(json.dumps(dict(models=rows,finish_form=f'{FINISH_ID:08X}'),indent=2)+'\n')


if __name__=='__main__':main()
