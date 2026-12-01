"""Exercise the production gunsight's visibility and normalized HUD coordinates."""
from pathlib import Path
import subprocess,tempfile,xml.etree.ElementTree as ET
ROOT=Path(__file__).resolve().parents[1]
source='\n'.join(l for l in (ROOT/'drivables/FixedWingGunSight.cpp').read_text().splitlines() if not l.startswith('#include'))
fixture=r'''
#include <cmath>
#include <cstring>
#include <cassert>
#include <limits>
using UInt8=unsigned char;
struct NiVector3{float x,y,z;};
namespace Drivables {
UInt8 tile;bool present=true,projected=true;float x=.25f,y=.75f,shown=0,sx=0,sy=0;
UInt8* HudRootTile(){return &tile;}
UInt8* HudTileChild(UInt8*,const char* name){assert(!strcmp(name,"vehFixedWingGunSight"));return present?&tile:nullptr;}
void TileFloat(UInt8*,const char* key,float value){assert(std::isfinite(value));if(!strcmp(key,"visible"))shown=value;else if(!strcmp(key,"_sx"))sx=value;else if(!strcmp(key,"_sy"))sy=value;else assert(false);}
namespace ThermalView{bool WorldToScreen(const NiVector3&,float* a,float* b){*a=x;*b=y;return projected;}}
}
'''
tests=r'''
int main(){using namespace Drivables;NiVector3 p{};FixedWingGunSight::Show(&p);assert(shown==1&&sx==.25f&&sy==.75f);FixedWingGunSight::Show(nullptr);assert(shown==0);FixedWingGunSight::Show(&p);FixedWingGunSight::Hide();assert(shown==0);projected=false;FixedWingGunSight::Show(&p);assert(shown==0);projected=true;for(float v:{-1.0f,2.0f,std::numeric_limits<float>::quiet_NaN()}){x=v;FixedWingGunSight::Show(&p);assert(shown==0);}present=false;FixedWingGunSight::Show(&p);FixedWingGunSight::Hide();}
'''
with tempfile.TemporaryDirectory(prefix='jet-sight-') as folder:
    path=Path(folder)/'test.cpp';exe=Path(folder)/'test'
    path.write_text('#include <initializer_list>\n'+fixture+source+tests)
    subprocess.run(['g++','-std=c++17','-O1','-fsanitize=address,undefined','-no-pie',str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
p=ROOT/'mod/menus/prefabs/Drivables/DrivablesFixedWingGunSight.xml';xml=ET.parse(p).getroot()
assert xml.get('name')=='vehFixedWingGunSight' and xml.findtext('visible')=='0'
for axis,field,screen in [('x','_sx','width'),('y','_sy','height')]:
    ops=list(xml.find(axis));assert ops[0].get('trait')==field and ops[1].get('src')=='screen()' and ops[1].get('trait')==screen
assert (ROOT/'mod/uio/public/DrivablesFixedWingGunSight.txt').read_text()=='Drivables\\DrivablesFixedWingGunSight.xml::hudmainmenu\ntrue\n'
print('PASS gunsight: projection, invalid/offscreen/behind-camera hiding, missing UI, cleanup and aspect-independent native tile expressions')
