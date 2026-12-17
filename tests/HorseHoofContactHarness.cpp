#include <cassert>
#include <cmath>
#include <cfloat>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <functional>
#include <algorithm>
#include <strings.h>
#define _stricmp strcasecmp
using UInt32 = unsigned; using UInt8 = unsigned char; using SInt32 = int;
struct NiTransform;
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default;
 NiVector3(float xx,float yy,float zz):x(xx),y(yy),z(zz){}
 void SetPS(const NiVector3& p) { *this=p; }
 NiVector3 PS()const{return *this;}
};
struct NiMatrix33 {NiVector3 MultiplyVector(NiVector3 v)const{return v;}};
struct NiTransform {NiMatrix33 rotate; float scale=1; NiVector3 translate;};
struct NiFixedString { const char* name; static NiFixedString Intern(const char* n){return {n};} };
struct NiAVObject {NiTransform m_transformWorld;};
static std::function<void()> onNode,onRay,onSpawn,onLoad,onWater;
static void Call(std::function<void()>& callback){auto fn=callback;callback={};if(fn)fn();}
struct NiNode:NiAVObject { NiAVObject feet[4]; NiAVObject* GetObjectByName(NiFixedString* n){Call(onNode);unsigned h=strstr(n->name,"Toe")?2:0;h+=strstr(n->name," R ")?1:0;return &feet[h];} };
struct TempNiRefObject { TempNiRefObject(NiNode*){} };
struct NiControllerManager {};
struct NiControllerSequence {
 enum {kState_Inactive,kState_Animating,kState_EaseIn,kState_EaseOut,kCycle_Loop=0,kCycle_Clamp=2};
 NiControllerManager* manager=nullptr;unsigned state=kState_Animating,cycleType=0;
 float destFrame=-FLT_MAX,lastScaledTime=0,frequency=1,endKeyTime=0,beginKeyTime=0;
 const char* sequenceName=nullptr;
};
struct TESIdleForm {struct {struct {const char* m_data;} nifPath;} anim;};
struct Idle {NiControllerSequence* agSequence;TESIdleForm* idleForm;};
class Actor;
struct AnimData {enum{kSequence_Movement=0};Actor* actor=nullptr;NiNode* nSceneRoot=nullptr;NiControllerManager* controllerMngr=nullptr;Idle* idleAnim=nullptr;NiControllerSequence* animSequence[1];};
struct Process {AnimData* data;AnimData* GetAnimData(){return data;}};
class TESObjectCELL {};
class TESForm {};
class TESObjectREFR {public:unsigned refID=1;NiVector3 position;TESObjectCELL* parentCell=nullptr;bool IsActor(){return true;}bool IsDeleted(){return false;}bool GetDisabled(){return false;} };
class Actor:public TESObjectREFR {public:Process* baseProcess=nullptr;bool GetDead(){return false;}};
class PlayerCharacter:public Actor {public:static PlayerCharacter* GetSingleton();};
static PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct ModelLoader {static ModelLoader* GetSingleton(){static ModelLoader l;return &l;}void* LoadModel(const char*,int,bool,bool,bool){Call(onLoad);return this;}};
static unsigned generation=0,rays=0,effects=0,rows=0;
static int rawMaterial=2;static bool known=true,water=false,ground=true;
static float normalZ=1,groundZ=0,waterZ=5,lastEffectZ=0;
static unsigned terrainID=0,fx[3]={},variants[3]={};
static float minScale=10,maxScale=0;
void Log(const char*,...){}
#include "drivables/SessionLimits.h"
#include "drivables/HorseHoofContact.h"
#include "audio/HorseHoofAudioPolicy.h"
#include "drivables/HorseHoofPolicy.h"
#include "drivables/HorseHoofEffort.h"
#include "drivables/HorseHoofProfiles.h"
#include "drivables/HorseHoofTraceContact.h"
#include "drivables/HorseMotion.h"
#include "drivables/SceneQueries.h"
#include "drivables/TempParticle.h"
#include "drivables/MaterialApi.h"
#include "drivables/HorseHoofSurface.h"
#include <native-material.inc>
template<class T> T CdeclCall(unsigned address,int material){assert(address==0x83A910);return material>0&&material<36?nativeMaterials[material]:0;}
constexpr unsigned LAYER_CAMERAPICK=37;
static HorseMotion::PoseClock published;static int motion=0;
namespace HorseMotion {int PublishedPose(unsigned,Actor*,AnimData*,PoseClock& out){out=published;return motion;}}
namespace Drivables::UserSettings {
	bool potato = false;
	bool PotatoMode() { return potato; }
}
namespace Drivables {
	namespace HorseHoofAudio {
		Bank published[9]{};
		void Clear(unsigned slot)
		{
			if (slot < 9) published[slot] = Bank::Generic;
		}
		void Tick(float) {}
		void Publish(unsigned slot, uint32_t actor, uint32_t generation, uintptr_t cell, const NiVector3& at, const HorseHoofContact::Surface& surface) { published[slot] = Select(surface, actor, generation, cell, at.x, at.y, at.z); }
	}
 namespace HorseTravel {uint32_t CurrentGeneration(){return generation;}}
 namespace HorseCoat {
  unsigned observations=0;bool dusty=false;float water=-FLT_MAX;
  void Support(unsigned id,bool loose,float ground,float height){assert(id&&std::isfinite(ground));++observations;dusty=loose;water=height;}
 }
 namespace RideContinuation {
  struct Token {unsigned epoch;Actor* actor;AnimData* data;};
  Token Capture(Actor* actor,AnimData* data=nullptr){return {generation,actor,data?data:actor->baseProcess->data};}
  bool Current(const Token& t){return t.epoch==generation&&t.actor->baseProcess->data==t.data;}
 }
 UInt32 VehicleFilterInfo(TESObjectREFR*,UInt8){return LAYER_CAMERAPICK;}
 unsigned waterSteps = 0;
 void PlayRandomFromFolder(const char*, float vol, const NiVector3*)
 {
	 assert(vol > 0 && vol <= 1);
	 ++waterSteps;
 }
#include <material.inc>
 namespace SceneQueries {
  bool ProbeGroundSelected(const Context&,const GroundRequest& r,const GroundOutputs& o){++rays;Call(onRay);assert(r.ignoreA&&r.ignoreB&&r.policy->above==12&&r.policy->below==12);*o.height=groundZ;*o.normal={0,0,normalZ};*o.material=rawMaterial;*o.materialKnown=known;*o.landTextureID=terrainID;assert(r.policy->ignoreWater);return ground;}
  bool ProbeWaterHeight(const NiVector3&,TESObjectCELL*,float& z){Call(onWater);z=waterZ;return water;}
 }
 namespace TempParticle {
	 bool Spawn(TESObjectCELL*, const char* path, Matrix rotation, Point p, float lifetime, float scale, NiAVObject*)
	 {
		 ++effects;
		 lastEffectZ = p.z;
		 unsigned kind = strstr(path, "_water") ? 2 : strstr(path, "_snow") ? 1
																			: 0;
		 ++fx[kind];
		 ++variants[strstr(path, "_scuff") ? 2 : strstr(path, "_fast") ? 1
																	   : 0];
		 minScale = std::min(minScale, scale);
		 maxScale = std::max(maxScale, scale);
		 assert((p.z == (kind == 2 ? waterZ : groundZ) + .7f || (kind == 2 && p.z == groundZ + .7f)) && lifetime == .85f && scale > 0 && rotation.m[2][2] > .99f);
		 Call(onSpawn);
		 return true;
	 }
 }
}
static unsigned contacts[4], skidPrints[4], results[HorseHoofTraceContact::kCount];
namespace HorseHoofTraceContact {
 void Begin(){} void End(const char*){}
 void Add(const Row& r)
 {
	 ++rows;
	 ++results[r.result];
	 if (r.result == kDust) ++contacts[r.hoof];
	 if (r.variant == HorseHoofEffort::kScuff && (r.result == kDust || r.result == kSnow || r.result == kSplash)) ++skidPrints[r.hoof];
 }
}
#include <production.inc>
#include <samples.inc>
struct Rig {
 float speed=0;
 bool hardStop = false;
 Actor horse,rider;TESObjectCELL cell;NiNode root;NiControllerManager manager;NiControllerSequence seq;
 AnimData data,body;Process hp{&data},rp{&body};TESIdleForm form{};Idle idle{&seq,&form};
 Rig(){horse.refID=1;rider.refID=2;horse.parentCell=&cell;horse.baseProcess=&hp;rider.baseProcess=&rp;data.actor=&horse;data.nSceneRoot=&root;data.controllerMngr=&manager;data.animSequence[0]=&seq;body.actor=&rider;seq.manager=&manager;}
 void Pose(unsigned profile,float time,bool frozen=false){
  const auto& p=HorseHoofProfiles::kProfiles[profile];seq.sequenceName=p.file;seq.endKeyTime=p.duration;seq.cycleType=p.loop?0:2;seq.lastScaledTime=time;
  form.anim.nifPath.m_data=p.file;data.idleAnim=!strcmp(p.sequence,"SpecialIdle")?&idle:nullptr;
  float phase=time/p.duration;unsigned ix=std::min(239u,(unsigned)(phase*240));
  for(unsigned h=0;h<4;++h){auto& t=root.feet[h].m_transformWorld.translate;const auto& offset=HorseHoofProfiles::kSoles[h];t={horse.position.x+poses[profile][ix][h][0]-offset[0],horse.position.y+poses[profile][ix][h][1]-offset[1],(frozen?0:poses[profile][ix][h][2])-offset[2]};}
 }
 void Frame(unsigned profile, float time, float dt, bool playing = true, bool eligible = true, bool frozen = false, unsigned slot = 0)
 {
	 HorseHoofContact::BeginFrame(dt, playing);
	 HorseHoofContact::Update(slot, &horse, &rider, eligible, speed, {}, hardStop);
	 Pose(profile, time, frozen);
	 HorseHoofContact::Capture(slot, &horse);
 }
};
static void Reset()
{
	HorseHoofContact::Reset("test");
	++generation;
	effects = rays = rows = 0;
	Drivables::waterSteps = 0;
	std::fill(contacts, contacts + 4, 0);
	std::fill(skidPrints, skidPrints + 4, 0);
	std::fill(results, results + HorseHoofTraceContact::kCount, 0);
	known = true;
	rawMaterial = 2;
	water = false;
	ground = true;
	normalZ = 1;
	motion = 0;
	groundZ = 0;
	waterZ = 5;
	terrainID = 0;
	std::fill(fx, fx + 3, 0);
	std::fill(variants, variants + 3, 0);
	minScale = 10;
	maxScale = 0;
}
static void Ride(Rig& rig,unsigned profile,unsigned hz,float seconds,bool frozen=false){const auto& p=HorseHoofProfiles::kProfiles[profile];for(unsigned i=0;i<unsigned(seconds*hz);++i){float time=i/float(hz);time=p.loop?fmod(time,p.duration):std::min(time,p.duration);rig.Frame(profile,time,1.f/hz,true,true,frozen);}}
int main(){
 setvbuf(stdout,nullptr,_IONBF,0);
 using namespace HorseHoofContact;
 {
	 Reset();
	 Rig rig;
	 water = true;
	 Drivables::UserSettings::potato = true;
	 std::fill(s_attempted, s_attempted + kAssets, false);
	 Ride(rig, 0, 60, 3);
	 assert(std::none_of(s_attempted, s_attempted + kAssets, [](bool tried) { return tried; }));
	 assert(!effects && Drivables::waterSteps > 0);
	 Drivables::UserSettings::potato = false;
	 Ride(rig, 0, 60, 3);
	 assert(effects > 0);
 }
 {
	 Reset();
	 Rig rig;
	 BeginFrame(1.f / 60, true);
	 Foot foot;
	 Row row;
	 Surface surface;
	 float wet = 0;
	 HorseHoofContact::Wetting wetting;
	 s_tokens = 0;
	 unsigned observed = Drivables::HorseCoat::observations;
	 assert(Contact(&rig.horse, &rig.rider, foot, row, [] { return true; }, surface, wet, wetting));
	 assert(surface.refID == rig.horse.refID && surface.generation == generation && surface.serial);
	 assert(surface.known && surface.material == rawMaterial && surface.cell == reinterpret_cast<uintptr_t>(&rig.cell));
	 assert(Drivables::HorseCoat::observations == observed + 1 && Drivables::HorseCoat::dusty && !effects);
	 assert(Drivables::HorseCoat::water == -FLT_MAX && !surface.water);
 }
 {Rig rig;rig.Pose(0,.1f);
  rig.seq.sequenceName="Drivables\\HAP_Horse\\Locomotion\\mtforward.kf";assert(ProfileFor(&rig.seq,&rig.data,false)==0);
  rig.seq.sequenceName="Forward";assert(ProfileFor(&rig.seq,&rig.data,false)==0);
  rig.seq.sequenceName="unknown.kf";assert(ProfileFor(&rig.seq,&rig.data,false)==-1);
  unsigned pivot=Named("PivotRight");rig.Pose(pivot,.1f);
  rig.seq.sequenceName="Meshes\\Drivables\\HAP_Horse\\actions\\turn_right.kf";assert(ProfileFor(&rig.seq,&rig.data,true)==int(pivot));
 }
 for (int raw = 0; raw < 36; ++raw) {
	 Reset();
	 Rig rig;
	 rawMaterial = raw;
	 Ride(rig, 0, 60, 3);
	 bool loose = raw == 2 || raw == 18;
	 assert(bool(effects) == loose);
	 if (!loose) assert(results[HorseHoofTraceContact::kHard] > 0);
	 assert(Drivables::HorseHoofAudio::published[0] == Drivables::HorseHoofAudio::MaterialBank(raw));
 }
 {
	 unsigned dust = 0, hard = 0;
	 for (int raw : {0, 2, 18}) {
		 unsigned count = raw == 0 ? 29 : raw == 2 ? 36
												   : 1;
		 for (unsigned i = 0; i < count; ++i) {
			 Reset();
			 Rig rig;
			 rawMaterial = raw;
			 BeginFrame(1.f / 60, true);
			 Foot foot;
			 Row row;
			 Surface surface;
			 float wet = 0;
			 HorseHoofContact::Wetting wetting;
			 row.profile = 0;
			 std::fill(s_ready, s_ready + kAssets, true);
			 assert(Contact(&rig.horse, &rig.rider, foot, row, [] { return true; }, surface, wet, wetting));
			 if (row.result == kDust) ++dust;
			 else if (row.result == kHard) ++hard;
		 }
	 }
	 assert(dust == 37 && hard == 29);
 }
 puts("PASS native material table: dirt/sand accepted, broken concrete/grass/water rejected; logged supports 37 dust / 29 hard");
 {Reset();Rig rig;Ride(rig,0,60,3);Surface surface;
  assert(ReadSurface(0,surface)&&surface.refID==rig.horse.refID&&surface.generation==generation);
  float age=surface.age;unsigned serial=surface.serial;BeginFrame(.02f,true);
  assert(ReadSurface(0,surface)&&surface.serial==serial&&std::fabs(surface.age-age-.02f)<.00001f);
  Update(0,&rig.horse,&rig.rider,false);assert(!ReadSurface(0,surface));
  assert(!ReadSurface(kSlots,surface));Ride(rig,0,60,3);assert(ReadSurface(0,surface));
  BeginFrame(.02f,false);assert(!ReadSurface(0,surface));
 }
 for(unsigned hz:{30u,60u,144u}){Reset();Rig rig;Ride(rig,0,hz,8);for(unsigned h=0;h<4;++h){assert(contacts[h]>=4&&contacts[h]<=8);}printf("walk %uHz contacts %u/%u/%u/%u\n",hz,contacts[0],contacts[1],contacts[2],contacts[3]);}
 for(unsigned hz:{30u,60u,144u})for(unsigned profile=0;profile<kProfiles;++profile){Reset();Rig rig;Ride(rig,profile,hz,8);const auto& p=HorseHoofProfiles::kProfiles[profile];printf("%uHz %s: %u/%u/%u/%u\n",hz,p.name,contacts[0],contacts[1],contacts[2],contacts[3]);for(unsigned h=0;h<4;++h){assert(contacts[h]<=unsigned(p.loop?8/p.duration+1:1));if(p.loop)assert(contacts[h]>=unsigned(8/p.duration)-2);}printf("%s: %u/%u/%u/%u\n",p.name,contacts[0],contacts[1],contacts[2],contacts[3]);}
 for(unsigned mode=0;mode<5;++mode){Reset();Rig rig;if(mode==0)known=false;if(mode==1)rawMaterial=5;if(mode==2){known=false;terrainID=0x00143ABF;}if(mode==3)ground=false;if(mode==4)normalZ=-1;Ride(rig,0,60,5);assert(!effects);}

 for(unsigned id:{0x00143ABFu,0x00143AC0u,0x00143AC1u,0x00143AC2u,0x00143AC3u,0x00143AC4u,0x00143AC5u,0x00143AC6u,0x001446D8u}){Reset();Rig rig;terrainID=id;rawMaterial=id==0x001446D8?0:2;Ride(rig,0,60,3);assert(fx[1]>0&&!fx[0]&&!fx[2]);}
 for(unsigned id:{0u,0x00143ABEu,0x00143AC7u,0x01143ABFu}){Reset();Rig rig;terrainID=id;Ride(rig,0,60,3);assert(fx[0]>0&&!fx[1]&&!fx[2]);}
 for(int raw:{0,2,18,-1}){Reset();Rig rig;water=true;rawMaterial=raw;known=raw>=0;terrainID=0x00143ABF;Ride(rig,0,60,3);assert(fx[2]>0&&!fx[0]&&!fx[1]&&lastEffectZ==5.7f);}
 Reset();{Rig rig;water=true;waterZ=-5;terrainID=0x00143ABF;Ride(rig,0,60,3);assert(fx[1]>0&&!fx[2]);}
 Reset();{Rig rig;water=true;waterZ=-5;rawMaterial=0;Ride(rig,0,60,3);assert(!effects);}
 Reset();
 {
	 Rig rig;
	 water = true;
	 Ride(rig, 0, 60, 3);
	 assert(Drivables::HorseHoofAudio::published[0] == Drivables::HorseHoofAudio::Bank::Generic);
	 unsigned wading = results[HorseHoofTraceContact::kSplash];
	 unsigned steps = Drivables::waterSteps;
	 water = false;
	 Ride(rig, 0, 60, 3);
	 assert(wading > 0 && steps >= wading && results[HorseHoofTraceContact::kWet] > 0 && Drivables::waterSteps > steps && lastEffectZ == groundZ + .7f);
	 Ride(rig, 0, 60, 9);
	 unsigned dried = results[HorseHoofTraceContact::kWet];
	 Ride(rig, 0, 60, 3);
	 assert(results[HorseHoofTraceContact::kWet] == dried && results[HorseHoofTraceContact::kDust] > 0);
 }
 Reset();
 {
	 Rig rig;
	 water = true;
	 bool called = false;
	 onWater = [&]() {
		 called = true;
		 Clear(0);
		 ++generation;
	 };
	 for (unsigned i = 0; i < 240 && !called; ++i) rig.Frame(0, fmod(i / 60.f, HorseHoofProfiles::kProfiles[0].duration), 1.f / 60);
	 assert(called && !effects);
	 assert(Drivables::HorseHoofAudio::published[0] == Drivables::HorseHoofAudio::Bank::Generic);
 }
 puts("PASS vanilla snow IDs, full form identity, water precedence over snow/unknown/stone, bridge above water and water callback cancellation");
 Reset();{Rig rig;Ride(rig,0,60,5,true);assert(!effects);}
 Reset();{Rig rig;Ride(rig,0,60,2);unsigned count=effects;for(unsigned i=0;i<120;++i)rig.Frame(0,.15f,1.f/60,false);assert(effects==count);rig.Frame(0,.15f,1.f/60);assert(effects==count);rig.Frame(0,.5f,.5f);assert(effects==count);}
 Reset();{Rig rig;Ride(rig,0,60,2);unsigned oldFrame=s_states[0].inputFrame;auto previous=s_states[0].previous;Update(0,&rig.horse,&rig.rider,true);assert(s_states[0].inputFrame==oldFrame&&s_states[0].previous.frame==previous.frame);Capture(0,&rig.horse);auto sample=s_states[0].pending;Capture(0,&rig.horse);assert(sample.frame==s_states[0].pending.frame);}
 Reset();{Rig rig;bool called=false;onRay=[&](){called=true;Reset("callback");++generation;};Ride(rig,0,60,2);assert(called);}
 Reset();{Rig rig;bool called=false;onSpawn=[&](){called=true;Clear(0);++generation;};Ride(rig,0,60,2);assert(called);}
 Reset();{Rig rig;bool called=false;onNode=[&](){called=true;Clear(0);++generation;};rig.Frame(0,.5f,1.f/60);assert(called&&!s_states[0].pending.frame);}

 for (unsigned gait = 0; gait < HorseMotion::GaitCount; ++gait)
	 for (float weight : {0.f, .25f, .5f, .75f, 1.f})
		 for (unsigned direction : {1u, 2u}) {
			 Reset();
			 Rig rig;
			 motion = 1;
			 published.gait = gait;
			 published.identity = 123;
			 published.frequency = 1;
			 published.weights[0] = 1 - weight;
			 published.weights[direction] = weight;
			 published.weights[3 - direction] = 0;
			 unsigned straight = Named(HorseMotion::GaitName(gait, 0)), turn = Named(HorseMotion::GaitName(gait, direction));
			 float duration = HorseHoofProfiles::kProfiles[straight].duration;
			 for (unsigned i = 0; i < 480; ++i) {
				 float time = fmod(i / 60.f, duration);
				 BeginFrame(1.f / 60, true);
				 Update(0, &rig.horse, &rig.rider, true);
				 rig.Pose(straight, time);
				 unsigned ix = std::min(239u, (unsigned)(time / duration * 240));
				 for (unsigned h = 0; h < 4; ++h) {
					 auto& p = rig.root.feet[h].m_transformWorld.translate;
					 const auto& offset = HorseHoofProfiles::kSoles[h];
					 p = {poses[straight][ix][h][0] * (1 - weight) + poses[turn][ix][h][0] * weight - offset[0], poses[straight][ix][h][1] * (1 - weight) + poses[turn][ix][h][1] * weight - offset[1], poses[straight][ix][h][2] * (1 - weight) + poses[turn][ix][h][2] * weight - offset[2]};
				 }
				 for (float& t : published.time) t = time;
				 rig.seq.lastScaledTime = 0;
				 Capture(0, &rig.horse);
			 }
			 for (unsigned h = 0; h < 4; ++h) {
				 assert(contacts[h] <= unsigned(8 / duration) + 2);
				 //footwork only crosses these blends during a quarter-second transition
				 if (gait != HorseMotion::Footwork || weight == 0 || weight == 1)
					 assert(contacts[h] >= unsigned(8 / duration) - 3);
			 }
		 }
 Reset();{Rig rigs[9];unsigned profile=Named("Gallop");float duration=HorseHoofProfiles::kProfiles[profile].duration;
  for(unsigned slot=0;slot<9;++slot){rigs[slot].horse.refID=slot*2+1;rigs[slot].rider.refID=slot*2+2;}
  for(unsigned i=0;i<480;++i){BeginFrame(1.f/60,true);unsigned oldEffects=effects,oldRays=rays;for(unsigned slot=0;slot<9;++slot){auto& rig=rigs[slot];water=slot%3==2;terrainID=slot%3==1?0x00143ABF:0;rig.horse.position={300*std::cos(i/60.f*700/300),300*std::sin(i/60.f*700/300),0};Update(slot,&rig.horse,&rig.rider,true,700);rig.Pose(profile,fmod(i/60.f+slot*.04f,duration));Capture(slot,&rig.horse);}assert(effects-oldEffects<=8&&rays-oldRays<=12);}
  assert(effects<=8+8*48&&effects>150);for(unsigned count:fx)assert(count>0);
 }
 Reset();{Rig rig;Ride(rig,0,60,2);unsigned count=effects;motion=-1;Ride(rig,0,60,1);assert(effects<=count+4);}
 Reset();{Rig rig;rig.Frame(0,.2f,1.f/60);auto* old=rig.data.nSceneRoot;NiNode replacement;rig.data.nSceneRoot=&replacement;Update(0,&rig.horse,&rig.rider,true);assert(!effects);rig.data.nSceneRoot=old;}
 puts("PASS all five native gait clocks independent of base time, curve blends, nine-slot budgets, ambiguous handoffs and root replacement");
 Reset();{Rig rig;bool called=false;std::fill(s_attempted,s_attempted+kAssets,false);onLoad=[&](){called=true;Clear(0);++generation;};rig.Frame(0,.5f,1.f/60);assert(called&&!s_states[0].pending.frame&&!effects);}
 Reset();{Rig rig;TESObjectCELL replacement;bool called=false;onSpawn=[&](){called=true;rig.horse.parentCell=&replacement;};for(unsigned i=0;i<240&&!called;++i)rig.Frame(0,fmod(i/60.f,HorseHoofProfiles::kProfiles[0].duration),1.f/60);assert(called&&effects==1);}

 for(unsigned hz:{30u,60u,144u}) {
  HorseHoofEffort::State effort;HorseHoofEffort::Output out;
  float x=0;unsigned active=0;float dt=1.f/hz;
  for(unsigned i=0;i<4*hz;++i){x+=700*dt;out=effort.Step(700,x,0,dt);assert(!out.brake);}
  assert(out.effort>.98f);
  for(unsigned i=0;i<2*hz;++i){float speed=700-183.75f*(i+1)*dt;x+=speed*dt;out=effort.Step(speed,x,0,dt);if(out.brake>0)++active;}
  assert(active/float(hz)>.30f && active/float(hz)<.38f);
  out=effort.Step(300,x+1000,0,dt);assert(!out.brake);
  out=effort.Step(0,x+1000,0,dt);assert(!out.brake);
  out=effort.Step(NAN,x,0,dt);assert(!out.brake&&!effort.valid);
  effort={};for(unsigned i=0;i<2*hz;++i){out=effort.Step(700-183.75f*i*dt,0,0,dt);assert(!out.brake);}
 }
 for(unsigned hz:{30u,60u,144u})for(unsigned surface=0;surface<3;++surface){
  Reset();Rig rig;water=surface==2;terrainID=surface==1?0x00143ABF:0;
  unsigned profile=Named("Gallop");float dt=1.f/hz;float duration=HorseHoofProfiles::kProfiles[profile].duration;
  for(unsigned i=0;i<4*hz;++i){float t=i*dt;rig.speed=700;rig.horse.position={300*std::cos(t*700/300),300*std::sin(t*700/300),0};rig.Frame(profile,fmod(t,duration),dt);}
  assert(!variants[2]&&variants[1]>variants[0]&&maxScale>1.33f&&fx[surface]>0);
  unsigned old=effects;
  for(unsigned i=0;i<2*hz;++i){float t=(4*hz+i)*dt;rig.speed=700-183.75f*(i+1)*dt;rig.horse.position.x+=rig.speed*dt;rig.Frame(profile,fmod(t,duration),dt);}
  assert(effects>old&&variants[2]>0&&variants[2]<=4);
  for(unsigned i=0;i<hz;++i){rig.speed=0;rig.Frame(profile,fmod((6*hz+i)*dt,duration),dt,false);}
  assert(!s_states[0].effort.valid);
 }
 for (unsigned hz : {30u, 60u, 144u})
	 for (unsigned surface : {0u, 1u, 2u, 3u}) {
		 Reset();
		 Rig rig;
		 unsigned profile = Named("Gallop");
		 float duration = HorseHoofProfiles::kProfiles[profile].duration, dt = 1.f / hz;
		 water = surface == 2;
		 terrainID = surface == 1 ? 0x00143ABF : 0;
		 if (surface == 3) rawMaterial = 0;
		 for (unsigned i = 0; i < hz * 2; ++i) {
			 rig.hardStop = i >= hz;
			 rig.speed = rig.hardStop ? 620.f - 450.f * (i - hz) * dt : 620.f;
			 rig.horse.position.x += rig.speed * dt;
			 rig.Frame(profile, std::fmod(i * dt, duration), dt);
		 }
		 assert(!skidPrints[0] && !skidPrints[1]);
		 assert(skidPrints[2] == (surface != 3) && skidPrints[3] == (surface != 3));
	 }
 {auto matrix=Rotation({.2f,.3f,1},{0,1,0});
  for(unsigned a=0;a<3;++a)for(unsigned b=0;b<3;++b){float dot=0;for(unsigned r=0;r<3;++r)dot+=matrix.m[r][a]*matrix.m[r][b];assert(std::fabs(dot-(a==b?1:0))<1e-5f);}
  assert(matrix.m[1][0]>0);
 }
 for(unsigned kind=1;kind<=2;++kind){
  Reset();Rig rig;unsigned profile=Named("Gallop");float duration=HorseHoofProfiles::kProfiles[profile].duration;
  for(unsigned i=0;i<120;++i){rig.speed=700;rig.horse.position.x+=700/60.f;rig.Frame(profile,fmod(i/60.f,duration),1.f/60);}
  bool called=false;onSpawn=[&](){called=true;Clear(0);++generation;};
  for(unsigned i=0;i<120&&!called;++i){rig.speed=kind==2?700-183.75f*(i+1)/60.f:700;rig.horse.position.x+=rig.speed/60;rig.Frame(profile,fmod((120+i)/60.f,duration),1.f/60);}
  assert(called&&!s_states[0].effort.valid&&s_states[0].density==0&&!s_states[0].pending.frame);
 }
 puts("PASS effort at 30/60/144Hz: steady curved travel, bounded slowdown scuffs on all surfaces, direction basis, teleport/blocked/pause/invalid resets");
 puts("PASS material/water gates, frozen poses, no double contacts, pause/hitch reset, duplicate callbacks and native callback cancellation");
}
