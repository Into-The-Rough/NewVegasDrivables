"""Replay the production suspension sampler/presenter with fixed native boundaries."""
from pathlib import Path
from SuspensionFixtureSchema import legacy_bank_schema, legacy_bank_macros
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
before = subprocess.check_output(['git', 'show', 'b444c89c:Drivables.cpp'], cwd=root, text=True)
after = legacy_bank_schema((root / 'Drivables.cpp').read_text())
module = (root / 'drivables/SuspensionRuntime.cpp').read_text()

def between(text, a, b):
    start = text.index(a)
    return text[start:text.index(b, start)]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include "drivables/Config.h"
#include "dynamics/TyreDeformation.h"
#include "dynamics/HavokBody.h"
#include "dynamics/TyrePatch.h"
#define __cdecl
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiMatrix33 {float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct NiTransform {NiMatrix33 rotate;NiVector3 translate;float scale=1;};
struct NiNode;
struct NiAVObject {
 NiTransform m_transformLocal,m_transformWorld;NiNode* m_parent=nullptr;float rest=28;
};
struct NiNode:NiAVObject {};
struct TESForm {UInt32 refID=0;};
struct TESObjectREFR {UInt32 refID=0;TESForm* baseForm=nullptr;};
struct PlayerCharacter:TESObjectREFR {};
struct LARGE_INTEGER {long long QuadPart=0;};
static long long tick=0;
void QueryPerformanceCounter(LARGE_INTEGER* out){out->QuadPart=tick+=17;}
bool QueryPerformanceFrequency(LARGE_INTEGER* out){out->QuadPart=1000000;return true;}
#include "drivables/SceneQueries.h"
#include "drivables/SuspensionRuntime.h"
namespace Drivables {
Config s_cfg;
struct Session {bool passiveMotion=false;} s_playerSession,otherSession,*s_cur=&s_playerSession;
bool s_aiDriving=false,s_fCalibrated=true,s_rollover=false,active=true;
struct {bool flight=false;} s_landingGate;
struct {float upDot=1;} s_hkFrame;
struct {struct {float steer=0;} patch[4];} s_dynamics;
NiNode shell,parents[4];NiAVObject nodes[4];
NiAVObject* s_hkRoot=&shell;void* s_hkRef=&shell;
float s_fSpringLen[4]={30,30,30,30},s_fWheelSupport[4]={1,1,1,1};
float s_tyreDeflate[4]={},s_fGndZ[4]={},s_suspensionReachSupport[4]={1,1,1,1};
float s_suspensionReachExcess[4]={};bool s_fPhHit[4]={true,true,true,true};
float s_speed=0,s_fVertVel=0,s_wheelAng=0,s_rearWheelAng=0,s_hkRigDrop=0,s_hkLeanTrim=0,s_hkPresZ=0;
bool s_hkMountVisualActive=false,s_hkMountAlignValid=false;
HavokBody::SuspensionBumpFrame s_hkBumpFrame;
UInt32 currentFrame=1;unsigned rayCalls=0,nodeWrites=0,missingNode=99;
float floorZ=0,slopeX=0,slopeY=0;unsigned missMod=0,contactClass=1;
const char* kWheelNames6[]={"WheelFL","WheelFR","WheelRL","WheelRR","WheelR2L","WheelR2R"};
std::string logs;
UInt32 DrivablesFrame(){return currentFrame;}
bool HkActive(){return active;}
void Log(const char* format,...){logs+=format;logs+='\n';}
UInt8* LookupNode(UInt8*,const char* name){
 for(unsigned i=0;i<4;++i){if(!std::strcmp(name,kWheelNames6[i]))return i==missingNode?nullptr:(UInt8*)&nodes[i];}
 if(!std::strcmp(name,"SteerFL"))return (UInt8*)&parents[0];
 if(!std::strcmp(name,"SteerFR"))return (UInt8*)&parents[1];
 if(!std::strcmp(name,"RotControl"))return (UInt8*)&parents[2];
 return nullptr;
}
auto kAddr_GetObjectByName=reinterpret_cast<std::uintptr_t>(&LookupNode);
UInt8* GetVehicleNode(TESObjectREFR*){return (UInt8*)&shell;}
NiVector3 WorldDeltaToLocal(NiAVObject* p,const NiVector3& v){
 const auto& m=p->m_transformWorld.rotate.cr;float scale=p->m_transformWorld.scale;
 if(fabsf(scale)<.001f)scale=1;
 return {(m[0][0]*v.x+m[1][0]*v.y+m[2][0]*v.z)/scale,
  (m[0][1]*v.x+m[1][1]*v.y+m[2][1]*v.z)/scale,
  (m[0][2]*v.x+m[1][2]*v.y+m[2][2]*v.z)/scale};
}
float RestZ(UInt8* n,const char*){return ((NiAVObject*)n)->rest;}
UInt8* FindTyreBone(UInt8*,const char*){return nullptr;}
namespace PuncturedTyre {NiNode* Find(NiAVObject*){return nullptr;}float Drop(NiNode*,float v){return 4*v;}}
UInt8* NodeWheel(UInt8* r,const char* name,float,float travel){
 auto node=(NiAVObject*)LookupNode(r,name);if(!node)return nullptr;
 node->m_transformLocal.translate.z=node->rest+travel;++nodeWrites;
 node->m_transformWorld.translate=node->m_transformLocal.translate;return (UInt8*)node;
}
namespace SceneQueries {
GroundQueryStats counters;UInt32 rejected=0;
const GroundQueryStats& Stats(){return counters;}
UInt32 RejectCount(){return rejected;}
void RestoreTelemetry(const GroundQueryStats& before,UInt32 rejects){counters=before;rejected=rejects;}
bool ProbeGroundSelected(const Context& ctx,const GroundRequest& r,const GroundOutputs& out){
 assert(ctx.frame==currentFrame&&r.filterInfo==37&&r.ignoreA&&r.ignoreB);
 assert(r.policy&&r.policy->suspensionShadow&&!r.policy->parkedSupport&&!r.policy->visualWheelSupport);
 assert(r.policy->above==120&&r.policy->below==350);
 assert(out.material&&out.trace&&!out.baseForm&&!out.ownerRefID&&!out.body&&!out.normal);
 ++rayCalls;++counters.rays;rejected+=3;
 *out.height=floorZ+slopeX*r.position.x+slopeY*r.position.y;*out.material=2;
 auto& t=*out.trace;t=GroundContactTrace();t.normal={-slopeX,-slopeY,1};
 t.candidates=2;t.surfaceClass=contactClass;t.ownerRefID=19;t.ownerBaseID=20;t.layer=1;
 t.collisionType=1;t.motionType=5;t.frame=currentFrame;
 if(missMod&&rayCalls%missMod==0){t.budget=1;return false;}return true;
}
}
SceneQueries::Context CurrentSceneQueryContext(){return {nullptr,currentFrame,nullptr};}
bool ProbeGroundSelected(float x,float y,float z,UInt32 fi,float* height,int* material,
 TESForm** base,TESObjectREFR* a,TESObjectREFR* b,UInt32* owner,UInt8** body,NiVector3* normal,
 GroundContactTrace* trace,const GroundProbePolicy* policy){
 return SceneQueries::ProbeGroundSelected(CurrentSceneQueryContext(),{{x,y,z},fi,a,b,policy},
  {height,material,base,owner,body,normal,trace});
}
}
'''
checks = r'''
using namespace Drivables;
uint64_t digest=1469598103934665603ull;
void Number(double v){uint64_t bits;std::memcpy(&bits,&v,8);digest=(digest^bits)*1099511628211ull;}
void Observe(){
 const auto& s=Inspect::s_suspensionShadow;
 for(double v:{double(s.refID),double(s.baseID),double(s.mount),double(s.solveFrame),
  double(s.stableTime),double(s.mountCaptured),double(s.perfFrames),double(s.perfRays),
  double(s.perfCandidates),double(s.perfSolved),double(s.perfBudget),double(s.perfBusy),
  double(s.perfInvalid),s.perfMicros,s.perfMaxMicros,double(s.authorityFrames),double(s.authorityFallbacks),
  double(s.envelopeViolations),double(s.renderLogTimer),double(s.authorityLogTimer),
  double(s.envelopeLogTimer),double(s.envelopeViolationCooldown),double(s.bumpLogTimer),
  double(s.bumpQuietTime),double(s.bumpViolationCooldown),double(s.wrenchLogTimer),double(s.wrenchViolationCooldown),
  double(s.bumpPeakDepth),double(s.bumpPeakVz),double(s.bumpPeakFrame),double(s.bumpEpisode),double(s.bumpEpisodeActive)})Number(v);
 for(int w=0;w<4;++w){const auto& c=s.wheel[w];
  for(double v:{double(c.valid),double(c.contact.valid),double(c.contact.sample),double(c.contact.requiredLength),
   double(c.contact.normalTravelPerUnit),double(c.contact.identity.surface),double(c.contact.identity.ownerRefID),
   double(c.travel.valid),double(c.travel.clampedLength),double(c.travel.renderTravel),double(c.travel.unresolvedLength),
   double(c.solvedCentre.x),double(c.solvedCentre.y),double(c.solvedCentre.z),double(s.previous[w].valid),
   double(s.previous[w].sample),double(s.lastRequired[w]),double(s.lastValid[w]),double(s.authorityRender[w]),
   double(s.authorityRenderValid[w]),double(nodes[w].m_transformLocal.translate.z)})Number(v);
 }
 for(auto& a:Inspect::s_suspensionShadowMount){Number(a.valid);Number(a.refID);Number(a.mount);Number(a.shell.z);for(float v:a.required)Number(v);}
 for(unsigned char c:logs)Number(c);logs.clear();Number(rayCalls);Number(nodeWrites);
}
int main(){
 s_cfg.nodeWheels=s_cfg.havokDrive=s_cfg.oneBody=s_cfg.suspensionRenderShadow=1;
 s_cfg.wheelHalfWidthF=s_cfg.wheelHalfWidthR=8;s_cfg.wheelRadF=s_cfg.wheelRadR=28;
 s_cfg.restLenF=s_cfg.restLenR=30;s_cfg.travelF=s_cfg.travelR=14;
 s_cfg.wheelTravelDownF=s_cfg.wheelTravelDownR=14;s_cfg.wheelTravelUpF=s_cfg.wheelTravelUpR=14;
 s_cfg.springCompressionF=s_cfg.springCompressionR=s_cfg.springDroopF=s_cfg.springDroopR=14;
 s_cfg.dynamicsFrontDistance=s_cfg.dynamicsRearDistance=80;s_cfg.dynamicsHalfTrack=40;
 s_cfg.suspensionHalfTrackF=s_cfg.suspensionHalfTrackR=40;
 s_cfg.suspensionWrenchLimit=1;s_cfg.hkSuspAngularAccel=s_cfg.hkSuspAngularSpeed=1;
 TESForm base{51};TESObjectREFR veh{42,&base};PlayerCharacter player;
 for(int w=0;w<4;++w){nodes[w].m_parent=&parents[w<2?w:2];nodes[w].m_transformLocal.translate={w<2?80.f:-80.f,(w&1)?-40.f:40.f,28};nodes[w].m_transformWorld=nodes[w].m_transformLocal;}
 ResetSuspensionContactShadow(&veh);
 SceneQueries::counters.rays=77;SceneQueries::rejected=99;
 for(unsigned step=0;step<2400;++step){
  ++currentFrame;float dt=1/75.f;
  if(step==90)assert(Inspect::s_suspensionShadow.mountCaptured);
  if(step%200==199){ResetSuspensionContactShadow(&veh);++veh.refID;}
  s_cur=step%67==66?&otherSession:&s_playerSession;
  s_aiDriving=step%71==70;s_fCalibrated=step%73!=72;s_landingGate.flight=step%79==78;
  s_playerSession.passiveMotion=step%83==82;s_rollover=step%89==88;
  s_hkFrame.upDot=step%97==96?.4f:1;
  //leave the first capture window steady; later frames exercise contact history and rejection
  floorZ=step<120?0:std::sin(step*.01f)*3;slopeX=step<120?0:std::sin(step*.002f)*.1f;
  missMod=step%109>99?3:0;contactClass=step%113>110?3:1;
  shell.m_transformWorld.scale=step%127==126?0:1;
  if(step%131==130)shell.m_transformWorld.rotate.cr[0][0]=std::numeric_limits<float>::quiet_NaN();
  else shell.m_transformWorld.rotate.cr[0][0]=1;
  s_dynamics.patch[0].steer=step<120?0:std::sin(step*.03f)*.4f;
  s_dynamics.patch[1].steer=s_dynamics.patch[0].steer;
  if(step<120){s_cur=&s_playerSession;s_aiDriving=false;s_fCalibrated=true;
   s_landingGate.flight=s_playerSession.passiveMotion=s_rollover=false;s_hkFrame.upDot=1;}
  unsigned raysBefore=rayCalls;
  UpdateSuspensionContactShadow(&veh,&player,37,dt);
  assert(rayCalls-raysBefore==0||rayCalls-raysBefore==20);
  assert(SceneQueries::counters.rays==77&&SceneQueries::rejected==99);
  s_cfg.suspensionContactAuthority=step%3==0;
  bool ready=SuspensionAuthorityFrameReady(&veh);
  if(ready){assert(Inspect::s_suspensionShadow.solveFrame==currentFrame);for(int w=0;w<4;++w)assert(Inspect::s_suspensionShadow.wheel[w].valid);}
  SuspensionWheelVisualFrame visual;
  for(int w=0;w<4;++w){visual.node[w]=(UInt8*)&nodes[w];visual.support[w]=1;visual.travelCap[w]=14;}
  const char* failure=nullptr;missingNode=step%137==136?2:99;s_tyreDeflate[0]=step%139==138?.5f:0;
  bool posed=PoseSuspensionAuthorityWheels(&veh,(UInt8*)&shell,dt,visual,failure);
  if(posed){assert(ready&&!failure);for(int w=0;w<4;++w)assert(std::fabs(visual.appliedTravel[w])<=14);}
  else {assert(failure);if(s_cfg.suspensionContactAuthority)Fallback(&veh,failure,dt);}
  TraceWheelTravelEnvelope(&veh,(UInt8*)&shell,visual,posed,failure,dt);
  float clearance[4]={1,2,3,4};bool valid[4]={true,false,true,true};
  TraceSuspensionRenderShadow(&veh,visual,clearance,valid,dt);
  s_hkBumpFrame.enabled=true;s_hkBumpFrame.depth[0]=step%60<40?.1f:0;
  s_hkBumpFrame.rawDepth[0]=s_hkBumpFrame.depth[0];s_hkBumpFrame.totalForce=100;s_hkBumpFrame.forceLimit=200;
  s_hkBumpFrame.bodyScale=s_hkBumpFrame.angularScale=1;s_hkBumpFrame.wrenchEnabled=true;s_hkBumpFrame.wrenchValid=step%151!=150;
  s_hkBumpFrame.angularAccelerationLimit=1;s_hkBumpFrame.angularSpeedLimit=1;
  s_fVertVel=step<120?0:std::sin(step*.05f);TraceSuspensionBump(&veh,dt);
  Observe();
 }
 s_cur=&s_playerSession;s_aiDriving=false;s_playerSession.passiveMotion=false;
 s_fCalibrated=true;s_landingGate.flight=s_rollover=false;s_hkFrame.upDot=1;
 shell.m_transformWorld.scale=1;shell.m_transformWorld.rotate.cr[0][0]=1;
 s_fVertVel=0;missMod=0;contactClass=1;floorZ=slopeX=slopeY=0;
 s_dynamics.patch[0].steer=s_dynamics.patch[1].steer=0;
 ResetSuspensionContactShadow(&veh);
 for(unsigned i=0;i<400;++i){++currentFrame;UpdateSuspensionContactShadow(&veh,&player,37,1/75.f);Observe();}
 assert(Inspect::s_suspensionShadow.perfFrames==400%375&&Inspect::s_suspensionShadow.mountCaptured);
 s_cur=&otherSession;unsigned serial=Inspect::s_suspensionShadowSerial;ResetSuspensionContactShadow(nullptr);
 assert(Inspect::s_suspensionShadowSerial==serial);
 s_cur=&s_playerSession;s_aiDriving=false;ResetSuspensionContactShadow(nullptr);
 assert(!Inspect::s_suspensionShadow.refID);
 printf("2800 suspension frames %016llx\n",(unsigned long long)digest);
}
'''
with tempfile.TemporaryDirectory(prefix='suspension-runtime-') as tmp:
    outputs = []
    for label, core in [('baseline', before), ('extracted', after)]:
        if label == 'baseline':
            code = 'namespace Drivables {\n' + between(core, '\tstatic const char* const kSuspensionShadowWheel', '\tbool ProbeTandemSideGround(')
            code += between(core, '\tstatic void LogSuspensionBump(', '\tenum WheelClearanceSample')
            fallback = between(core, '\t\t\t\t\tif (contactAuthority) {\n\t\t\t\t\t\ts_suspensionShadow.authorityFallbacks++', '\n\t\t\t\t}\n\t\t\t\tbool wheelieTouchdown')
            code += 'void Fallback(TESObjectREFR* veh,const char* authorityFailure,float dt){' + fallback[fallback.index('{')+1:fallback.rfind('}')] + '}\n}\nnamespace Inspect=Drivables;\n'
        else:
            code = module[module.index('namespace Drivables::SuspensionRuntime'):]
            code += 'namespace Drivables {\n' + between(core, '\tusing SuspensionRuntime::SuspensionCompressionLimit;', '\tbool ProbeTandemSideGround(')
            code += between(core, '\tstatic void TraceSuspensionBump(', '\tstatic bool PoseMotorcycleContacts(')
            code += 'using SuspensionRuntime::Fallback;\n}\nnamespace Inspect=Drivables::SuspensionRuntime;\n'
        cpp = Path(tmp, label + '.cpp')
        run_checks = checks if label == 'baseline' else checks.replace('SuspensionAuthorityFrameReady(&veh)', 'SuspensionRuntime::Ready(&veh,s_cfg)')
        cpp.write_text(fixture + code + run_checks)
        for mode, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
            exe = Path(tmp, label + '-' + mode)
            subprocess.run(['g++', '-std=c++17', '-I', str(root), *flags, str(cpp), '-o', str(exe)], check=True)
            outputs.append(subprocess.check_output([str(exe)], text=True))
            print(label, mode, outputs[-1].strip())
    assert len(set(outputs)) == 1, outputs
