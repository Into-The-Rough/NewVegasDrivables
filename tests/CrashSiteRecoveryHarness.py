"""Exercise the production parked-aircraft recovery against engine boundary stubs."""
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/OneBody.cpp').read_text()
start = source.index('\t\tbool LevelGroundNear(')
end = source.index('\n\t\tMountRightResult RightForMount(', start)
function = source[start:end]
stubs = r'''
#include <cassert>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <map>
#include <immintrin.h>
#include <type_traits>
using UInt8 = unsigned char;
#include "dynamics/LandingFootprint.h"
using UInt32 = unsigned;
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default; NiVector3(float x,float y,float z):x(x),y(y),z(z){}
 __m128 PS() const { return _mm_set_ps(0,z,y,x); }
 void SetPS(__m128 v){float a[4];_mm_storeu_ps(a,v);x=a[0];y=a[1];z=a[2];}
};
struct NiMatrix33 { __m128 operator*(__m128 v) const{return v;} };
struct NiTransform { float scale=1;NiMatrix33 rotate;NiVector3 translate;
 void GetInverse(NiTransform& o){o.scale=1/scale;o.translate={-translate.x/scale,-translate.y/scale,-translate.z/scale};}
};
struct NiAVObject { NiTransform m_transformWorld, m_transformLocal; NiAVObject* m_parent=nullptr; NiVector3& LocalTranslate(){return m_transformLocal.translate;} };
struct hkMatrix3x4 { float cr[3][4]; };
static bool ready=true,bumped=false,busy=false,down=true,moving=false,posed=true,hasRoot=true,hasFloor=true;
static float landSlope=0;static bool landKnown=true;static unsigned lands;
static bool steep=false,castOk=true,overlap=false,obstruction=false,traffic=false,relocateOk=true;
static unsigned moves,angles,positions,baseResets,casts,rays;
struct TESObjectREFR {
 unsigned refID=1; NiAVObject root; NiVector3 position;
 NiAVObject* GetRefNiNode(){return hasRoot?&root:nullptr;}
 void SetAngle(int a, unsigned m){assert(a==0&&m==0&&moves==1);++angles;}
 void SetPos(const NiVector3& p){assert(angles==1);position=p;++positions;}
};
constexpr UInt32 kAddr_SetLocationOnReference=0x575830,kAddr_MakeZRotation=0x4A0C90;
template<class R> R ThisCall(UInt32 addr,TESObjectREFR* ref,NiVector3* p){assert(addr==kAddr_SetLocationOnReference&&moves==1);ref->position=*p;++positions;return 0;}
template<class R> R ThisCall(UInt32 addr,NiMatrix33*,float a){assert(addr==kAddr_MakeZRotation&&a==0);}
void SetAngleZ(TESObjectREFR*,float x,float y,float z){assert(x==0&&y==0&&z==0);++angles;}
void UpdateSceneObject(UInt8*){}
namespace FlightQuery {
struct Params { bool strictRecovery=false,parkedRighting=false; hkMatrix3x4* rotation=nullptr; unsigned excludeRefID[1]={}; };
bool Execute(TESObjectREFR* ref,const FlightShell::CastRequest& req,FlightShell::CastResult& out,const Params& p){
 ++casts; assert(p.strictRecovery&&p.parkedRighting&&p.excludeRefID[0]==ref->refID);
 assert(req.kind==FlightShell::kCastOverlapVerify&&!req.useLiveOrientation&&req.yaw==0);
 assert(p.rotation&&p.rotation->cr[0][0]==1&&p.rotation->cr[1][1]==1&&p.rotation->cr[2][2]==1);
 assert(req.startPos.x==req.endPos.x&&req.startPos.z==req.endPos.z);
 out.valid=castOk;out.startOverlap=overlap;out.hasObstruction=obstruction;out.trafficVeto=traffic;return castOk;
}
}
namespace Drivables::OneBody {
struct GearStatus{bool down=false,moving=false,posed=false;};
struct DatumRayTrace{NiVector3 normal;};
struct State{bool datumPending=true;struct{bool datumQueued=false;}gear;};
std::map<unsigned,State> s_hulls;
std::map<unsigned,int> s_datumSyncAudits;
bool ReadyForDrive(unsigned){return ready;}
bool IsBumped(unsigned){return bumped;}
bool VehicleBusy(unsigned){return busy;}
bool ReadGearStatus(unsigned,GearStatus& g){g.down=down;g.moving=moving;g.posed=posed;return true;}
//land rising to the east, level along a strip 700 units either side of x 8600
bool LandHeight(TESObjectREFR*,float x,float,float* z){++lands;*z=8000+(std::fabs(x-8600)<700?0:landSlope*(x-8600));return landKnown;}
bool RayGroundZ(float,float,float,TESObjectREFR*,float* z,float,void*,DatumRayTrace* t,bool fixedOnly){
 ++rays;assert(fixedOnly);*z=8000;t->normal=steep?NiVector3(1,0,0):NiVector3(0,0,1);return hasFloor;
}
bool Relocate(TESObjectREFR*,const NiVector3& p,float heading){
 assert(std::fabs(heading-1.57079633f)<.00001f);assert(std::fabs(p.z-8032)<.001f);
 if(!relocateOk)return false;++moves;return true;
}
void ResetBaseRest(TESObjectREFR*){++baseResets;}
void Log(const char*,...){}
'''
checks = r'''
}
void reset(){
 ready=down=posed=hasRoot=hasFloor=castOk=relocateOk=landKnown=true;
 bumped=busy=moving=steep=overlap=obstruction=traffic=false;
 moves=angles=positions=baseResets=casts=rays=lands=0;landSlope=0;
 Drivables::OneBody::s_hulls[1]={};Drivables::OneBody::s_datumSyncAudits[1]=1;
}
int main(){
 using namespace Drivables::OneBody;
 TESObjectREFR ref;NiVector3 site(7475,-121375,8054);
 reset();assert(RecoverParkedAircraft(&ref,site,false)&&moves==0&&rays==4&&casts==1);
 reset();assert(RecoverParkedAircraft(&ref,site,true)&&moves==1&&baseResets==1);
 assert(!s_hulls[1].datumPending&&s_hulls[1].gear.datumQueued&&s_datumSyncAudits.empty());
 for(bool* flag:{&ready,&down,&hasRoot,&hasFloor,&castOk,&relocateOk}){
  reset();*flag=false;assert(!RecoverParkedAircraft(&ref,site,true)&&moves==0&&baseResets==0);
 }
 for(bool* flag:{&bumped,&busy,&moving,&steep,&overlap,&obstruction,&traffic}){
  reset();*flag=true;assert(!RecoverParkedAircraft(&ref,site,true)&&moves==0&&baseResets==0);
 }
reset();ref.root.m_transformWorld.scale=0;assert(!RecoverParkedAircraft(&ref,site,true)&&rays==0);
 ref.root.m_transformWorld.scale=1;
 //a gear nothing has posed is stood on the ground, a gear locked up is not
 reset();down=posed=false;assert(RecoverParkedAircraft(&ref,site,true)&&moves==1);
 reset();down=false;assert(!RecoverParkedAircraft(&ref,site,true)&&moves==0);
 //level land takes the centre, at the height the aircraft rests at, without a cast
 unsigned cursor=0;NiVector3 found;
 reset();assert(LevelGroundNear(&ref,site,cursor,found)&&cursor==1&&rays==0&&casts==0&&lands==4);
 assert(found.x==site.x&&found.y==site.y&&std::fabs(found.z-8032)<.001f);
 //on a slope the search rings out to the level strip and carries on from where it stopped
 reset();landSlope=.5f;cursor=0;assert(LevelGroundNear(&ref,site,cursor,found)&&cursor>1&&rays==0);
 assert(std::fabs(found.x-8600)<700-332&&std::fabs(found.z-8032)<.001f);
 unsigned first=cursor;NiVector3 next;
 assert(LevelGroundNear(&ref,site,cursor,next)&&cursor>first&&(next.x!=found.x||next.y!=found.y));
 while(LevelGroundNear(&ref,site,cursor,next));
 assert(cursor==LandingFootprint::kSearchSites&&!LevelGroundNear(&ref,site,cursor,next));
 //land the heightmap cannot read is no site, nor is a hull without a scene
 reset();landKnown=false;cursor=0;assert(!LevelGroundNear(&ref,site,cursor,found)&&cursor==LandingFootprint::kSearchSites);
 reset();hasRoot=false;cursor=0;assert(!LevelGroundNear(&ref,site,cursor,found)&&cursor==0&&lands==0);
 puts("aircraft recovery: ground, gear, occupancy, physics, scene and save publication passed");
}
'''
with tempfile.TemporaryDirectory(prefix='drivables-aircraft-recovery-') as directory:
    cpp = Path(directory) / 'recovery.cpp'
    cpp.write_text(stubs + function + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        binary = Path(directory) / 'recovery'
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags,
                        '-I', str(ROOT), str(cpp), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
