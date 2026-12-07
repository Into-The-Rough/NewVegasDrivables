"""Build the arena assets and standalone carrier for tools/embed_world.py."""
import argparse
import json
import math
from pathlib import Path
import struct
import subprocess
import sys

import numpy as np

from repconn_arena_geometry import CENTER, HALF_WIDTH, SAMPLES, Circuit, geometry, navigation, tile_origin, tiles, triangles

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'build/repconn_arena'
STAGE = WORK/'stage'
NAME = 'RepconnArena'
FILE = NAME+'.esm'
sys.path.insert(0,str(ROOT.parent/'esp-mcp-server'))
from worldgen import writer
from worldgen.record_ids import body_key
from worldgen.content.objects import encode_refr_body
from espfmt.records import sub, record, grup
from espfmt.parser import PluginFile


def win(path):
    return subprocess.check_output(['wslpath','-w',str(path)]).decode().strip()


def fields(**values):
    return b''.join(sub(k.encode(),v.encode()+b'\0' if isinstance(v,str) else v) for k,v in values.items())


def textures():
    from repconn_arena_materials import build_textures
    return build_textures(STAGE/'textures/drivables/repconn_arena')


class Layout:
    def __init__(self):
        self.refs={}; self.markers={}; self.cell_names={}
        self.persistent_refs=[]; self.base_records=[]
        self.record_ids=({'world':0x01000801,'persistent':0x01000802},0x900)
        self.heights={}
        for gx in range(6):
            for gy in range(6):
                yy,xx=np.mgrid[0:33,0:33]
                x=(gx*32+xx)*128-CENTER[0]; y=(gy*32+yy)*128-CENTER[1]
                rim=np.maximum(np.abs(x)/9200,np.abs(y)/7200)
                self.heights[gx,gy]=(-184+np.maximum(rim-1,0)**2*3200).tolist()
                self.cell_names[gx,gy]=f'RepconnArena{gx}{gy}'

    def terrain_data(self):
        high=max(max(max(r) for r in h) for h in self.heights.values())
        return self.heights,-184.,high,0.,-2000.

    def layers_for_cell(self,gx,gy): return []
    def normals_for_cell(self,gx,gy): return None

    def base(self,fid,kind,edid,model,full=None,bounds=(-600,-600,0,600,600,900)):
        body=fields(EDID=edid,OBND=struct.pack('<6h',*bounds))
        if full: body+=fields(FULL=full)
        body+=fields(MODL=model)
        self.base_records.append((fid,kind,body))

    def ref(self,fid,base,edid,position,yaw=0):
        body=fields(EDID=edid,NAME=struct.pack('<I',base),DATA=struct.pack('<6f',*position,0,0,yaw))
        self.record_ids[0][body_key('REFR',body)]=fid
        self.persistent_refs.append(body)

    def tiles(self,prefix):
        #one static per cell it covers, placed in that cell, so the track loads with the grid around the player
        extents={}
        for mesh in geometry(Circuit()).values():
            for key,(vertices,_,_) in tiles(mesh).items():
                v=np.asarray(vertices)
                lo,hi=extents.get(key,(v.min(axis=0),v.max(axis=0)))
                extents[key]=(np.minimum(lo,v.min(axis=0)),np.maximum(hi,v.max(axis=0)))
        assert len(extents)<=0x40
        for i,key in enumerate(sorted(extents)):
            lo,hi=extents[key]
            base,fid=0x01000860+i,0x010008A0+i
            bounds=tuple(int(math.floor(v)) for v in lo)+tuple(int(math.ceil(v)) for v in hi)
            self.base(base,'STAT','DrvRepconnArenaTrack%d%d'%key,prefix+'repconn_arena_%d%d.nif'%key,bounds=bounds)
            x,y,z=tile_origin(key)
            self.record_ids[0][body_key('REFR',encode_refr_body(base,x,y,z,0.,1.))]=fid
            self.refs.setdefault(key,[]).append((base,x,y,z,0.,1.))
        return sorted(extents)


def world(c):
    from worldgen.race_content import mesh
    layout=Layout()
    cfg=dict(edid=NAME,name='The Repconn Arena',grid_w=6,grid_h=6,seed=811,base=-184,amplitude=0,
             water=False,biomes=False,objects=False,features=False,interiors=False,markers=False,esm=True,
             author='Drivables',description='An undulating, banked figure-eight kart circuit with enclosed borders.')
    prefix='drivables\\repconn_arena\\'
    layout.tiles(prefix)
    for i,(key,color) in enumerate((('amber',(1,.6,.1)),('green',(.2,1,.4)),('finish',(1,1,1)))):
        mesh(STAGE/('meshes/'+prefix.replace('\\','/')+key+'.nif'),color,key=='finish',HALF_WIDTH)
        layout.base(0x01000811+i,'STAT','DrvRepconnArena'+key.title(),prefix+key+'.nif')
    vanilla=PluginFile('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm')
    console=next(dict((s.type,s.data) for s in vanilla.read_record(fid)[1]) for fid in vanilla.type_index['TERM']
                 if any(s.type=='MODL' and s.data.lower()==b'clutter\\consoles\\mainframe01.nif\0'
                        for s in vanilla.read_record(fid)[1]))
    layout.base(0x01000814,'ACTI','DrvRepconnArenaEntry',console['MODL'].rstrip(b'\0').decode(),
                'Enter The Repconn Arena Race')
    rows=['IVR_RACE 2',f'world {FILE} 000801','forms 000811 000812 000813 000814',
          f'track {SAMPLES} {c.length:.6f} {HALF_WIDTH:.1f}','laps 3',
          'player_vehicle New Vegas Drivables.esm 000D00']
    rows += [f'vehicle New Vegas Drivables.esm {0xD00+i:06X}' for i in range(8)]
    #reuse the established neutral race drivers; no new npc or facegen identities
    existing=(ROOT/'mod/config/drivables/races/nuka_cola_speedway.txt').read_text().splitlines()
    rows += [line for line in existing if line.startswith('driver ')]
    rows += ['point '+' '.join(f'{v:.6f}' for v in p+CENTER) for p in c.p[:-1]]
    rows += [f'bank {slope:.9f}' for slope in np.tan(c.bank[:-1])]
    for i in range(16):
        index=i*SAMPLES//16; p=c.p[index]+CENTER; f=c.forward[index]
        rows.append('gate '+' '.join(f'{v:.6f}' for v in (c.s[index],*p,*f,HALF_WIDTH-8)))
        refs=[]
        for variant in range(2):
            fid=0x01000840+i*2+variant
            base=0x01000813 if i==0 and variant==0 else 0x01000811+variant
            layout.ref(fid,base,f'DrvRepconnArenaGate{i:02d}{variant}',p,math.atan2(*f))
            refs.append(fid & 0xFFFFFF)
        rows.append('graphics '+' '.join(f'{fid:06X}' for fid in refs))
    route=STAGE/'config/drivables/races/repconn_arena.txt'
    route.parent.mkdir(parents=True,exist_ok=True); route.write_text('\n'.join(rows)+'\n')
    out=STAGE/FILE; out.write_bytes(writer.build_plugin(cfg,layout=layout))
    from worldgen.build import _extract_navmesh, NAVGEN_EXE
    vertices,faces=triangles(navigation(c)); vertices+=CENTER
    obj=WORK/'navigation.obj'
    obj.write_text('\n'.join(['v '+' '.join(f'{v:.5f}' for v in p) for p in vertices]+
                             ['f '+' '.join(str(v+1) for v in f) for f in faces])+'\n')
    carrier=WORK/'navigation.esp'
    source=PluginFile(str(out)); first=0x01000000|source.hedr_next_object_id
    result=subprocess.run([NAVGEN_EXE,'--write-navm-from-obj',win(out),win(obj),win(carrier),'0x01000801',
                           f'0x{first:08X}','--profile','balanced','--standalone','--json-report',
                           win(WORK/'navmesh-build.json')],capture_output=True,text=True,timeout=600)
    (WORK/'navmesh-build.log').write_text(result.stdout+result.stderr)
    if result.returncode: raise RuntimeError('navigation failed: '+result.stdout[-1000:])
    cells,navi,next_obj=_extract_navmesh(str(carrier))
    out.write_bytes(writer.build_plugin(cfg,layout=layout,navmesh=cells,navi=navi,navmesh_next_obj=next_obj))
    parsed=PluginFile(str(out)); raw=bytearray(out.read_bytes())
    for fid in range(0x01000840,0x01000860):
        struct.pack_into('<I',raw,parsed.records[fid].offset+8,0xC00)
    out.write_bytes(raw)
    print(f'world: {len(cells)} navigation cells, {c.length/70:.1f}m circuit',flush=True)
    return out


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--world-only',action='store_true')
    args=parser.parse_args()
    WORK.mkdir(parents=True,exist_ok=True); STAGE.mkdir(exist_ok=True)
    if not args.world_only:
        texture_dir=textures()
        blender='/mnt/c/Program Files/Blender Foundation/Blender 5.2/blender.exe'
        with (WORK/'blender.log').open('w') as log:
            subprocess.run([blender,'--background','--python-exit-code','1','--python',win(ROOT/'tools/export_repconn_arena.py'),'--',
                            '--work',win(WORK),'--textures',win(texture_dir),
                            '--meshes',win(STAGE/'meshes/drivables/repconn_arena')],stdout=log,stderr=subprocess.STDOUT,check=True)
    out=world(Circuit())
    print(out)


if __name__=='__main__': main()
