"""Prepare source geometry and textures for the development FO4 tank conversion."""
import struct
import zlib
from pathlib import Path
import numpy as np
from PIL import Image
import sys
sys.path.insert(0,str(Path(__file__).parent))
from make_hotrod_replacement_textures import wreck_diffuse

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'assets/source/fo4-tank'
WORK=ROOT/'assets/work/fo4-tank'

def extract_textures(archive):
    with open(archive,'rb') as f:
        magic,version,kind,count,names=struct.unpack('<4sI4sIQ',f.read(24))
        assert magic==b'BTDX' and kind==b'DX10' and version in (1,7)
        records=[]
        for _ in range(count):
            rec=struct.unpack('<I4sIBBHHHBBH',f.read(24))
            chunks=[struct.unpack('<QIIHHI',f.read(24)) for _ in range(rec[4])]
            records.append((rec,chunks))
        f.seek(names)
        paths=[f.read(struct.unpack('<H',f.read(2))[0]).decode() for _ in range(count)]
        for path,(rec,chunks) in zip(paths,records):
            if path.lower().replace('\\','/') not in [f'textures/setdressing/tank/tank1_{s}.dds' for s in ['d','n','s']]:continue
            payload=b''
            for offset,packed,size,*_ in chunks:
                f.seek(offset);data=f.read(packed or size)
                unpacked=zlib.decompress(data) if packed else data
                assert len(unpacked)==size, 'BA2 texture chunk size mismatch'
                payload+=unpacked
            height,width,mips,fmt=rec[6:10]
            header=struct.pack('<7I11I8I5I',124,0xA1007,height,width,len(payload),0,mips,*([0]*11),32,4,struct.unpack('<I',b'DX10')[0],0,0,0,0,0,0x401008,0,0,0,0)
            target=SOURCE/Path(path.replace('\\','/')).name.lower()
            target.write_bytes(b'DDS '+header+struct.pack('<5I',fmt,3,0,1,0)+payload)
            print(target)

def textures():
    out=WORK/'textures_png';out.mkdir(parents=True,exist_ok=True)
    d=Image.open(SOURCE/'tank1_d.dds').convert('RGB')
    n=np.asarray(Image.open(SOURCE/'tank1_n.dds').convert('RGB'),dtype=np.float32)/255
    #fo4 stores the two normal components in BC5; reconstruct positive z for fnv
    x=n[:,:,0]*2-1;y=n[:,:,1]*2-1
    z=np.sqrt(np.maximum(0,1-x*x-y*y))
    s=Image.open(SOURCE/'tank1_s.dds').convert('RGB').resize(d.size)
    spec=np.asarray(s,dtype=np.float32)/255
    normal=np.dstack([n[:,:,0],n[:,:,1],z*.5+.5,np.clip(spec[:,:,1]*.65,0,.65)])
    Image.fromarray(np.uint8(np.clip(normal*255,0,255)),'RGBA').save(out/'fo4_tank_n.png')
    d.save(out/'fo4_tank_d.png');wreck_diffuse(d).save(out/'fo4_tank_hulk_d.png')
    Image.fromarray(np.uint8(spec[:,:,0]*40),'L').save(out/'fo4_tank_m.png')
    (out/'manifest.txt').write_text('fo4_tank_d.png|DXT1|diffuse\nfo4_tank_n.png|DXT5|normal\nfo4_tank_hulk_d.png|DXT1|diffuse\nfo4_tank_m.png|DXT1|mask\n')

if __name__=='__main__':
    if not all((SOURCE/f'tank1_{suffix}.dds').is_file() for suffix in ('d','n','s')):
        extract_textures('/mnt/d/SteamLibrary/steamapps/common/Fallout 4/Data/Fallout4 - Textures3.ba2')
    textures()
