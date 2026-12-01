"""Check the snow selector against vanilla LTEX/TXST records, not guessed materials."""
from pathlib import Path
import re,struct,zlib
ROOT=Path(__file__).resolve().parents[1]
DATA=Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm')

def fields(body):
    pos=0;extended=None
    while pos+6<=len(body):
        tag=body[pos:pos+4];size=struct.unpack_from('<H',body,pos+4)[0];pos+=6
        if tag==b'XXXX':extended=struct.unpack_from('<I',body,pos)[0];pos+=size;continue
        if extended is not None:size=extended;extended=None
        assert pos+size<=len(body)
        yield tag,body[pos:pos+size];pos+=size

blob=DATA.read_bytes();offset=0;land={};textures={}
while offset+24<=len(blob):
    tag=blob[offset:offset+4];size,flags,form=struct.unpack_from('<III',blob,offset+4)
    if tag==b'GRUP':offset+=24;continue
    if tag in (b'LTEX',b'TXST'):
        body=blob[offset+24:offset+24+size]
        if flags&0x40000:body=zlib.decompress(body[4:])
        values=dict(fields(body))
        (land if tag==b'LTEX' else textures)[form]=values
    offset+=24+size
expected={form for form,values in land.items() if values.get(b'EDID',b'').startswith(b'LSnow')}
selected={int(h,16) for h in re.findall(r'case (0x[0-9A-F]+)',(ROOT/'drivables/HorseHoofSurface.h').read_text())}
assert len(expected)==9 and selected==expected
for form in sorted(selected):
    values=land[form];texture=textures[struct.unpack('<I',values[b'TNAM'])[0]][b'TX00']
    assert b'snow' in texture.lower()
    assert values[b'HNAM'][0] in (0,2)
    print(f'{form:08X}',values[b'EDID'].rstrip(b'\0').decode(),'material',values[b'HNAM'][0],texture.rstrip(b'\0').decode())
print('PASS all nine vanilla snow landscapes; full IDs and texture records verified')
