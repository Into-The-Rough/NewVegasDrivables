"""Exercise production race hull queries at the native API boundary; never launch FNV."""
from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
import json
import subprocess
root=Path(__file__).resolve().parents[1]
race=legacy_transition_schema((root/'drivables/Racing.cpp').read_text())
def extract(source,signature):
    start=source.index(signature);brace=source.index('{',start);depth=1
    for end in range(brace+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth:return source[start:end+1]
    raise AssertionError(signature)
source=r'''
#include "dynamics/CarRaceNavigation.h"
#include "dynamics/RecoveryPlacement.h"
#include "dynamics/FlightShellTypes.h"
#include "dynamics/LandingFootprint.h"
#include "drivables/RecoveryPolicy.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace RaceCore;
using UInt8=unsigned char;
using UInt16=unsigned short;
#define __fastcall
struct NiMatrix33 {float cr[3][3]{};
 NiMatrix33& MultiplyMatrices(const NiMatrix33& rhs);
 NiMatrix33& operator*=(const NiMatrix33& rhs){return MultiplyMatrices(rhs);}
};
namespace Drivables {constexpr unsigned kAddr_MatrixMultiply=0x43F8D0;}
bool bufferedMultiply=true;
void DirectMultiply(const NiMatrix33* left,NiMatrix33* out,const NiMatrix33* right){
 //stewie's rendering optimisation writes each output before reading the next column.
 for(unsigned c=0;c<3;++c)for(unsigned r=0;r<3;++r)
  out->cr[r][c]=left->cr[r][0]*right->cr[0][c]+left->cr[r][1]*right->cr[1][c]+left->cr[r][2]*right->cr[2][c];
}
void ThisCall(unsigned address,NiMatrix33* left,NiMatrix33* out,const NiMatrix33* right){
 assert(address==Drivables::kAddr_MatrixMultiply);
 if(bufferedMultiply){NiMatrix33 product;DirectMultiply(left,&product,right);*out=product;}
 else DirectMultiply(left,out,right);
}
'''+extract((root/'internal/scene_math.cpp').read_text(),'NiMatrix33& __fastcall NiMatrix33::MultiplyMatrices(')+r'''
struct hkMatrix3x4 {float cr[3][4]{};};
constexpr unsigned kAddr_MakeZRotation=0x4A0C90;
void ThisCall(unsigned address,NiMatrix33* m,float yaw){assert(address==kAddr_MakeZRotation);
 m->cr[0][0]=m->cr[1][1]=cos(yaw);m->cr[0][1]=sin(yaw);m->cr[1][0]=-sin(yaw);m->cr[2][2]=1;}
struct NiAVObject {};
struct TESObjectREFR {} ref;
struct VehicleSessionState {bool driving=true,airborne=false,engineOn=true;unsigned mountPhase=0;
 struct {bool rollover=false;} rolloverPose;
 struct {float upDot=1;} hkFrame;
} bank;
struct hkpRigidBody {struct {struct {struct {hkMatrix3x4 rotation;Point translation;} transform;} motionState;} motion;} body;
bool bodyValid=true;
UInt8* HkResolveBody(TESObjectREFR*,UInt8** wrapper,NiAVObject** root){assert(wrapper && root);*wrapper=nullptr;*root=nullptr;return bodyValid?(UInt8*)&body:nullptr;}
TESObjectREFR* Ref(unsigned id){return id==1?&ref:nullptr;}
VehicleSessionState* SessionForVehicle(unsigned id){return id==1?&bank:nullptr;}
struct Racer {unsigned vehicle=1,driver=27,escapeCasts=0;float escapeQueryMicros=0,navigationTraceAfter=0;};
float s_time=0;
Track s_track;
constexpr float kGameUnitsPerHavok=HavokUnits::kGameUnitsPerPosition;
template<class... T>void Log(const char*,T...){}
unsigned RaceDriver(unsigned){return 0;}
unsigned s_navigationCasts=0;
float s_navigationMicros=0,s_navigationCredit=0;
constexpr unsigned kNavigationCastBudget=192;
constexpr float kNavigationMicroBudget=1200,kNavigationMicroCeiling=4800;
namespace FlightQuery {
'''+extract((root/'drivables/FlightQuery.h').read_text(),'struct Params')+r''';
'''+extract((root/'drivables/FlightQuery.cpp').read_text(),'static bool ValidCastRotation(')+r'''
unsigned calls=0,poses=0;float micros=10;
enum Mode {Clear,Wall,Traffic,Overlap,Failed,Malformed,PaddingOnly,RefineFailed};Mode mode=Clear;
CarRaceNavigation::Path expected;
bool ReadShapeAabb(TESObjectREFR*,FlightShell::Vec3& lo,FlightShell::Vec3& hi){lo={-190,-93,13};hi={190,93,95};return true;}
bool Execute(TESObjectREFR*,const FlightShell::CastRequest& req,FlightShell::CastResult& result,const Params& p){
 assert(p.driveSurface && p.predictedPose && !p.strictRecovery && p.supportMinNormalZ==RecoveryPolicy::kOverturnedUp && p.excludeRefID[0]==27);
 bool envelope=req.shape==FlightShell::kShapeDriveEnvelope;
 assert(!req.useLiveOrientation && p.rotation && (envelope ? p.driveMargin>40 : p.driveMargin==0));
 assert(envelope || req.shape==FlightShell::kShapeExactLive);
 assert(ValidCastRotation((const float*)p.rotation));
 unsigned index=envelope?poses++:poses-1,step=index/2,pose=index%2;++calls;
 const auto& from=expected.poses[step];const auto& to=expected.poses[step+1];
 assert(fabs(req.startPos.x-from.p.x)<.02f && fabs(req.startPos.y-from.p.y)<.02f);
 assert(fabs(req.endPos.x-to.p.x)<.02f && fabs(req.endPos.y-to.p.y)<.02f);
 float rotation[3][4];assert(RecoveryPlacement::GroundRotation(pose?to.heading:from.heading,.12f,-.08f,rotation));
 if(s_track.bankCount && (step || pose)){
  const float up=1/std::sqrt(1+.15f*.15f+.2f*.2f);
  assert(fabs(p.rotation->cr[2][0]+.2f*up)<.0001f);
  assert(fabs(p.rotation->cr[2][1]+.15f*up)<.0001f);
  assert(fabs(p.rotation->cr[2][2]-up)<.0001f);
 }else for(unsigned r=0;r<3;++r)for(unsigned c=0;c<4;++c)assert(fabs(p.rotation->cr[r][c]-rotation[r][c])<.0001f);
 result={};result.valid=true;result.queryMicros=micros;
 if(mode==Wall){result.hasObstruction=true;result.obstructionFraction=.5f;result.obstructionRefID=40;}
 if(mode==Traffic){result.trafficVeto=true;result.trafficFraction=.25f;result.trafficRefID=41;}
 if(mode==Overlap){result.startOverlap=true;result.startRefID=42;}
 if(mode==Failed)return false;
 if(mode==Malformed)result.rejectMask=FlightShell::kReject_NonFinite;
 if(mode==PaddingOnly || mode==RefineFailed){
  if(envelope){result.hasObstruction=true;result.obstructionFraction=.05f;result.obstructionRefID=43;}
  else if(mode==RefineFailed)return false;
 }
 return true;
}
}
'''
source+='void ExcludeRacers(const Racer&,FlightQuery::Params&){}\n'
for signature in ['static bool NavigationReady(', 'static bool NavigationCast(', 'static CarRaceNavigation::Hit CarWorldPath(']:
    source+=extract(race,signature)+'\n'
source+=r'''
constexpr unsigned kFunc_hkBoxShapeCtor=0xC9DDB0;
float constructedHalf[3];
void ThisCall(unsigned address,UInt8*,const float* half,float radius){
 assert(address==kFunc_hkBoxShapeCtor && radius==LandingFootprint::kProbeRadiusHk);
 for(unsigned i=0;i<3;++i)constructedHalf[i]=half[i];
}
bool Envelope(const FlightQuery::Params& params,const hkMatrix3x4& rotation,float* centre){
 constexpr float kHk=FlightShell::kGameUnitsPerHavokPos;
 FlightShell::CastResult out;bool driveEnvelope=true;float xform[16]{};memcpy(xform,&rotation,sizeof rotation);
 alignas(16) UInt8 boxMem[0x30]{};void* shape=nullptr;float centreX=0,centreY=0,centreZ=0;
'''+extract((root/'drivables/FlightQuery.cpp').read_text(),'if (driveEnvelope) {')+r'''
 assert(shape==boxMem);centre[0]=centreX;centre[1]=centreY;centre[2]=centreZ;return true;
}
'''
source+=r'''
void reset(){FlightQuery::calls=FlightQuery::poses=s_navigationCasts=0;s_navigationMicros=0;
 s_navigationCredit=kNavigationMicroBudget;FlightQuery::mode=FlightQuery::Clear;FlightQuery::micros=10;}
void CheckRace(){
 Track track;track.count=4;track.length=40000;track.halfWidth=1000;
 track.points[0]={0,0,0};track.points[1]={0,10000,0};track.points[2]={10000,10000,0};track.points[3]={10000,0,0};
 Car car;car.p={0,2000,0};car.distance=2000;car.heading=.7f;
 assert(RecoveryPlacement::GroundRotation(car.heading,.12f,-.08f,body.motion.motionState.transform.rotation.cr));
 Racer racer;
 for(bool reverse:{false,true})for(float rack:{-.42f,0.f,.42f}){
  auto path=CarRaceNavigation::Build(track,car,0,600,reverse,rack);FlightQuery::expected=path;reset();
  auto hit=CarWorldPath(&racer,path,0);assert(hit.room==path.length && hit.complete && FlightQuery::calls==path.count*2);
  for(auto mode:{FlightQuery::Wall,FlightQuery::Traffic,FlightQuery::Overlap,FlightQuery::Failed,FlightQuery::Malformed}){
   reset();FlightQuery::mode=mode;hit=CarWorldPath(&racer,path,0);
   float room=path.distances[1]*(mode==FlightQuery::Wall?.5f:mode==FlightQuery::Traffic?.25f:0);
   bool refined=mode==FlightQuery::Wall || mode==FlightQuery::Traffic || mode==FlightQuery::Overlap;
   assert(fabs(hit.room-room)<.001f && FlightQuery::calls==(refined?2u:1u));
   if(mode==FlightQuery::Wall)assert(hit.id==40);
   if(mode==FlightQuery::Traffic)assert(hit.id==41);
   if(mode==FlightQuery::Overlap)assert(hit.id==42);
  }
  reset();FlightQuery::mode=FlightQuery::PaddingOnly;hit=CarWorldPath(&racer,path,0);
  assert(hit.complete && hit.room==path.length && FlightQuery::calls==path.count*4);
  //a refused or unaffordable exact confirmation keeps the padded room, unconfirmed
  float padded=path.distances[1]*.05f;
  reset();FlightQuery::mode=FlightQuery::RefineFailed;hit=CarWorldPath(&racer,path,0);
  assert(!hit.complete && hit.stop==PathStop::World && hit.id==43
   && fabs(hit.room-padded)<.001f && FlightQuery::calls==2);
  reset();FlightQuery::mode=FlightQuery::PaddingOnly;FlightQuery::micros=kNavigationMicroBudget;
  hit=CarWorldPath(&racer,path,0);
  assert(!hit.complete && hit.id==43 && fabs(hit.room-padded)<.001f && FlightQuery::calls==1);
  //credit carries across frames, a plan that needs more than one frame's worth may draw on it
  reset();FlightQuery::micros=100;hit=CarWorldPath(&racer,path,0);
  assert(!hit.complete && FlightQuery::calls==12 && path.count*2>12);
  reset();s_navigationCredit=kNavigationMicroCeiling;FlightQuery::micros=100;
  hit=CarWorldPath(&racer,path,0);
  assert(hit.complete && hit.room==path.length && FlightQuery::calls==path.count*2);
  reset();FlightQuery::mode=FlightQuery::PaddingOnly;s_navigationCasts=kNavigationCastBudget-1;
  hit=CarWorldPath(&racer,path,0);
  assert(!hit.complete && hit.id==43 && fabs(hit.room-padded)<.001f && FlightQuery::calls==1);
 }
 s_track=track;s_track.count=s_track.bankCount=8;s_track.length=80000;
 for(unsigned i=0;i<s_track.count;++i)s_track.bank[i]=.2f;
 for(unsigned i=0;i<4;++i){
  s_track.points[i]={0,float(i)*10000-10000,float(i)*1500-1500};
  s_track.points[7-i]={10000,float(i)*10000-10000,float(i)*1500-1500};
 }
 car.distance=12000;
 car.heading=0;assert(RecoveryPlacement::GroundRotation(car.heading,.12f,-.08f,body.motion.motionState.transform.rotation.cr));
 for(bool reverse:{false,true}){
  auto banked=CarRaceNavigation::Build(s_track,car,100,600,reverse,0,nullptr,2);FlightQuery::expected=banked;reset();
  auto hit=CarWorldPath(&racer,banked,0);assert(hit.complete && FlightQuery::calls==banked.count*2);
 }
 s_track={};car.distance=2000;
 auto path=CarRaceNavigation::Build(track,car,0,600);FlightQuery::expected=path;
 reset();bank.hkFrame.upDot=.89f;assert(CarWorldPath(&racer,path,0).complete);
 reset();bank.hkFrame.upDot=.64f;assert(!CarWorldPath(&racer,path,0).complete && !FlightQuery::calls);
 bank.hkFrame.upDot=1;bank.airborne=true;assert(!CarWorldPath(&racer,path,0).complete);bank.airborne=false;
 bank.mountPhase=3;assert(!CarWorldPath(&racer,path,0).complete);bank.mountPhase=0;
 reset();s_navigationCasts=kNavigationCastBudget;assert(!CarWorldPath(&racer,path,0).complete && !FlightQuery::calls);
 reset();FlightQuery::micros=700;auto partial=CarWorldPath(&racer,path,0);
 assert(!partial.complete && FlightQuery::calls==2 && partial.room==path.distances[1]);
 reset();bodyValid=false;assert(!CarWorldPath(&racer,path,0).complete && !FlightQuery::calls);
 FlightQuery::Params box;box.driveMin={-100,-70,-5};box.driveMax={300,90,80};box.driveMargin=45;
 hkMatrix3x4 rotation{};rotation.cr[0][1]=1;rotation.cr[1][0]=-1;rotation.cr[2][2]=1;float centre[3];
 assert(Envelope(box,rotation,centre));
 assert(fabs(centre[0]+10)<.001f && fabs(centre[1]-100)<.001f && fabs(centre[2]-37.5f)<.001f);
 const float nativeScale=static_cast<float>(69.99125671386719/10.0);
 assert(fabs(constructedHalf[0]-245.f/nativeScale)<.001f && fabs(constructedHalf[1]-125.f/nativeScale)<.001f && fabs(constructedHalf[2]-42.5f/nativeScale)<.001f);
 box.driveMax.z=box.driveMin.z;assert(!Envelope(box,rotation,centre));
 puts("PASS production adapter: curved forward/reverse hulls, native rotation, identities, banked recovery, unknown results, count/time budgets");
 puts("PASS native drive envelope: asymmetric local centre, havok matrix columns, units, horizontal margin, unchanged vertical bounds");
 puts("PASS live hull refinement: padding-only hits clear, real walls/traffic/overlaps retained, failed or unbudgeted confirmation stops");
}
'''
fixtures=json.loads((root/'tests/fixtures/race_rotation_20260917.json').read_text())
source+='const float captures[][3][9] = {\n'
for fixture in fixtures:
    source+='{'+','.join('{'+','.join(repr(value)+'f' for value in fixture[key])+'}' for key in ('live','turn','rejected'))+'},\n'
source+='};\n'
positions=json.loads((root/'tests/fixtures/race_positions_20260917.json').read_text())
source+='const float positionCaptures[][2][3] = {\n'
for capture in positions:
    source+='{'+','.join('{'+','.join(repr(value)+'f' for value in capture[key])+'}' for key in ('car','body_times_seven'))+'},\n'
source+='};\n'
source+=r'''
bool ValidMatrix(const NiMatrix33& matrix){
 hkMatrix3x4 rotation;
 for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c)rotation.cr[r][c]=matrix.cr[r][c];
 return FlightQuery::ValidCastRotation((const float*)&rotation);
}
int main(){
 for(const auto& capture:positionCaptures){
  float oldError=0,error=0;
  for(unsigned axis=0;axis<3;++axis){
   float oldDelta=capture[1][axis]-capture[0][axis];
   float delta=capture[1][axis]/7*FlightShell::kGameUnitsPerHavokPos-capture[0][axis];
   oldError+=oldDelta*oldDelta;error+=delta*delta;
  }
  assert(std::sqrt(oldError)>12 && std::sqrt(error)<.025f);
 }
 puts("PASS 31 captured world/body positions: engine scale removes location dependent cast offset");
 for(bool buffered:{true,false}){
  bufferedMultiply=buffered;
  for(const auto& capture:captures){
   NiMatrix33 live,turn,rejected;memcpy(live.cr,capture[0],sizeof live.cr);
   memcpy(turn.cr,capture[1],sizeof turn.cr);memcpy(rejected.cr,capture[2],sizeof rejected.cr);
   assert(ValidMatrix(live) && ValidMatrix(turn) && !ValidMatrix(rejected));
   NiMatrix33 broken=live;DirectMultiply(&broken,&broken,&turn);
   for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c)assert(fabs(broken.cr[r][c]-rejected.cr[r][c])<.000001f);
   NiMatrix33 expected;DirectMultiply(&live,&expected,&turn);
   NiMatrix33 fixed=live;assert(&fixed.MultiplyMatrices(turn)==&fixed);
   assert(ValidMatrix(fixed));
   for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c){
    assert(fabs(fixed.cr[r][c]-expected.cr[r][c])<.000001f);
    assert(turn.cr[r][c]==capture[1][r*3+c]);
   }
   DirectMultiply(&live,&expected,&live);fixed=live;fixed*=fixed;
   for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c)assert(fabs(fixed.cr[r][c]-expected.cr[r][c])<.000001f);
  }
  bodyValid=true;bank=VehicleSessionState();reset();CheckRace();
 }
 printf("PASS %zu captured race rotations: reproduced corruption, valid corrected products, unchanged right operands, self multiplication, vanilla and direct-write native boundaries\n",sizeof captures/sizeof captures[0]);
}
'''
if 'engineDemand.running' in race:
    engine_header = (root / 'drivables/EngineDemand.h').read_text()
    engine_state = engine_header[engine_header.index('\tstruct State\n'):engine_header.index('\n\tstruct Outputs')]
    source = source.replace('struct VehicleSessionState {',
        'namespace Drivables::EngineDemand {\n' + engine_state + '\n}\nstruct VehicleSessionState {', 1)
    source = source.replace('bool driving=true,airborne=false,engineOn=true;', 'bool driving=true,airborne=false;Drivables::EngineDemand::State engineDemand{0,true};')
if 'EngineDemand::CanRun(' in race:
    #a cut engine that throttle would restart stays navigable, one that cannot start parks
    source = source.replace('\n}\nstruct VehicleSessionState {',
        '\nbool startable=true;\nbool CanRun(const State& s,int,unsigned id){assert(id==1);return s.running||startable;}\n}\n'
        'namespace EngineDemand=Drivables::EngineDemand;\nstruct VehicleSessionState {', 1)
    source = source.replace('Drivables::EngineDemand::State engineDemand{0,true};',
        'Drivables::EngineDemand::State engineDemand{0,true};int cfg=0;unsigned vehRefID=1;', 1)
    cut = ('reset();bank.engineDemand.running=false;EngineDemand::startable=true;assert(CarWorldPath(&racer,path,0).complete);\n'
        ' reset();EngineDemand::startable=false;assert(!CarWorldPath(&racer,path,0).complete && !FlightQuery::calls);\n'
        ' bank.engineDemand.running=true;assert(CarWorldPath(&racer,path,0).complete);EngineDemand::startable=true;\n ')
    anchor = 'reset();s_navigationCasts=kNavigationCastBudget;'
    assert anchor in source
    source = source.replace(anchor, cut + anchor, 1)

out=root/'build/car_navigation_20260917';out.mkdir(parents=True,exist_ok=True)
cpp=out/'adapter.cpp';exe=out/'adapter';cpp.write_text(source)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I'+str(root),str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe)],check=True)
