"""Check production recorder capacity and CSV readback under sanitizers."""
from pathlib import Path
from tempfile import TemporaryDirectory
import csv,subprocess
ROOT=Path(__file__).resolve().parents[1]
with TemporaryDirectory(prefix='hoof-recorder-') as td:
    work=Path(td)
    source='''#include <cassert>
#include <cstdio>
void Log(const char*,...){}
#include "drivables/HorseHoofTraceContact.cpp"
int main(){
 using namespace HorseHoofTraceContact;
 Row row;row.result=kDust;row.horse=42;row.x=12.5f;row.landTexture=0x00143ABF;row.waterDepth=7;row.effectZ=42.7f;row.speed=10;row.effort=.75f;row.brake=.5f;row.scale=1.25f;row.variant=2;
 Add(row);assert(!s_count);
 Begin();Begin();
 for(unsigned i=0;i<kCapacity+3;++i){row.frame=i;Add(row);}
 assert(s_count==kCapacity&&s_dropped==3&&s_totals[kDust]==kCapacity+3);
 End("test");End("test again");assert(!s_count&&!s_active&&!s_dropped);
 Add(row);assert(!s_count);
}
'''
    (work/'test.cpp').write_text(source)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(ROOT),str(work/'test.cpp'),'-o',str(work/'test')],check=True)
    subprocess.run([str(work/'test')],cwd=work,check=True)
    file,=work.glob('drivables_horse_contacts_*.csv')
    with file.open() as f:rows=list(csv.DictReader(line for line in f if not line.startswith('#')))
    assert len(rows)==131072 and rows[-1]['frame']=='131071'
    assert rows[0]['horse']=='0000002A' and rows[0]['x']=='12.5000' and rows[0]['result']=='10'
    assert '#dropped,3' in file.read_text()
    assert rows[0]['land_texture']=='00143ABF' and rows[0]['water_depth']=='7.0000' and rows[0]['effect_z']=='42.7000'
    assert rows[0]['speed_m_s']=='10.0000' and rows[0]['effort']=='0.7500' and rows[0]['brake']=='0.5000' and rows[0]['scale']=='1.2500' and rows[0]['variant']=='2'
print('hoof recorder PASS: bounded capture, overflow accounting, idempotent lifecycle, CSV readback')
