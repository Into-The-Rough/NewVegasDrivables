"""Engine and ride stubs for the production vehicle weapon owner, used by FighterJetWeaponsHarness."""
fixture=r'''
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <cstddef>
#include <cmath>
#include <cstring>
#include <cassert>
#include <map>
#include <functional>
#include <limits>
#ifdef _MSC_VER
using UInt32=unsigned long;
#define NATIVE_EDX ,void*
#else
using UInt32=uintptr_t;
#define NATIVE_EDX
#define __cdecl
#define __thiscall
#define __fastcall
#endif
using UInt8=unsigned char;using SInt32=int;
void Log(const char* format,...){va_list args;va_start(args,format);vprintf(format,args);putchar('\n');va_end(args);}
struct NiVector3{float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiMatrix33{float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct NiTransform{NiMatrix33 rotate;NiVector3 translate;float scale=1;};
#pragma pack(push,4)
struct NiAVObject{char prefix[0x18]={};NiAVObject* m_parent=nullptr;char beforeLocal[0x34-0x18-sizeof(void*)]={};NiTransform m_transformLocal,m_transformWorld;};
struct NiCamera:NiAVObject{};
struct SceneGraph{char prefix[0xAC]={};NiCamera* camera=nullptr;};
#pragma pack(pop)
static_assert(offsetof(NiAVObject,m_transformWorld)==0x68);static_assert(offsetof(SceneGraph,camera)==0xAC);
struct TESForm{UInt32 refID=0;unsigned typeID=1;};
struct TESObjectREFR:TESForm{NiVector3 position;};struct Actor:TESObjectREFR{};
struct PlayerCharacter:Actor{static PlayerCharacter* GetSingleton();};struct TESObjectWEAP:TESForm{};
struct Sound{UInt32 soundKey=0xffffffff;};
PlayerCharacter firstPC,secondPC;PlayerCharacter* currentPC=&firstPC;
PlayerCharacter* PlayerCharacter::GetSingleton(){Log("player %u",currentPC==&firstPC?1:currentPC==&secondPC?2:0);return currentPC;}
constexpr unsigned kFormType_TESObjectWEAP=1;
#include "drivables/ShipWeapons.h"
#include "drivables/MissileRideAccess.h"
#include "drivables/SceneQueries.h"
#include "drivables/DrivingWeapons.h"
#include "drivables/DrivingWeaponsAccess.h"
NiAVObject root,node,parent;NiCamera camera;SceneGraph graph;SceneGraph* activeSceneGraph=&graph;
float rayFraction=1;bool rayHit=false,haveRoot=true,haveNode=true;
UInt8 bodyMarker;UInt8* driveBody=&bodyMarker;
NiAVObject* __cdecl FindNode(UInt8* from,const char* name){assert(from==(UInt8*)&root);Log("node %s",name);return haveNode?&node:nullptr;}
NiMatrix33* __fastcall Multiply(const NiMatrix33* a NATIVE_EDX,NiMatrix33* out,const NiMatrix33* b){
 Log("multiply");float temp[3][3];for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c)temp[r][c]=a->cr[r][0]*b->cr[0][c]+a->cr[r][1]*b->cr[1][c]+a->cr[r][2]*b->cr[2][c];std::memcpy(out->cr,temp,sizeof temp);return out;
}
namespace Drivables{
struct Config{bool rotor=true,hoverRigidFlight=true;UInt32 weaponLow=1,missileLow=2,nukeBay=0,weaponTier=1,vertibirdGun=0,vertibirdPayload=0;float nukeMinHeight=36;};Config s_cfg;
struct Bank{bool driveActive=true;UInt32 vehRefID=77;float recoil=0;Sound gunLoop;};Bank s_playerSession,otherBank;Bank* s_cur=&s_playerSession;
unsigned s_cycleAPGeneration=1;UInt32 s_vehRefID=77,s_mountPhase=0;float s_heading=.1f;bool s_aiDriving=false;
std::map<UInt32,TESForm*> forms;bool console=false,armed=false;unsigned tier=1,ammunition=2;
std::function<void()> onGun,onMissile;bool gunFails=false,missileFails=false;
unsigned shots=0,missiles=0,queues=0;
TESForm* LookupForm(UInt32 id){Log("lookup %u",(unsigned)id);auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
UInt32 SiblingFormID(TESObjectREFR* v,UInt32 low){Log("sibling %u %u",(unsigned)v->refID,(unsigned)low);return low;}
struct VehPersist{unsigned tier=1;};VehPersist persist;
VehPersist& Persist(UInt32 id,const Config&){Log("tier %u %u",(unsigned)id,tier);persist.tier=tier;return persist;}
bool UsesRotorcraftPresentation(const Config& c){return c.rotor;}
bool ConsoleIsOpen(){Log("console %u",console);return console;}
bool DriveByArmed(PlayerCharacter* pc){Log("armed %u %u",pc==&firstPC?1:pc==&secondPC?2:0,armed);return armed;}
void CornerMessage(const char* message){Log("message %s",message);}
int RefItemCount(TESObjectREFR*,TESForm* item){Log("ammo %u",item?(unsigned)item->refID:0);return item?(int)ammunition:0;}
void PlayAttachedVehicleSound(const char* path,float volume){Log("attached %s %.4f",path,volume);}
void PlayOneShotVol(const char* path,float volume){Log("one %s %.4f",path,volume);}
void StartLoopFile(Sound* sound,const char* path,float volume){Log("loop %s %.4f",path,volume);sound->soundKey=7;}
void SetLoopVolDb(Sound& sound,float db){Log("loop volume %u %.4f",(unsigned)sound.soundKey,db);}
UInt8* GetVehicleNode(TESObjectREFR* v){Log("root %u",(unsigned)v->refID);return haveRoot?(UInt8*)&root:nullptr;}
UInt32 VehicleFilterInfo(TESObjectREFR* v,UInt8 layer){Log("filter %u %u",(unsigned)v->refID,(unsigned)layer);return 0xABCD0000u|layer;}
void UpdateSceneObject(UInt8* object){assert(object==(UInt8*)&node);Log("scene");for(auto& row:node.m_transformLocal.rotate.cr)Log("matrix %.8f %.8f %.8f",row[0],row[1],row[2]);}
const auto kAddr_GetObjectByName=(std::uintptr_t)&FindNode,kAddr_MatrixMultiply=(std::uintptr_t)&Multiply;
namespace SceneQueries {bool ProbeRay(const Context& context,const RayRequest& request,const RayOutputs& output){assert(context.driveBody==driveBody&&context.frame==0&&context.isVehicleBase==nullptr);assert(request.skipDriveBody);assert(!output.actorRefID&&!output.owner&&!output.material&&!output.body&&!output.normal&&!output.complete);Log("ray %.6f %.6f %.6f -> %.6f %.6f %.6f %08X",request.from.x,request.from.y,request.from.z,request.to.x,request.to.y,request.to.z,(unsigned)request.filterInfo);*output.fraction=rayFraction;return rayHit;}}
bool ProbeRay(float a,float b,float c,float d,float e,float f,UInt32 filter,float* fraction){return SceneQueries::ProbeRay({driveBody,0,nullptr},{{a,b,c},{d,e,f},filter,true},{fraction});}
}
bool keys[256]={},mouse=false,inputLive=true;
struct OSInputGlobals{UInt8 keyBinds[28]={};static OSInputGlobals* GetSingleton(){static OSInputGlobals input;input.keyBinds[7]=19;Log("input %u",inputLive);return inputLive?&input:nullptr;}};
namespace Drivables{bool KeyHeld(UInt32 key){Log("key %u",(unsigned)key);return key&&key<256&&!console&&keys[key];}namespace MountInput{bool MouseHeld(unsigned button){Log("mouse %u",button);return mouse;}}}
namespace ConfigMenu{bool open=false;bool IsOpen(){Log("menu %u",open);return open;}}
namespace RaceWeapons{bool blocked=false;bool Blocked(PlayerCharacter* pc){Log("race %u %u",pc==&firstPC?1:pc==&secondPC?2:0,blocked);return blocked;}}
namespace MissileCamera{bool active=false;bool Active(){Log("missile camera %u",active);return active;}}
namespace ThermalView{bool locked=false;void Toggle(TESObjectREFR* v){Log("thermal toggle %u",(unsigned)v->refID);}void Update(TESObjectREFR* v,const float* d,bool valid,float dt){Log("thermal %u %.7f %.7f %.7f %u %.6f",(unsigned)v->refID,d[0],d[1],d[2],valid,dt);}void NoteFire(float value){Log("flash %.6f",value);}bool LockAim(TESObjectREFR* v,float* out){Log("lock %u %u",(unsigned)v->refID,locked);out[0]=1;out[1]=out[2]=0;return locked;}UInt32 LockTargetID(){Log("lock target");return 99;}}
namespace Drivables::DashboardRuntime{void MissileCue(const char* cue,float time){Log("cue %s %.6f",cue,time);}}
namespace ShipWeapons{Shot Fire(TESObjectREFR* v,Actor* pc,TESObjectWEAP* w,const float* aim,bool missile,UInt32 target,const LaunchOptions& options){using namespace Drivables;Log("gun %u %u %u %.7f %.7f %.7f %u %u %u",(unsigned)v->refID,pc==&firstPC?1:pc==&secondPC?2:0,(unsigned)w->refID,aim[0],aim[1],aim[2],missile,(unsigned)target,options.payload);++shots;if(onGun)onGun();return gunFails?Shot{}:Shot{100+shots,shots};}}
namespace Drivables::MissileFlightRuntime{bool Fire(TESObjectREFR* v,TESForm* w,const float* aim,bool valid,UInt32 target,VertibirdHardpoints::Payload payload,bool loadedBomb=false){Log("missile %u %u %.7f %.7f %.7f %u %u %u",(unsigned)v->refID,(unsigned)w->refID,aim[0],aim[1],aim[2],valid,(unsigned)target,payload);++missiles;if(onMissile)onMissile();return !missileFails;}void Queue(UInt32 vehicle,UInt32 weapon,UInt32 target,VertibirdHardpoints::Payload payload,const float* aim){++queues;Log("queue %u %u %u %u %.7f %.7f %.7f",(unsigned)vehicle,(unsigned)weapon,(unsigned)target,payload,aim[0],aim[1],aim[2]);}}
'''
