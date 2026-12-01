"""Exercise parked scene ownership and shared damage-frame transforms."""
from pathlib import Path
import re
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
old=subprocess.check_output(['git','show','177b6e8c:Drivables.cpp'],cwd=ROOT,text=True)
core=(ROOT/'drivables/VehicleNodes.cpp').read_text()
kick=(ROOT/'drivables/ParkedKickFx.cpp').read_text()
geometry=(ROOT/'drivables/VehicleDamageFrame.cpp').read_text()
def block(text,marker):
 a=text.index(marker);j=text.index('{',a);i=j+1;d=1
 while d:d+=(text[i]=='{')-(text[i]=='}');i+=1
 return text[a:i]
def norm(text):
 for a,b in [('FlameFrame','DamageFrame'),('FlameVehicleFrame','BuildDamageFrame'),('FlameToLocal','DamageFrameLocal')]:text=text.replace(a,b)
 return re.sub(r'\s+','',re.sub(r'//[^\n]*','',text).replace('static ',''))
oldkick=old[old.index('\t//a parked hull is keyframed'):old.index('\t//vanilla explosions')]
oldmultiply=block(oldkick,'static void Multiply(')
oldkick=oldkick.replace(oldmultiply,'').replace('Multiply(roll, pitch, kick);','kick = roll; kick *= pitch;').replace('Multiply(entry.base, kick, result);','result = entry.base; result *= kick;')
assert norm(block(oldkick,'namespace ParkedKickFx'))==norm(block(kick,'namespace ParkedKickFx'))
for a,b in [('static bool FlameVehicleFrame','bool BuildDamageFrame'),('static NiVector3 FlameToLocal','NiVector3 DamageFrameLocal')]:
 assert norm(block(old,a))==norm(block(geometry,b))
def strip(text):return '\n'.join(line for line in text.splitlines() if not line.startswith('#include'))
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <map>
#include <limits>
#include "drivables/Config.h"
#include "drivables/ParkedKick.h"
struct NiVector3 {float x=0,y=0,z=0;};
struct NiMatrix33 {
 float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};
 NiMatrix33& operator*=(const NiMatrix33& rhs){
  //pc 0x43F8D0: row-column product, x87 intermediates, separate output
  NiMatrix33 product;
  for(int r=0;r<3;++r)for(int c=0;c<3;++c)
   product.cr[r][c]=float((long double)cr[r][0]*rhs.cr[0][c]+(long double)cr[r][1]*rhs.cr[1][c]+(long double)cr[r][2]*rhs.cr[2][c]);
  *this=product;return *this;
 }
};
struct NiBound {float radius=100;};
struct NiAVObject {
 struct {NiMatrix33 rotate;NiVector3 translate;float scale=1;} m_transformLocal,m_transformWorld;
 NiBound bound;NiBound* m_kWorldBound=&bound;
};
constexpr unsigned kFormType_TESObjectREFR=1;
struct TESForm {UInt32 refID=0;unsigned typeID=kFormType_TESObjectREFR;};
struct TESObjectREFR:TESForm {void* parentCell=(void*)1;bool disabled=false;NiAVObject* root=nullptr;NiVector3 rotation;bool GetDisabled(){return disabled;}};
#include "drivables/VehicleDamageFrame.h"
namespace Drivables {
Config config;std::map<UInt32,TESObjectREFR*> refs;bool hull=true,driving=false,bumped=false,profile=true;
unsigned updates=0;
TESForm* LookupForm(UInt32 id){auto it=refs.find(id);return it==refs.end()?nullptr:it->second;}
UInt8* GetVehicleNode(TESObjectREFR* ref){return ref?(UInt8*)ref->root:nullptr;}
Config* ProfileForVehicle(TESObjectREFR* ref){return ref&&profile?&config:nullptr;}
bool AnySessionDriving(UInt32){return driving;}
namespace OneBody {bool IsHull(UInt32){return hull;}bool IsBumped(UInt32){return bumped;}unsigned ProfileFormForRef(TESObjectREFR*){return hull?1:0;}}
void UpdateSceneObject(UInt8*){++updates;}
void Log(const char*,...){}
'''+block(core,'\tNiVector3 WorldDeltaToLocal(')+block((ROOT/'drivables/Tyres.cpp').read_text(),'\tvoid WheelFootprint(')+'\n}\n'
checks=r'''
using namespace Drivables;
using namespace Drivables::ParkedKickFx;
void expect(NiVector3 p,float x,float y,float z){assert(fabsf(p.x-x)<.001f&&fabsf(p.y-y)<.001f&&fabsf(p.z-z)<.001f);}
int main(){
 NiMatrix33 left={{{1,2,3},{4,5,6},{7,8,9}}},right={{{9,8,7},{6,5,4},{3,2,1}}};
 NiMatrix33 expected={{{30,24,18},{84,69,54},{138,114,90}}};
 left*=right;assert(SameRotation(left,expected));
 for(int i=0;i<10000;++i){
  float a=i*.031f,b=i*.019f,c=i*.047f;
  NiMatrix33 base={{{cosf(a),-sinf(a),0},{sinf(a),cosf(a),0},{0,0,1}}};
  NiMatrix33 roll={{{1,0,0},{0,cosf(b),-sinf(b)},{0,sinf(b),cosf(b)}}};
  NiMatrix33 pitch={{{cosf(c),0,sinf(c)},{0,1,0},{-sinf(c),0,cosf(c)}}};
  NiMatrix33 priorKick,priorResult;
  BaselineMultiply(roll,pitch,priorKick);BaselineMultiply(base,priorKick,priorResult);
  roll*=pitch;base*=roll;
  for(int r=0;r<3;++r)for(int col=0;col<3;++col)
   assert(fabsf(base.cr[r][col]-priorResult.cr[r][col])<.000001f);
 }
 NiAVObject root;TESObjectREFR vehicle;vehicle.refID=11;vehicle.root=&root;refs[11]=&vehicle;
 config.dynamicsFrontDistance=120;config.dynamicsRearDistance=100;config.dynamicsHalfTrack=60;
 DamageFrame frame;assert(BuildDamageFrame(&vehicle,frame));
 root.m_transformWorld.translate={10,20,30};root.m_transformWorld.scale=2;
 expect(DamageFrameLocal(frame,{14,26,38},true),2,3,4);
 expect(DamageFrameLocal(frame,{14,26,38},false),7,13,19);
 root.m_transformWorld.rotate={{{0,-1,0},{1,0,0},{0,0,1}}};
 expect(DamageFrameLocal(frame,{14,26,38},true),3,-2,4);
 expect(DamageFrameLocal(frame,{14,26,38},false),13,-7,19);
 root.m_transformWorld.scale=0;
 expect(DamageFrameLocal(frame,{14,26,38},true),6,-4,8);
 root.m_transformWorld.scale=2;root.m_transformWorld.rotate={};
 hull=false;vehicle.rotation.z=0;assert(BuildDamageFrame(&vehicle,frame));
 expect(DamageFrameLocal(frame,{14,26,38},true),6,-4,8);
 hull=true;profile=false;assert(!BuildDamageFrame(&vehicle,frame));profile=true;
 assert(!BuildDamageFrame(nullptr,frame));root.m_kWorldBound=nullptr;assert(BuildDamageFrame(&vehicle,frame));
 root.m_kWorldBound=&root.bound;root.bound.radius=std::numeric_limits<float>::quiet_NaN();assert(BuildDamageFrame(&vehicle,frame));
 root.m_transformWorld.translate={};root.m_transformWorld.scale=1;
 assert(Strength(-1)==0&&Strength(0)==0&&Strength(1)==.15f&&Strength(100)==1);
 Hit(&vehicle,{100,30,0},1);assert(s_entries.size()==1);Update(1.f/60);assert(updates==1);
 NiMatrix33 original;assert(!SameRotation(root.m_transformLocal.rotate,original));
 for(int i=0;i<1200;++i)Update(1.f/60);
 assert(s_entries.empty()&&SameRotation(root.m_transformLocal.rotate,original));
 Hit(&vehicle,{100,30,0},1);Update(1.f/60);
 NiMatrix33 foreign;foreign.cr[0][0]=0;foreign.cr[0][1]=-1;foreign.cr[1][0]=1;foreign.cr[1][1]=0;
 root.m_transformLocal.rotate=foreign;Update(1.f/60);
 assert(SameRotation(s_entries[11].base,foreign));
 for(int i=0;i<1200;++i)Update(1.f/60);
 assert(s_entries.empty()&&SameRotation(root.m_transformLocal.rotate,foreign));
 Hit(&vehicle,{100,30,0},1);Update(1.f/60);driving=true;Update(1.f/60);
 assert(s_entries.empty()&&SameRotation(root.m_transformLocal.rotate,foreign));driving=false;
 Hit(&vehicle,{100,30,0},1);Update(1.f/60);root.m_transformLocal.rotate=original;bumped=true;Update(1.f/60);
 assert(s_entries.empty()&&SameRotation(root.m_transformLocal.rotate,original));bumped=false;
 Hit(&vehicle,{100,30,0},1);Update(1.f/60);auto written=root.m_transformLocal.rotate;Reset();
 assert(s_entries.empty()&&SameRotation(root.m_transformLocal.rotate,written));
 Hit(&vehicle,{100,30,0},1);Forget(11);assert(s_entries.empty());
 Hit(&vehicle,{100,30,0},1);vehicle.root=nullptr;Update(1.f/60);assert(s_entries.empty());vehicle.root=&root;
 vehicle.disabled=true;Hit(&vehicle,{100,30,0},1);assert(s_entries.empty());vehicle.disabled=false;
 Hit(&vehicle,{100,30,0},1);refs.clear();Update(1.f/60);assert(s_entries.empty());
 puts("parked kick: owned restoration, foreign writes, missing roots, eligibility, forget/reset and damage-frame coordinates passed");
}
'''
with tempfile.TemporaryDirectory(prefix='parked-kick-') as tmp:
 cpp=Path(tmp)/'test.cpp';cpp.write_text(fixture+strip(geometry)+strip(kick)+oldmultiply.replace('Multiply(', 'BaselineMultiply(')+checks)
 for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']]:
  exe=Path(tmp)/'test';subprocess.run(['g++','-std=c++17','-I',str(ROOT),*flags,str(cpp),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
print('parked runtime and shared geometry bodies preserve baseline except SDK matrix primitive reuse')
