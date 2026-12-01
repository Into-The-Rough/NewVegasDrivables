"""Decode the supplied BA2 BC7 sheets and author FNV diffuse/normal/gloss DDS inputs."""
import json
import struct
import zlib
from pathlib import Path
import numpy as np
from PIL import Image
ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'assets/work/marine-apc'
BA2 = ROOT/'assets/source/marine-apc/original/MarineAPC - Textures.ba2'

def extract():
    raw=BA2.read_bytes()
    magic,version,kind,count,names=struct.unpack_from('<4sI4sIQ',raw)
    assert (magic,version,kind)==(b'BTDX',1,b'DX10')
    offset=24; records=[]
    for _ in range(count):
        _,ext,_,_,chunks,chunk_size,h,w,mips,fmt,_=struct.unpack_from('<I4sIBBHHHBBH',raw,offset)
        offset+=24; data=[]
        for _ in range(chunks):
            pos,packed,unpacked,start,end,marker=struct.unpack_from('<QIIHHI',raw,offset); offset+=24
            payload=raw[pos:pos+(packed or unpacked)]
            payload=zlib.decompress(payload) if packed else payload
            assert len(payload)==unpacked
            data.append(payload)
        assert fmt==98 and chunk_size==24
        records.append((w,h,mips,fmt,b''.join(data)))
    offset=names
    for w,h,mips,fmt,payload in records:
        size=struct.unpack_from('<H',raw,offset)[0];offset+=2
        name=raw[offset:offset+size].decode(); offset+=size
        header=[124,0xA1007,h,w,w*h,0,mips]+[0]*11+[32,4,struct.unpack('<I',b'DX10')[0],0,0,0,0,0,0x401008,0,0,0,0]
        path=WORK/Path(name.replace('\\','/')).name
        path.write_bytes(b'DDS '+struct.pack('<31I',*header)+struct.pack('<5I',fmt,3,0,1,0)+payload)
        print(name,path.stat().st_size)

def main():
    WORK.mkdir(parents=True,exist_ok=True);extract()
    paths=list(WORK.glob('*.dds'));print(paths)
    images={p.stem.lower():Image.open(p).convert('RGBA') for p in paths}
    print(images.keys())
    diffuse=next(v for k,v in images.items() if k.endswith('_d'))
    normal=next(v for k,v in images.items() if k.endswith('_n'))
    spec=next(v for k,v in images.items() if k.endswith('_s'))
    bake=WORK/'textures_png';bake.mkdir(exist_ok=True)
    d=np.asarray(diffuse).copy();d[:,:,3]=255
    s=np.asarray(spec);n=np.asarray(normal).copy()
    #fo4's specular sheet green channel is smoothness; fnv normal alpha is gloss.
    n[:,:,3]=np.clip(s[:,:,1]*.55,8,110).astype('uint8')
    #the bc7 normal stores xy; reconstruct positive z for fnv's rgb tangent normal.
    xy=n[:,:,:2].astype(float)/127.5-1
    n[:,:,2]=np.clip((np.sqrt(np.maximum(0,1-(xy*xy).sum(axis=2)))+1)*127.5,0,255).astype('uint8')
    Image.fromarray(d).save(bake/'marine_apc_d.png');Image.fromarray(n).save(bake/'marine_apc_n.png')
    wreck=d.copy();wreck[:,:,:3]=(wreck[:,:,:3].astype(float)*np.array([.30,.27,.23])).astype('uint8')
    Image.fromarray(wreck).save(bake/'marine_apc_hulk_d.png')
    (bake/'manifest.txt').write_text('marine_apc_d.png|BC1_UNORM|diffuse\nmarine_apc_n.png|BC3_UNORM|normal\nmarine_apc_hulk_d.png|BC1_UNORM|diffuse\n')
if __name__=='__main__':main()
