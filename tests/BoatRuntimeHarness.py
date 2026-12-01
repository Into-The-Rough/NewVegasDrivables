"""Replay the complete boat owner and actual core bridges against 3fd4d6cb."""
from pathlib import Path
import argparse, os, subprocess, tempfile
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--native',action='store_true');p.add_argument('--core',type=Path,default=ROOT/'Drivables.cpp');a=p.parse_args()
old=subprocess.check_output(['git','show','3fd4d6cb:Drivables.cpp'],cwd=ROOT,text=True)
core=a.core.read_text();owner=(ROOT/'drivables/BoatRuntime.cpp').read_text()
assert 'namespace BoatRuntimeAccess' in core,'select actual integrated source or explicit --core preview'
assert 'CoreState' not in owner and 's_cur' not in owner
def block(s,m):
 x=s.index(m);y=s.index('{',x)+1;d=1
 while d:d+=(s[y]=='{')-(s[y]=='}');y+=1
 return s[x:y]
def strip(s):return '\n'.join(x for x in s.splitlines()if not x.startswith(('#include','#pragma once')))
fixture=r'''
#include <algorithm>
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include <xmmintrin.h>
#include <type_traits>
#define ThisCall NativeThisCall
#define CdeclCall NativeCdeclCall
#include "internal/base_defs.h"
#undef ThisCall
#undef CdeclCall
#else
#define __cdecl
#define __fastcall
#endif
#include "drivables/Config.h"
#include "drivables/BoatRuntime.h"
#include "drivables/BoatRuntimeAccess.h"
#include "drivables/BoatSpray.h"
#include "drivables/HavokMotionApi.h"
#include "drivables/DrivetrainRuntime.h"
#include "drivables/PlanarMotionRuntime.h"
#include "dynamics/HavokUnits.h"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <limits>
#include <vector>
#include <string>
static std::vector<std::uint32_t> events;
static bool followerContinues=true,followerCancelled=false;
void Word(std::uint32_t v){assert(!followerCancelled);events.push_back(v);}void F(float x){std::uint32_t v;std::memcpy(&v,&x,4);Word(v);}
struct NiVector3 {float x,y,z;NiVector3(){}NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiMatrix33 {float cr[3][3];operator const float*()const{return &cr[0][0];}};
struct NiTransform {NiMatrix33 rotate;NiVector3 translate;float scale;};
struct NiUpdateData {float timePassed;bool updateControllers,isMultiThreaded;unsigned char byte06;bool updateGeomorphs,updateShadowScene;unsigned char pad[3];NiUpdateData(){std::memset(this,0,sizeof(*this));}};
struct NiFixedString {const char*value;static NiFixedString Intern(const char*s){Word(10);Word(s[4]=='P'?1:s[4]=='H'?3:2);return{s};}};
class NiAVObject {
 char padding[0x30]{};
public:
 virtual NiAVObject* GetObjectByName(NiFixedString*);
 virtual void UpdateDownwardPass(const NiUpdateData&,UInt32);
 NiTransform m_transformLocal,m_transformWorld;
 unsigned id=0;
};
struct alignas(16) AlignedVector4 {float x,y,z,w;AlignedVector4():x(0),y(0),z(0),w(0){}AlignedVector4(float a,float b,float c,float d):x(a),y(b),z(c),w(d){}};
struct Swept {hkVector4 centerOfMass0,centerOfMass1;unsigned char rest[0x30];};
struct MotionState {unsigned char transform[0x40];Swept sweptTransform;unsigned char tail[0x20];};
class hkpRigidBody {public:unsigned char prefix[0xE0];struct Motion {unsigned char prefix[0x10];MotionState motionState;float inertia[3],bodyMassInv;hkVector4 linVelocity,angVelocity;}motion;};
#ifdef _MSC_VER
static_assert(sizeof(UInt32)==4);static_assert(offsetof(NiAVObject,m_transformLocal)==0x34);static_assert(offsetof(NiAVObject,m_transformWorld)==0x68);
static_assert(offsetof(hkpRigidBody,motion)==0xE0);static_assert(offsetof(hkpRigidBody::Motion,bodyMassInv)==0xCC);static_assert(offsetof(hkpRigidBody::Motion,linVelocity)==0xD0);static_assert(offsetof(hkpRigidBody::Motion,angVelocity)==0xE0);
#endif
static_assert(offsetof(MotionState,sweptTransform)+offsetof(Swept,centerOfMass1)==0x50);
struct TESObjectCELL {unsigned id=4;};
struct TESObjectREFR {UInt32 refID=77;TESObjectCELL* parentCell;NiVector3 position;};
struct PlayerCharacter {static PlayerCharacter* GetSingleton();};
struct WaterSurfaceManager {static NiAVObject* GetWaterWade();};
struct TES {WaterSurfaceManager*waterManager;static TES* GetSingleton();};
static unsigned scenario=0,query=0,detail=2,stamps=0,steps=0,lookups=0,totalStamps=0,totalProps=0,totalRudders=0,totalLogs=0;static bool haveTes=true,haveManager=true,havePlayer=true,haveWade=true,active=true,propPresent=true,rudderPresent=true;
static NiAVObject nodes[6];static int helmSide=0;static unsigned helmLookups=2;static hkpRigidBody body;static TESObjectCELL cell;static TESObjectREFR vehicle;static PlayerCharacter player;static WaterSurfaceManager manager;static TES tes;
TES* TES::GetSingleton(){Word(20);return haveTes?&tes:nullptr;}
PlayerCharacter* PlayerCharacter::GetSingleton(){Word(21);return havePlayer?&player:nullptr;}
NiAVObject* WaterSurfaceManager::GetWaterWade(){Word(22);return haveWade?&nodes[0]:nullptr;}
namespace Drivables {
constexpr float kGameUnitsPerHavok=HavokUnits::kGameUnitsPerPosition;constexpr UInt32 kAddr_MakeZRotation=0x4A0C90;
struct Bank {
 BoatDynamics::State boatMotion;Config cfg;bool passiveMotion=false;
 DrivingDynamics::State dynamics;DrivetrainRuntime::State drivetrain;PlanarMotionRuntime::State planarMotion;
 float heading=0,vertical=0;bool airborne=false;
 UInt32 departingRiderID=0,departingRiderGroup=0,hkProxyID=0;bool impactBailoutPending=false,balanceBailoutPending=false,hkLive=false;
 struct Balance{}riderBalance;void*hkBody=nullptr;void*hkWorldObj=nullptr;NiAVObject*hkRoot=nullptr;TESObjectREFR*hkRef=nullptr;
};
static Bank banks[2];static Bank*s_cur=&banks[0];static bool s_engineOn=true;static float s_hkImpScale=1;static hkpRigidBody*s_hkBody=&body;static NiAVObject*s_hkRoot=&nodes[0];
struct Basis{float fwdX=1,fwdY=0,leftX=0,leftY=1;}s_hkFrame;
#define s_cfg (s_cur->cfg)
#define s_dynamics (s_cur->dynamics)
#define s_fSpeedAlpha (s_cur->planarMotion.fSpeedAlpha)
#define s_fAlpha (s_cur->planarMotion.fAlpha)
#define s_heading (s_cur->heading)
#define s_airborne (s_cur->airborne)
#define s_fVertVel (s_cur->vertical)
namespace BoatSpray {void Emit(TESObjectREFR*,NiAVObject*,const Hull&,WaterAt,float){assert(!"spray is off on the replayed hulls");}}
bool HkActive(){Word(1);return active;}
int SteerIdleSide(UInt32 r){assert(r==77);Word(31);return helmSide;}
void SnapshotFeedback(){F(s_dynamics.forward);F(s_dynamics.left);F(s_dynamics.yawRate);Word(std::uint32_t(s_dynamics.direction));Word(s_dynamics.gear);Word(s_dynamics.parkingBrake);F(s_dynamics.engineOmega);F(s_cur->drivetrain.rpm);F(s_cur->planarMotion.speed);Word(s_cur->drivetrain.gear);F(s_cur->drivetrain.clutch);F(s_cur->drivetrain.torqueNorm);F(s_cur->drivetrain.driveWheelMS);F(s_heading);Word(s_airborne);}
namespace SceneQueries {
bool ProbeWaterHeight(const NiVector3&p,TESObjectCELL*c,float&height){assert(c==&cell);Word(2);F(p.x);F(p.y);F(p.z);SnapshotFeedback();++query;bool water=((scenario>>(query%8))&1)==0; height=68.f+float(int(scenario%7)-3)*5.f+std::sin(p.x*.001f)*2.f;F(height);Word(water);return water;}
}
using SceneQueries::ProbeWaterHeight;
void HkApplyBodyImpulse(const hkVector4&linear,const hkVector4&angular){Word(3);for(float x:{linear.x,linear.y,linear.z,linear.w,angular.x,angular.y,angular.z,angular.w})F(x);
 body.motion.linVelocity.x+=linear.x*body.motion.bodyMassInv;body.motion.linVelocity.y+=linear.y*body.motion.bodyMassInv;body.motion.linVelocity.z+=linear.z*body.motion.bodyMassInv;
 body.motion.angVelocity.x+=angular.x*body.motion.bodyMassInv;body.motion.angVelocity.y+=angular.y*body.motion.bodyMassInv;body.motion.angVelocity.z+=angular.z*body.motion.bodyMassInv;
 //boundary values intentionally expose an early feedback snapshot
 s_cur->planarMotion.fvWX+=.25f;s_cur->planarMotion.fvWY-=.125f;s_fSpeedAlpha+=.02f;s_fAlpha+=.03f;
}
bool HkFollowerUpdate(TESObjectREFR*p,float dt){assert(p==&vehicle);Word(4);F(dt);SnapshotFeedback();if(!followerContinues){followerCancelled=true;s_hkRoot=reinterpret_cast<NiAVObject*>(std::uintptr_t(1));}return followerContinues;}
void HkPoseVehicle(TESObjectREFR*p){assert(p==&vehicle);Word(5);s_fAlpha+=.1f;s_heading=s_fAlpha;s_hkRoot=&nodes[1];s_fVertVel+=.5f;SnapshotFeedback();}
}
NiAVObject* NiAVObject::GetObjectByName(NiFixedString*n){++lookups;Word(6);Word(id);if(n->value[4]=='H'){assert(helmLookups==3&&lookups==3);return &nodes[5];}bool prop=n->value[4]=='P';Word(prop);assert(id==(prop?1u:2u));if(prop){Drivables::s_hkRoot=&nodes[2];return propPresent?&nodes[3]:nullptr;}return rudderPresent?&nodes[4]:nullptr;}
void NiAVObject::UpdateDownwardPass(const NiUpdateData&data,UInt32 flags){assert(lookups==helmLookups&&!data.updateControllers&&!data.timePassed&&!flags);if(id==3)++totalProps;else ++totalRudders;Word(8);Word(id);for(auto&row:m_transformLocal.rotate.cr)for(float f:row)F(f);Drivables::s_cur->dynamics.forward+=.125f;Drivables::s_cur->vertical+=.25f;}
static int __cdecl Detail(int flag){assert(flag==0);Word(23);return int(detail);}
static void __fastcall Stamp(WaterSurfaceManager*m,void*,float x,float y,float z,float size){assert(m==&manager);Word(24);F(x);F(y);F(z);F(size);++stamps;++totalStamps;Drivables::SnapshotFeedback();}
static void __fastcall Rotate(NiMatrix33*m,void*,float angle){Word(7);F(angle);m->cr[0][0]=std::cos(angle);m->cr[0][1]=std::sin(angle);m->cr[0][2]=0;m->cr[1][0]=-std::sin(angle);m->cr[1][1]=std::cos(angle);m->cr[1][2]=0;m->cr[2][0]=0;m->cr[2][1]=0;m->cr[2][2]=1;}
template<class T> T CdeclCall(UInt32 address,int flag){assert(address==0x4DC060);
#ifdef _MSC_VER
 return NativeCdeclCall<T>((UInt32)&Detail,flag);
#else
 return T(Detail(flag));
#endif
}
void ThisCall(UInt32 address,WaterSurfaceManager*m,float x,float y,float z,float size){assert(address==0x4E8510);
#ifdef _MSC_VER
 NativeThisCall<void>((UInt32)&Stamp,m,x,y,z,size);
#else
 Stamp(m,nullptr,x,y,z,size);
#endif
}
void ThisCall(UInt32 address,NiMatrix33*m,float angle){assert(address==0x4A0C90);
#ifdef _MSC_VER
 NativeThisCall<void>((UInt32)&Rotate,m,angle);
#else
 Rotate(m,nullptr,angle);
#endif
}
void Log(const char*,UInt32 id,int wet,double depth,double forward,double vertical,double throttle,double steer,double up,double lift){++totalLogs;assert(forward==Drivables::s_cur->dynamics.forward&&vertical==Drivables::s_cur->vertical);Word(9);Word(std::uint32_t(id));Word(wet);for(double x:{depth,forward,vertical,throttle,steer,up,lift})F(float(x));}
void Log(const char*,UInt32 id,UInt32 proxy){Word(30);Word(std::uint32_t(id));Word(std::uint32_t(proxy));}
'''
frozen=block(old,'static void StepBoat(');spin='state.propAngle + state.throttle * 30.0f * dt';assert frozen.count(spin)==1
#a powered engine idles the fan, which winds up and coasts down
fixture+='\nnamespace Drivables::Frozen {\n'+frozen.replace(spin,'state.propAngle + BoatDynamics::SpinFan(state, (powered ? BoatDynamics::kPropIdle : 0) + state.throttle, dt) * 30.0f * dt')+'\n}\n'
fixture+=strip(owner)+'\nnamespace Drivables {\n'+block(core,'namespace BoatRuntimeAccess')+'\nnamespace Integrated {\n'+block(core,'static bool StepBoat(')+'\n}\n'
for name,source in [('Frozen',old),('Integrated',core)]:
 full=block(source,'static bool VehicleStep(')
 branch=block(full,'if (s_cfg.boat)')
 fixture+='namespace '+name+' { bool Dispatch(TESObjectREFR*veh,float dt,float throttle,float steerInput){'+branch+'return false;} }\n'
parked=(ROOT/'drivables/ParkedVehicles.cpp').read_text()
parked_old=subprocess.check_output(['git','show','3fd4d6cb:drivables/ParkedVehicles.cpp'],cwd=ROOT,text=True)
assert block(parked,'bool ResumeUnoccupiedCoast(')==block(parked_old,'bool ResumeUnoccupiedCoast(')
fixture+='''using VehicleSessionState=Bank;
namespace VehicleBailout {using BalanceLossState=Bank::Balance;}
struct UnoccupiedCoastSlot {Bank bank;struct{bool active=false;UInt32 vehRefID=0;}state;};
constexpr int kMaxUnoccupiedCoasts=2;UnoccupiedCoastSlot s_unoccupiedCoasts[kMaxUnoccupiedCoasts];
'''
fixture+=block(parked,'static UnoccupiedCoastSlot* FindUnoccupiedCoast(')+'\n'+block(parked,'bool ResumeUnoccupiedCoast(')+'\n'
fixture+=r'''
void Snapshot(){auto&s=s_cur->boatMotion;for(float f:{s.throttle,s.steer,s.propAngle,s.logTime,s.wakeTime,s.wakeDistance,s.helmAngle,s.propSpeed})F(f);SnapshotFeedback();for(auto&n:nodes){for(auto&row:n.m_transformLocal.rotate.cr)for(float f:row)F(f);}for(float f:{body.motion.linVelocity.x,body.motion.linVelocity.y,body.motion.linVelocity.z,body.motion.angVelocity.x,body.motion.angVelocity.y,body.motion.angVelocity.z})F(f);}
void Prepare(unsigned test){followerContinues=true;followerCancelled=false;events.clear();scenario=test;query=stamps=0;s_cur=&banks[test%2];*s_cur=Bank{};s_cfg.boat=1;s_cfg.topSpeed=630+float(test%3)*20;s_cfg.reverseMax=175;s_cfg.engineIdleRPM=700;s_cfg.engineRedlineRPM=1800;
 s_cur->passiveMotion=(test%5)==0;s_engineOn=(test%7)!=0;s_cur->boatMotion={.2f,-.3f,.7f,test%3?2.f:0,.08f,.3f};s_dynamics.direction=test%2?-1:1;s_dynamics.forward=-12;s_dynamics.left=8;s_dynamics.gear=3;s_dynamics.parkingBrake=true;s_dynamics.engineOmega=50;
 s_cur->drivetrain.rpm=100;s_cur->planarMotion.speed=-99;s_heading=-3;s_airborne=true;s_cur->planarMotion.fvWX=float(int(test%21)-10);s_cur->planarMotion.fvWY=float(int(test%7)-3);s_fSpeedAlpha=.2f;s_fAlpha=.3f;s_fVertVel=-2;
 s_hkBody=&body;s_hkRoot=&nodes[0];s_hkImpScale=test%4?1.f:2.f;active=true;s_hkFrame={1,.1f,-.1f,1};
 for(unsigned i=0;i<6;++i){nodes[i].id=i;nodes[i].m_transformLocal.rotate={{{1,0,0},{0,1,0},{0,0,1}}};nodes[i].m_transformLocal.translate={0,0,0};nodes[i].m_transformLocal.scale=1;nodes[i].m_transformWorld=nodes[i].m_transformLocal;}
 nodes[0].m_transformWorld.translate={float(test%13),float(test%17),test%11==0?20.f:0.f};nodes[0].m_transformWorld.scale=test%4==0?.8f:1;
 float angle=float(int(test%9)-4)*.1f;nodes[0].m_transformWorld.rotate={{{std::cos(angle),-std::sin(angle),0},{std::sin(angle),std::cos(angle),0},{0,0,test%19==0?-1.f:1.f}}};
 body={};body.motion.bodyMassInv=1.f/(800.f+float(test%11)*100.f);body.motion.motionState.sweptTransform.centerOfMass1=hkVector4(1,2,4,0);
 body.motion.linVelocity=hkVector4(float(int(test%25)-12)*2,1,-.1f,0);body.motion.angVelocity=hkVector4(.01f,-.02f,.03f,0);
 vehicle.refID=77;vehicle.parentCell=&cell;vehicle.position={0,0,0};tes.waterManager=&manager;
 haveTes=test%23!=0;haveManager=test%29!=0;if(!haveManager)tes.waterManager=nullptr;havePlayer=test%31!=0;haveWade=test%37!=0;detail=test%4;propPresent=test%3!=0;rudderPresent=test%5!=0;
}
void Run(unsigned test,bool own){Prepare(test);for(unsigned frame=0;frame<8;++frame){s_hkRoot=&nodes[0];lookups=0;float dt=frame==0?.09f:frame==3?.001f:.02f;float throttle=float(int(test%9)-4)*.4f;float steer=float(int((test/9)%9)-4)*.4f;
 bool result=own?Integrated::Dispatch(&vehicle,dt,throttle,steer):Frozen::Dispatch(&vehicle,dt,throttle,steer);assert(result);Snapshot();++steps;}}
void Guards(unsigned test,bool own){Prepare(test);TESObjectREFR*v=&vehicle;float dt=.02f;s_hkRoot=reinterpret_cast<NiAVObject*>(std::uintptr_t(1));
 switch(test){case 0:v=nullptr;break;case 1:active=false;break;case 2:dt=0;break;case 3:dt=-1;break;case 4:dt=std::numeric_limits<float>::quiet_NaN();break;case 5:dt=std::numeric_limits<float>::infinity();break;case 6:body.motion.bodyMassInv=0;break;case 7:body.motion.bodyMassInv=-1;break;case 8:body.motion.bodyMassInv=std::numeric_limits<float>::quiet_NaN();break;case 9:body.motion.bodyMassInv=std::numeric_limits<float>::infinity();break;case 10:s_hkImpScale=0;break;case 11:s_hkImpScale=-1;break;case 12:s_hkImpScale=std::numeric_limits<float>::quiet_NaN();break;case 13:s_hkImpScale=std::numeric_limits<float>::infinity();break;}
 auto before=s_cur->boatMotion;bool result=own?Integrated::Dispatch(v,dt,1,1):Frozen::Dispatch(v,dt,1,1);assert(result&&query==0&&stamps==0);assert(std::memcmp(&before,&s_cur->boatMotion,sizeof(before))==0);Snapshot();}
void Cancelled(unsigned test){Prepare(test);followerContinues=false;lookups=0;auto props=totalProps,rudders=totalRudders,logs=totalLogs;assert(!Integrated::Dispatch(&vehicle,.02f,1,1));assert(followerCancelled&&!lookups&&props==totalProps&&rudders==totalRudders&&logs==totalLogs);}
void Helm(){for(int side:{1,-1,0}){Prepare(4);s_engineOn=true;s_cur->passiveMotion=false;s_cfg.helmTurn=20;helmLookups=3;helmSide=side;float elapsed=0;
 for(unsigned frame=0;frame<8;++frame){s_hkRoot=&nodes[0];lookups=0;float dt=frame==0?.09f:frame==3?.001f:.02f;elapsed+=std::min(dt,.05f);assert(Integrated::Dispatch(&vehicle,dt,1,.8f));}
 float expected=side*20*.017453293f*std::min(1.f,elapsed/.2f);float angle=s_cur->boatMotion.helmAngle;
 assert(std::fabs(angle-expected)<1e-4f&&std::fabs(nodes[5].m_transformLocal.rotate.cr[0][1]-std::sin(angle))<1e-5f);}
 helmLookups=2;helmSide=0;Prepare(4);s_hkRoot=&nodes[0];lookups=0;Integrated::Dispatch(&vehicle,.02f,1,1);assert(nodes[5].m_transformLocal.rotate.cr[0][1]==0);}
void Copies(){Prepare(3);auto expected=s_cur->boatMotion;UnoccupiedCoastSlot*slot=&s_unoccupiedCoasts[0];
'''
copy_start=parked.index('slot->bank = *s_cur;');copy_end=parked.index('\n',parked.index('slot->bank.passiveMotion = true;',copy_start))
fixture+=parked[copy_start:copy_end]+'\n'
fixture+=r'''
 slot->state.active=true;slot->state.vehRefID=77;slot->bank.hkProxyID=88;slot->bank.hkLive=true;slot->bank.hkBody=&body;slot->bank.hkRoot=&nodes[0];
 assert(std::memcmp(&expected,&slot->bank.boatMotion,sizeof(expected))==0&&slot->bank.passiveMotion);
 Bank destination;assert(ResumeUnoccupiedCoast(77,destination));assert(std::memcmp(&expected,&destination.boatMotion,sizeof(expected))==0&&!destination.passiveMotion&&!destination.hkLive&&!destination.hkBody&&!destination.hkRoot&&destination.hkProxyID==88);
 BoatDynamics::State empty;assert(std::memcmp(&empty,&slot->bank.boatMotion,sizeof(empty))==0&&!slot->state.active);
}
}
int main(){using namespace Drivables;unsigned long long words=0;
 auto compare=[&](unsigned t,const std::vector<std::uint32_t>&expected){if(events!=expected){size_t i=0;while(i<events.size()&&i<expected.size()&&events[i]==expected[i])++i;printf("FAIL case %u word %zu expected %u got %u sizes %zu/%zu\n",t,i,i<expected.size()?expected[i]:0,i<events.size()?events[i]:0,expected.size(),events.size());return false;}words+=events.size();return true;};
 for(unsigned t=0;t<1800;++t){Run(t,false);auto expected=events;Run(t,true);if(!compare(t,expected))return 1;}
 for(unsigned t=0;t<14;++t){Guards(t,false);auto expected=events;Guards(t,true);if(!compare(1800+t,expected))return 1;}
 for(unsigned t=0;t<16;++t)Cancelled(t);
 Helm();Copies();assert(totalStamps>0&&totalProps>0&&totalRudders>0&&totalLogs>0);printf("boat runtime: 1814 exact owner/coordinator scenarios, %llu ordered words, %u frame executions; 14 inaccessible-root guards; actual coast copy/remount/reset; %u stamps/%u prop/%u rudder/%u logs\n",words,steps,totalStamps,totalProps,totalRudders,totalLogs);
 puts("boat helm: the bar eases to each steer pose across the idle crossfade and stays put on hulls with no helm turn");
 puts("boat continuation: 16 cancelled follower placements stop before pose, scene lookups, propeller/rudder writes and logs");
}
'''
work=ROOT/'build/core_to_10000/boat_runtime/replay'/('native'if a.native else 'host');work.mkdir(parents=True,exist_ok=True);(work/'replay.cpp').write_text(fixture)
with tempfile.TemporaryDirectory(prefix='run-',dir=work if a.native else None)as directory:
 directory=Path(directory);cpp=directory/'replay.cpp';cpp.write_text(fixture)
 def win(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
 for mode,flags in ([('optimized',['/O2','/fp:precise']),('rtc',['/Od','/RTC1','/fp:precise'])]if a.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]):
  exe=directory/(mode+('.exe'if a.native else ''))
  if a.native:
   command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
   bat=directory/(mode+'.bat');bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=directory,check=True)
  else:subprocess.run([os.environ.get('CXX','g++'),'-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
