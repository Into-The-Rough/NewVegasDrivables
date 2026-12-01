"""Exercise production exposure, persistence and lifecycle with explicit scene contracts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = '\n'.join(line for line in (ROOT / 'drivables/HorseCoat.cpp').read_text().splitlines()
                   if not line.startswith('#include'))
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cfloat>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include <functional>
#include <string>
#include "drivables/HorseCoatPolicy.h"
#include "drivables/HorseTackPolicy.h"
#include "drivables/HorseCoat.h"
#include "drivables/HorseCoatWeather.h"
#include "drivables/HorseCoatCache.h"
using UInt32=unsigned;
constexpr unsigned MAX_PATH=260,LAYER_CAMERAPICK=1;
template<size_t N,class... A> void sprintf_s(char(&out)[N],const char* format,A... args){snprintf(out,N,format,args...);}
template<size_t N> void strcpy_s(char(&out)[N],const char* text){assert(strlen(text)<N);strcpy(out,text);}
struct NiVector3 {float x=0,y=0,z=0;};
struct NiNode {} roots[65];
std::function<void(const char*)> onIdentity;
struct TESForm {unsigned refID=0;bool actor=true,reference=true;bool IsActor(){bool result=actor;auto callback=onIdentity;if(callback)callback("actor");return result;}bool GetIsReference(){bool result=reference;auto callback=onIdentity;if(callback)callback("reference");return result;}};
struct TESObjectCELL {unsigned refID=5;void* worldSpace=nullptr;bool interior=false;unsigned loadingStage=6;bool IsInterior(){return interior;}} cell,otherCell{6};
struct TESObjectREFR:TESForm {
 bool deleted=false,disabled=false,dead=false,inWater=false,isSwimming=false,controllerSwimming=false;
 TESForm* baseForm=nullptr;TESObjectCELL* parentCell=&cell;NiNode* root=nullptr;
 NiVector3 position;float scale=1;
 bool IsDeleted(){return deleted;}bool GetDisabled(){bool result=disabled;auto callback=onIdentity;if(callback)callback("disabled");return result;}bool GetDead(){return dead;}
 NiNode* GetRefNiNode(){return root;}float GetScale(){return scale;}
};
using Actor=TESObjectREFR;Actor horses[64];
struct PlayerCharacter:Actor {static PlayerCharacter* GetSingleton(){static PlayerCharacter p;return &p;}};
TESForm base;
Actor* replacements[65]={};bool absent[65]={};
TESForm* LookupForm(unsigned id){return id>=1&&id<=64&&!absent[id]?(replacements[id]?replacements[id]:&horses[id-1]):nullptr;}
struct NVSESerializationInterface {
 std::vector<unsigned> data;unsigned at=0;std::function<void()> onResolve;
 bool OpenRecord(unsigned,unsigned){data.clear();return true;}
 void WriteRecord32(unsigned n){data.push_back(n);}unsigned ReadRecord32(){assert(at<data.size());return data[at++];}
 bool ResolveRefID(unsigned id,unsigned* out){if(onResolve)onResolve();*out=id;return id!=99;}
};
namespace Drivables {
 unsigned ridden=1,probes=0,clears=0,applies=0;bool hit=true,known=true,applyOK=true;
 int material=2;float ground=0,water=-FLT_MAX,nz=1;std::function<void()> onProbe;
 std::function<void(const char*,unsigned)> onMaterial;
 bool supported[65]={},clearOK=true;
 std::string paths[65],normalPaths[65];float sheen[65]={};
 enum {kHavokDirt=2,kHavokSand=18};
 void Log(const char*,...){}
 unsigned GetPlayerVehicle(){return ridden;}
 bool ActorInWater(Actor* actor){return actor && actor->controllerSwimming;}
 unsigned VehicleFilterInfo(Actor*,unsigned){return 1;}
 namespace HorseAppearance {bool IsBase(unsigned id){return id==42;}}
 namespace HorseCoatMaterial {
 int Coat(unsigned id){if(onMaterial)onMaterial("coat",id);return id>=1&&id<=64&&supported[id]&&horses[id-1].root?int((id-1)%6):-1;}
 void Clear(unsigned id){if(onMaterial)onMaterial("clear",id);if(id<65&&clearOK){if(!paths[id].empty())++clears;paths[id].clear();normalPaths[id].clear();sheen[id]=0;}}
 void Reset(){for(unsigned id=1;id<=64;++id)Clear(id);}
 bool Apply(unsigned id,const char* diffuse,const char* normal,float wet){
  ++applies;
  if(onMaterial)onMaterial("apply",id);
  if(!applyOK)return false;paths[id]=diffuse;normalPaths[id]=normal?normal:"";sheen[id]=wet;return true;
 }
 bool Current(unsigned id){if(onMaterial)onMaterial("current",id);return id<65&&!paths[id].empty();}
 }
 struct GroundProbePolicy {float above=0,below=0;bool ignoreWater=false;};
 namespace HorseCoatCache {
 Status next=Status::Ready;unsigned requests=0;
 Status Request(const char* kind,const HorseCoatBuildPolicy::State& s,char* path,size_t size){
  ++requests;if(next==Status::Ready)snprintf(path,size,"cache\\%s_%u_d%u_w%u_i%u_s%u.dds",kind,s.coat,s.dirt,s.extent,s.intensity,s.sweat);return next;
 }
 Status Diffuse(const HorseCoatBuildPolicy::State& s,char* path,size_t size){return Request("d",s,path,size);}
 Status Normal(const HorseCoatBuildPolicy::State& s,char* path,size_t size){return Request("n",s,path,size);}
 }
}
#include "drivables/SceneQueries.h"
namespace Drivables::SceneQueries {
 bool ProbeGroundSelected(const Context&,const GroundRequest&,const GroundOutputs& out){
  ++probes;*out.height=ground;*out.material=material;*out.materialKnown=known;
  *out.normal={0,0,nz};*out.landTextureID=0;
  auto callback=onProbe;if(callback)callback();return hit;
 }
 bool ProbeWaterHeight(const NiVector3&,TESObjectCELL*,float& h){h=water;return water!=-FLT_MAX;}
}
namespace Drivables::HorseCoatWeather {
 bool raining=false;unsigned weatherReads=0,coverProbes=0,revision=0;
 unsigned ContextRevision(){return revision;}
 Exposure exposure[65]={};std::function<void()> onWeather,onCover;
 bool Raining(){++weatherReads;auto callback=onWeather;if(callback)callback();return raining;}
 Exposure Probe(unsigned id,float){++coverProbes;auto callback=onCover;if(callback)callback();return exposure[id];}
}
namespace HorseHoofSurface {bool Snow(unsigned id){return id==77;}}
'''
# Supply the scene structs locally: the real header uses the actual TESObjectREFR type.
fixture = fixture.replace('#include "drivables/SceneQueries.h"', r'''
namespace Drivables::SceneQueries {
 struct Context {void* body;unsigned frame;void* callback;};
 struct GroundRequest {NiVector3 position;unsigned filter;Actor* a;Actor* b;const GroundProbePolicy* policy;};
 struct GroundOutputs {float* height;int* material;void* base;void* owner;void* body;NiVector3* normal;void* trace;bool* materialKnown;unsigned* landTextureID;};
}
''')
checks = r'''
using namespace Drivables;
using namespace Drivables::HorseCoat;
void Init(unsigned count=2){
 onMaterial={};onIdentity={};clearOK=true;cell={};otherCell={6};HorseCoatWeather::onWeather={};HorseCoatWeather::onCover={};
 HorseCoatWeather::raining=false;HorseCoatWeather::revision=0;HorseCoatWeather::weatherReads=HorseCoatWeather::coverProbes=0;
 for(auto& exposure:HorseCoatWeather::exposure)exposure=HorseCoatWeather::Exposure::Open;
 OnWorldReset(false);s_enabled=true;s_clock=0;s_tick=0;
 hit=known=applyOK=true;material=2;ground=0;water=-FLT_MAX;nz=1;probes=clears=applies=0;onProbe={};ridden=1;
 base.refID=42;
 for(unsigned i=0;i<64;i++){replacements[i+1]=nullptr;absent[i+1]=false;supported[i+1]=true;horses[i]={};horses[i].refID=i+1;horses[i].baseForm=&base;horses[i].root=&roots[i];if(i<count)Observe(i+1);}
}
void Tick(float move=0){horses[0].position.x+=move;Update(.25f,true,true);}
//sets coat state the way the removed console modes did: 5 dusty, 6-8 wet legs/belly/body, 10 clean, 12/13 worked/light sweat, 14 dry sweat
void Paint(unsigned id,unsigned mode){
 Observe(id);State state=Read(id);
 if(mode==5)state.dirt=1;
 if(mode>=6&&mode<=8)for(unsigned i=0;i<mode-5;i++)state.wet[i]=1;
 if(mode==10)state={};
 if(mode==12)state.sweat=1;
 if(mode==13)state.sweat=.35f;
 if(mode==14)state.sweat=0;
 assert(Render(id,state));Write(id,state);
 if(Slot* slot=Find(id)){slot->effort=slot->effortTime=0;slot->exertionTime=-1;}
}
BrushToken Dirty(float dirt=1,float wet=0){
 State state;state.dirt=dirt;state.wet[0]=wet;state.wet[1]=wet*.75f;state.wet[2]=wet*.5f;Write(1,state);
 assert(Render(1,state));return BeginBrush(1);
}
void BrushChecks(){
 Init(7);assert(Dirt(1)==0&&!BeginBrush(1));
 auto token=Dirty(1,.8f);assert(token&&Dirt(1)==1);
 State before=Read(1),control=before;Write(7,control);assert(Render(7,control));auto controlPath=paths[7];
 assert(!BeginBrush(1)&&!BeginBrush(7));assert(CompleteBrush(token,true)==1&&Dirt(1)==0);
 assert(Read(1).wet[0]==before.wet[0]&&Read(1).wet[1]==before.wet[1]&&Read(1).wet[2]==before.wet[2]);
 assert(Dirt(7)==1&&paths[7]==controlPath&&!CompleteBrush(token,true));
 auto second=BeginBrush(1);assert(!second&&paths[1].find("cache\\d_0_d0_")==0);
 assert(Read(1).wet[2]==before.wet[2]);
 token=Dirty();assert(token&&CompleteBrush(token,true)==1&&Dirt(1)==0&&paths[1].empty());
 token=Dirty(.35f);assert(token&&fabs(CompleteBrush(token,true)-.35f)<.00001f&&Dirt(1)==0&&paths[1].empty());
 token=Dirty(HorseCoatPolicy::kBrushMinimum);assert(token&&CompleteBrush(token,true)==HorseCoatPolicy::kBrushMinimum);
 assert(!Dirty(.149f));
 token=Dirty();assert(token&&!CompleteBrush(token,false)&&Dirt(1)==1&&!CompleteBrush(token,true));
 auto next=BeginBrush(1);assert(next>token&&!CompleteBrush(token,true));assert(CompleteBrush(next,true)==1);
 token=Dirty();State changed=Read(1);changed.dirt=.07f;Write(1,changed);assert(fabs(CompleteBrush(token,true)-.07f)<.00001f&&Dirt(1)==0);
 token=Dirty();changed=Read(1);changed.dirt=0;Write(1,changed);assert(!CompleteBrush(token,true));
 for(unsigned mode:{0u,2u,3u,4u,5u,6u,7u,8u}){
  Init();token=Dirty();assert(token);
  if(mode==0)Update(.25f,true,false);
  if(mode==2)ResetVisuals();
  if(mode==3)Forget(1);
  if(mode==4)OnWorldReset(false);
  if(mode==5)PrepareLoad();
  if(mode==6)ClearPersistent(false);
  if(mode==7){OnWorldReset(true);PrepareLoad();OnPostLoad(false);}
  if(mode==8){NVSESerializationInterface ser;ser.data={0};LoadRecord(&ser,1,4);}
  assert(!CompleteBrush(token,true));
  if(mode==0)assert(Dirt(1)==0&&!BeginBrush(1));
 }
 for(unsigned mode=0;mode<9;mode++){
  Init();token=Dirty();Actor replacement=horses[0];TESObjectCELL sameID=cell;
  if(mode==0)horses[0].root=&roots[64];
  if(mode==1)horses[0].parentCell=&otherCell;
  if(mode==2)horses[0].parentCell=&sameID;
  if(mode==3)replacements[1]=&replacement;
  if(mode==4)horses[0].dead=true;
  if(mode==5)horses[0].deleted=true;
  if(mode==6)horses[0].disabled=true;
  if(mode==7)horses[0].root=nullptr;
  if(mode==8)supported[1]=false;
  assert(!CompleteBrush(token,true)&&Read(1).dirt==1);
 }
 Init();State state;state.dirt=1;Write(1,state);
 horses[0].dead=true;assert(!BeginBrush(1));horses[0].dead=false;
 horses[0].root=nullptr;assert(!BeginBrush(1));horses[0].root=&roots[0];
 supported[1]=false;assert(!BeginBrush(1));supported[1]=true;
 s_busy=true;assert(!BeginBrush(1));s_busy=false;
 token=BeginBrush(1);s_busy=true;assert(!CompleteBrush(token,true));s_busy=false;assert(!CompleteBrush(token,true)&&Dirt(1)==1);
 token=BeginBrush(1);s_clock=s_brush.expires;assert(!CompleteBrush(token,true)&&Dirt(1)==1);
 token=BeginBrush(1);s_clock=s_brush.expires;second=BeginBrush(1);assert(second>token&&!CompleteBrush(token,true));assert(CompleteBrush(second,true)==1);
 token=Dirty();for(unsigned i=0;i<300;i++)Update(.25f,false,true);assert(CompleteBrush(token,true)==1);
 Init();token=Dirty();horses[0].parentCell=&otherCell;Tick();horses[0].parentCell=&cell;
 assert(!CompleteBrush(token,true)&&Dirt(1)==1);
 token=Dirty(1,.8f);applyOK=false;assert(!CompleteBrush(token,true)&&Dirt(1)==1);applyOK=true;
 token=Dirty(.35f);clearOK=false;assert(!CompleteBrush(token,true)&&Dirt(1)==.35f);clearOK=true;
 for(const char* trigger:{"coat","apply"}){
  Init();token=Dirty(1,.8f);bool fired=false;
  onMaterial=[&](const char* stage,unsigned){if(!fired&&!strcmp(stage,trigger)){fired=true;assert(!CompleteBrush(token,true)&&!BeginBrush(1));OnWorldReset(false);}};
  assert(!CompleteBrush(token,true));onMaterial={};assert(fired&&s_states.empty()&&!s_brush.token);
 }
 for(const char* trigger:{"clear","current"}){
  Init();token=Dirty(.35f);bool fired=false;
  onMaterial=[&](const char* stage,unsigned){if(!fired&&!strcmp(stage,trigger)){fired=true;ResetVisuals();}};
  assert(!CompleteBrush(token,true));onMaterial={};assert(fired&&Dirt(1)==.35f);
 }
 for(unsigned mode:{0u,1u,2u,4u,5u}){
  Init();token=Dirty(1,.8f);bool fired=false;Actor replacement=horses[0];
  onMaterial=[&](const char* stage,unsigned){if(!fired&&!strcmp(stage,"apply")){
   fired=true;assert(!CompleteBrush(token,true)&&!BeginBrush(1));
   if(mode==0)horses[0].root=&roots[64];
   if(mode==1)horses[0].parentCell=&otherCell;
   if(mode==2)replacements[1]=&replacement;
   if(mode==4)Update(.25f,true,false);
   if(mode==5){State mutated=Read(1);mutated.wet[1]=.9f;Write(1,mutated);}
  }};
  assert(!CompleteBrush(token,true));onMaterial={};assert(fired&&Read(1).dirt==1);
  if(mode==5)assert(Read(1).wet[1]==.9f);
 }
 Init();state.dirt=1;Write(1,state);bool fired=false;
 onMaterial=[&](const char*,unsigned){if(!fired){fired=true;assert(!BeginBrush(1));ResetVisuals();}};
 assert(!BeginBrush(1));onMaterial={};assert(fired&&!s_brush.token);
 for(unsigned mode:{0u,2u}){
  Init();token=Dirty();bool cleanup=false;
  onMaterial=[&](const char* stage,unsigned){if(!cleanup&&!strcmp(stage,"clear")){
   cleanup=true;assert(s_busy&&!BeginBrush(1));ResetVisuals();assert(s_busy&&!BeginBrush(1));
  }};
  if(mode==0)ResetVisuals();if(mode==2)Forget(1);
  onMaterial={};assert(cleanup&&!s_busy&&!s_brush.token&&!CompleteBrush(token,true));
 }
 Init();token=Dirty();NVSESerializationInterface loading;loading.data={1,7,5000};
 loading.onResolve=[](){assert(s_busy&&!BeginBrush(1));ResetVisuals();assert(s_busy&&!BeginBrush(1));};
 LoadRecord(&loading,1,12);assert(!s_busy&&!s_brush.token&&!CompleteBrush(token,true));
 Init();token=Dirty(1,.8f);assert(CompleteBrush(token,true)==1);before=Read(1);
 NVSESerializationInterface saved;Save(&saved);assert(saved.data==std::vector<unsigned>({0}));
 OnWorldReset(true);PrepareLoad();OnPostLoad(false);assert(Read(1).dirt==before.dirt&&Read(1).wet[2]==before.wet[2]);
 OnWorldReset(true);PrepareLoad();saved.at=0;LoadRecord(&saved,1,4);OnPostLoad(true);assert(Dirt(1)==0&&Read(1).wet[2]==0);
 puts("brushing: completion/cancel/duplicate/expiry, isolation, wet preservation, scene identity, lifecycle invalidation, apply/clear failure and callback reset/reentry passed");
}
void ResolveChecks(){
 for(const char* trigger:{"reference","actor","disabled"})for(unsigned mode=0;mode<3;mode++){
  Init();bool fired=false;Actor* actor=new Actor(horses[0]);replacements[1]=actor;
  onIdentity=[&](const char* stage){if(!fired&&!strcmp(stage,trigger)){
   fired=true;
   if(mode==0){delete actor;actor=nullptr;absent[1]=true;}
   if(mode==1)OnWorldReset(false);
   if(mode==2){delete actor;actor=nullptr;replacements[1]=&horses[0];}
  }};
  assert(!Resolve(1)&&fired);onIdentity={};delete actor;replacements[1]=nullptr;absent[1]=false;
 }
 puts("resolver: actual deletion, replacement and epoch reset at reference/actor/disabled native boundaries passed");
}
void RuntimeChecks(){
 using HorseCoatCache::Status;
 Init();Tick();HorseCoatCache::next=Status::Ready;
 Paint(1,5);assert(paths[1]=="cache\\d_0_d2_w0_i0_s0.dds"&&normalPaths[1].empty());
 HorseCoatCache::next=Status::Pending;Paint(1,6);assert(paths[1]=="cache\\d_0_d2_w0_i0_s0.dds");
 HorseCoatCache::next=Status::Ready;assert(Render(1,Read(1)));
 assert(paths[1]=="cache\\d_0_d2_w1_i2_s0.dds"&&normalPaths[1]=="cache\\n_0_d2_w1_i2_s0.dds");
 Paint(1,10);Paint(1,8);unsigned asked=HorseCoatCache::requests;
 assert(paths[1]=="textures\\drivables\\hap_horse\\horse_body_damp_preview_d.dds"&&normalPaths[1].empty()&&sheen[1]==1);
 Paint(1,10);Paint(1,13);assert(HorseCoatCache::requests==asked+2&&paths[1]=="cache\\d_0_d0_w0_i0_s1.dds"&&normalPaths[1]=="cache\\n_0_d0_w0_i0_s1.dds");
 HorseCoatCache::next=Status::Failed;State wet=Read(1);wet.wet[0]=1;assert(!Render(1,wet));
 HorseCoatCache::next=Status::Ready;
 puts("runtime textures: cache paths, pending keeps the look, shipped full-wet brown, failure defers passed");
}
void SweatChecks(){
 using namespace HorseCoatPolicy;
 Init(7);Tick();
 Exertion(1,1,.25f);assert(Find(1)->effort==.25f);Tick(100);
 assert(fabs(Read(1).sweat-.25f/60)<.00001f&&Read(7).sweat==0);
 float sweat=Read(1).sweat;Tick(100);assert(Read(1).sweat<sweat);
 for(int i=0;i<160;i++){Exertion(1,1,.25f);Tick(100);}
 assert(Read(1).sweat>.65f&&paths[1]=="cache\\d_0_d1_w0_i0_s2.dds");
 assert(normalPaths[1]=="cache\\n_0_d1_w0_i0_s2.dds"&&sheen[1]==0);
 State full=Read(1);float rested=full.sweat;
 for(int i=0;i<40;i++)Tick();assert(fabs(Read(1).sweat-(rested-10.0f/240))<.00001f);
 Init();Tick();for(int i=0;i<40;i++){Exertion(1,1,.25f);Tick();}assert(Read(1).sweat==0);
 for(int i=0;i<40;i++){Exertion(1,1,.25f);Tick(1);}assert(Read(1).sweat==0);
 hit=false;for(int i=0;i<40;i++){Exertion(1,1,.25f);Tick(100);}assert(Read(1).sweat==0);
 hit=true;Exertion(1,1,.25f);Exertion(1,0,.25f);Tick(100);assert(Read(1).sweat==0);
 Exertion(1,1,.25f);Tick(20000);assert(Read(1).sweat==0);
 Exertion(1,1,.25f);horses[0].root=&roots[64];Tick(100);assert(Read(1).sweat==0);
 Exertion(1,1,.25f);TESObjectCELL sameID=cell;horses[0].parentCell=&sameID;Tick(100);assert(Read(1).sweat==0);
 Exertion(1,1,.25f);s_clock+=3;Tick(100);assert(Read(1).sweat==0);
 Exertion(1,1,.25f);s_clock+=.6;Tick(100);assert(Read(1).sweat==0);
 for(float invalid:{-1.0f,2.0f,NAN,INFINITY}){Exertion(1,1,.25f);Exertion(1,invalid,.25f);Tick(100);assert(Read(1).sweat==0);}
 for(float invalid:{0.0f,-1.0f,.3f,NAN,INFINITY}){Exertion(1,1,.25f);Exertion(1,1,invalid);Tick(100);assert(Read(1).sweat==0);}
 Init();Tick();s_busy=true;Exertion(1,1,.25f);s_busy=false;Tick(100);assert(Read(1).sweat==0);
 Exertion(1,1,.25f);onProbe=[](){Exertion(1,1,.25f);};Tick(100);onProbe={};
 assert(Find(1)->effort==0);sweat=Read(1).sweat;Tick(100);assert(Read(1).sweat<sweat);
 for(unsigned mode:{0u,1u,3u,4u}){
  Init();Tick();Paint(1,12);float before=Read(1).sweat;Exertion(1,1,.25f);
  if(mode==0){Update(.25f,false,true);Exertion(1,1,.25f);Update(.25f,false,true);}
  if(mode==1){Update(.25f,true,false);Exertion(1,1,.25f);Update(.25f,true,false);}
  if(mode==3){Update(1.0f,true,true);Exertion(1,1,.25f);}
  if(mode==4){ResetVisuals();Observe(1);Exertion(1,1,.25f);}
  Tick(100);assert(Read(1).sweat==before&&Find(1)->effort==0);
 }
 Init();Tick();Paint(1,13);assert(Read(1).sweat==.35f&&paths[1].find("_s1.dds")!=std::string::npos);
 Paint(1,5);Paint(1,7);Paint(1,12);assert(Read(1).dirt==1&&Read(1).wet[1]==1&&Read(1).sweat==1);
 assert(paths[1]=="cache\\d_0_d2_w2_i2_s2.dds"&&normalPaths[1]=="cache\\n_0_d2_w2_i2_s2.dds");
 auto token=BeginBrush(1);assert(token&&CompleteBrush(token,true)==1);assert(Read(1).sweat==1&&Read(1).wet[1]==1&&Dirt(1)==0);
 Paint(1,8);assert(Read(1).sweat==1&&paths[1].find("horse_body_damp_preview_d.dds")!=std::string::npos);
 Paint(1,14);assert(Read(1).sweat==0&&Read(1).wet[2]==1);
 Paint(1,12);Paint(1,10);assert(!s_states.count(1)&&paths[1].empty());
 Paint(1,12);token=Dirty();State state=Read(1);state.sweat=.8f;Write(1,state);bool fired=false;
 onMaterial=[&](const char* stage,unsigned){if(!fired&&!strcmp(stage,"apply")){fired=true;auto changed=Read(1);changed.sweat=.9f;Write(1,changed);}};
 assert(!CompleteBrush(token,true));onMaterial={};assert(fired&&Read(1).sweat==.9f&&Dirt(1)==1);
 NVSESerializationInterface saved;Save(&saved);assert(saved.data==std::vector<unsigned>({1,1,10000}));
 OnWorldReset(true);PrepareLoad();OnPostLoad(false);assert(Read(1).sweat==.9f&&Dirt(1)==1);
 OnWorldReset(true);PrepareLoad();LoadRecord(&saved,1,12);OnPostLoad(true);assert(Read(1).sweat==0&&Dirt(1)==1);
 Init();Tick();Paint(1,12);Save(&saved);assert(saved.data==std::vector<unsigned>({0}));
 State invalid;invalid.sweat=NAN;assert(!Valid(invalid));invalid.sweat=1.1f;assert(!Valid(invalid));
 State appearance;appearance.sweat=kSweatLight;assert(Appearance(appearance).sweat==0);
 appearance.sweat=.151f;assert(Appearance(appearance).sweat==1);
 appearance.sweat=kSweatWorked;assert(Appearance(appearance).sweat==1);
 appearance.sweat=.551f;assert(Appearance(appearance).sweat==2);
 appearance.wet[2]=.1f;assert(Appearance(appearance).sweat==0);
 Init();Tick();Exertion(1,1,.25f);NVSESerializationInterface empty;empty.data={0};LoadRecord(&empty,1,4);
 assert(Find(1)->effort==0&&!Find(1)->seeded);Tick(100);assert(Read(1).sweat==0);
 Init();Tick();Exertion(1,1,.25f);onProbe=[](){onProbe={};Update(.25f,false,true);};Tick(100);
 assert(Read(1).sweat==0&&Find(1)->effort==0&&!Find(1)->seeded);
 puts("sweat: continuous supported motion, blocked jitter, stale/consumed credit, pauses, disabling, brush coexistence, save rollback and callback isolation passed");
}
void RainChecks(){
 using namespace HorseCoatWeather;
 Init(2);Tick();raining=true;exposure[2]=Exposure::Covered;
 Tick();assert(Read(1).wet[2]==0&&Read(2).wet[2]==0&&coverProbes==2);
 Tick();assert(Read(1).wet[2]>0&&Read(2).wet[2]==0);
 unsigned previous=coverProbes;for(int i=0;i<20;i++)Tick();assert(coverProbes==previous);
 for(int i=0;i<260;i++)Tick();assert(Read(1).wet[2]>.95f&&Read(2).wet[2]==0);
 Paint(1,5);for(int i=0;i<40;i++)Tick();assert(Dirt(1)==1);
 unsigned readings=weatherReads;for(int i=0;i<20;i++)Update(.25f,false,true);assert(weatherReads==readings);
 Init(1);Tick();raining=true;for(int i=0;i<40;i++)Tick(100);assert(Read(1).wet[2]>.15f);
 exposure[1]=Exposure::Covered;float wet=Read(1).wet[2];Tick(100);assert(Read(1).wet[2]<wet);
 exposure[1]=Exposure::Open;wet=Read(1).wet[2];Tick(100);assert(Read(1).wet[2]<wet);
 wet=Read(1).wet[2];Tick(100);assert(Read(1).wet[2]>wet);
 wet=Read(1).wet[2];Tick(20000);assert(Read(1).wet[2]<wet);
 wet=Read(1).wet[2];horses[0].parentCell=&otherCell;Tick(100);assert(Read(1).wet[2]==wet);
 Tick(100);assert(Read(1).wet[2]<wet);wet=Read(1).wet[2];Tick(100);assert(Read(1).wet[2]>wet);
 for(unsigned mode=0;mode<4;mode++){
  Init(1);Tick();raining=true;Tick();Tick();wet=Read(1).wet[2];unsigned probes=coverProbes;
  if(mode==0)++revision;
  if(mode==1)cell.worldSpace=&otherCell;
  if(mode==2)cell.interior=true;
  if(mode==3)cell.loadingStage=2;
  Tick();assert(Read(1).wet[2]<=wet);
  if(mode==0)assert(coverProbes==probes+1);
  else assert(Find(1)->coverTime<0);
 }
 Init(1);Tick();raining=true;exposure[1]=Exposure::Unknown;for(int i=0;i<40;i++)Tick();assert(Read(1).wet[2]==0);
 Init(1);Tick();raining=true;Tick();Tick();raining=false;wet=Read(1).wet[2];Tick();assert(Read(1).wet[2]<wet);
 raining=true;wet=Read(1).wet[2];Tick();assert(Read(1).wet[2]<wet);
 for(unsigned mode:{0u,1u,3u,4u}){
  Init(1);Tick();raining=true;bool fired=false;
  onCover=[&](){fired=true;onCover={};
   if(mode==0)OnWorldReset(false);
   if(mode==1)horses[0].root=&roots[64];
   if(mode==3)Update(.25f,true,false);
   if(mode==4)Update(.25f,false,true);
  };
  Tick();assert(fired&&Read(1).wet[2]==0);
  if(mode==0)assert(!Find(1));
  else assert(Find(1)->coverTime<0&&Find(1)->cover==Exposure::Unknown);
 }
 Init();Tick();raining=true;onWeather=[](){onWeather={};OnWorldReset(false);};Tick();assert(s_states.empty()&&!Find(1));
 Init(64);Tick();raining=true;unsigned groundBefore=probes,coverBefore=coverProbes;
 onWeather=[](){onWeather={};Update(.25f,false,true);};Tick();
 assert(probes==groundBefore&&coverProbes==coverBefore&&!s_playing&&Read(1).wet[2]==0);
 Init(1);Tick();raining=true;Tick();Tick();wet=Read(1).wet[2];s_clock+=3;Tick();assert(Read(1).wet[2]<wet);
 Init(64);ridden=0;raining=true;
 for(unsigned frame=0;frame<720;frame++){
  unsigned rays=coverProbes,reads=weatherReads;Update(1.0f/60,true,true);
  assert(coverProbes-rays<=2&&weatherReads-reads<=1);
 }
 for(unsigned id=1;id<=64;id++)assert(Read(id).wet[2]>.01f&&Find(id)->coverTime>=0);
 Init(64);ridden=0;raining=true;
 for(unsigned frame=0;frame<600;frame++){
  for(auto& horse:horses)horse.position.x+=10;
  unsigned rays=coverProbes;Update(1.0f/60,true,true);assert(coverProbes-rays<=2);
 }
 for(unsigned id=1;id<=64;id++)assert(Find(id)->coverTime>=0);
 puts("rain: bounded fair probes, fresh exposure, moving open sky, cover/unknown/rebase, dirt preservation and callback reset passed");
}
int main(){
 Init();Tick();for(int i=0;i<100;i++)Tick(100);
 assert(Read(1).dirt>.1f&&Read(2).dirt==0);
 float dirty=Read(1).dirt;for(int i=0;i<50;i++)Tick();assert(Read(1).dirt==dirty);
 material=0;for(int i=0;i<50;i++)Tick(100);assert(Read(1).dirt==dirty);
 material=2;hit=false;for(int i=0;i<50;i++)Tick(100);assert(Read(1).dirt==dirty);
 hit=true;known=false;for(int i=0;i<50;i++)Tick(100);assert(Read(1).dirt==dirty);
 known=true;Tick(20000);assert(Read(1).dirt==dirty);
 Update(.25f,false,true);horses[0].position.x+=500;Tick();assert(Read(1).dirt==dirty);
 horses[0].parentCell=&otherCell;Tick(100);assert(Read(1).dirt==dirty);
 horses[0].root=&roots[2];Tick(100);assert(Read(1).dirt==dirty);
 Init();Tick();water=10;for(int i=0;i<10;i++)Tick();
 assert(Read(1).wet[0]==1&&Read(1).wet[1]==0&&Read(1).wet[2]==0);
 assert(paths[1].find("_w1_i2_s0.dds")!=std::string::npos&&normalPaths[1].find("cache\\n_")==0&&normalPaths[1].find("_w1_i2_s0.dds")!=std::string::npos&&sheen[1]==0);
 water=65;for(int i=0;i<10;i++)Tick();assert(Read(1).wet[1]==1&&Read(1).wet[2]==0);
 water=120;for(int i=0;i<10;i++)Tick();assert(Read(1).wet[2]==1&&sheen[1]==1);
 assert(paths[1].find("horse_body_damp_preview_d.dds")!=std::string::npos&&normalPaths[1].empty());
 water=-FLT_MAX;for(int i=0;i<380;i++)Tick();assert(Read(1).wet[2]>.4f&&Read(1).wet[2]<.5f);
 assert(paths[1].find("_w3_i1_s0.dds")!=std::string::npos);
 for(int i=0;i<400;i++)Tick();assert(Read(1).wet[2]==0&&paths[1].empty());
 Init();horses[0].position.z=100;ground=100;water=90;for(int i=0;i<12;i++)Tick();assert(Read(1).wet[0]==0);
 Init();horses[0].scale=2;water=60;for(int i=0;i<12;i++)Tick();assert(Read(1).wet[0]==1&&Read(1).wet[1]==0);
 Init();hit=false;water=150;for(int i=0;i<12;i++)Tick();assert(Read(1).wet[2]==0);
 horses[0].inWater=horses[0].isSwimming=true;for(int i=0;i<12;i++)Tick();assert(Read(1).wet[2]==0);
 horses[0].isSwimming=false;horses[0].controllerSwimming=true;
 for(int i=0;i<12;i++)Tick();assert(Read(1).wet[2]==1&&sheen[1]==1);
 assert(paths[1].find("horse_body_damp_preview_d.dds")!=std::string::npos);
 for(int i=0;i<800;i++)Tick();assert(Read(1).wet[2]==1);
 horses[0].controllerSwimming=false;for(int i=0;i<12;i++)Tick();assert(Read(1).wet[2]<1);
 Init();horses[0].controllerSwimming=true;hit=false;water=150;
 for(int i=0;i<12;i++)Tick();assert(Read(1).wet[2]==0);
 Init();horses[0].inWater=horses[0].controllerSwimming=true;hit=false;
 for(int i=0;i<12;i++)Tick();assert(Read(1).wet[2]==0);
 Init();horses[0].inWater=horses[0].controllerSwimming=true;horses[0].position.z=100;ground=100;water=90;
 for(int i=0;i<12;i++)Tick();assert(Read(1).wet[2]==0);
 Init();Tick();Support(1,true,0,-FLT_MAX);auto rays=probes;Tick(10);assert(probes-rays==1);assert(Read(1).dirt>0);
 Init();Tick();Support(1,true,0,-FLT_MAX);horses[0].position.z=100;Tick(10);assert(Read(1).dirt==0);
 Init();Tick();Paint(1,5);assert(Read(1).dirt==1&&Read(2).dirt==0);Paint(1,8);assert(Read(1).wet[2]==1);
 unsigned clearCount=clears;Update(.25f,false,true);Tick();assert(clears==clearCount);
 float wet=Read(1).wet[2];for(int i=0;i<40;i++)Update(.25f,false,true);assert(Read(1).wet[2]==wet);
 Update(.25f,true,false);assert(paths[1].empty());Update(.25f,true,true);assert(!paths[1].empty());
 NVSESerializationInterface ser;Save(&ser);assert(ser.data.size()==3&&ser.data[0]==1&&ser.data[1]==1&&ser.data[2]==10000);
 OnWorldReset(true);PrepareLoad();assert(LoadRecord(&ser,1,12));OnPostLoad(true);assert(Read(1).dirt==1&&Read(1).wet[2]==0);
 Tick();Paint(1,8);OnWorldReset(true);PrepareLoad();OnPostLoad(false);assert(Read(1).dirt==1&&Read(1).wet[2]==1);
 OnWorldReset(true);PrepareLoad();OnPostLoad(true);assert(Read(1).dirt==0);
 Init();OnWorldReset(true);PrepareLoad();ser.data={1,1,10001};ser.at=0;LoadRecord(&ser,1,12);OnPostLoad(true);assert(s_states.empty());
 Init();OnWorldReset(true);PrepareLoad();ser.data={2,1,2500,1,9000};ser.at=0;LoadRecord(&ser,1,20);assert(Read(1).dirt==.25f);
 ser.data={1,1,9000};ser.at=0;LoadRecord(&ser,1,12);assert(Read(1).dirt==.25f);OnPostLoad(true);
 Init();OnWorldReset(true);PrepareLoad();ser.data={1,1,5000};ser.at=0;LoadRecord(&ser,1,13);OnPostLoad(true);assert(s_states.empty());
 Init();OnWorldReset(true);PrepareLoad();ser.data={1,1,5000};ser.at=0;ser.onResolve=[](){OnWorldReset(false);};LoadRecord(&ser,1,12);assert(s_states.empty());ser.onResolve={};
 Init();Tick();onProbe=[](){onProbe={};OnWorldReset(false);};Tick(50);assert(s_states.empty()&&!Find(1));
 Init();Tick();horses[0].deleted=true;Tick();assert(!Find(1));
 Init(64);ridden=0;
 for(unsigned frame=0;frame<600;++frame){
  for(auto& horse:horses)horse.position.x+=100.0f/60;
  unsigned previous=probes;Update(1.0f/60,true,true);assert(probes-previous<=8);
 }
 for(unsigned id=1;id<=64;++id)assert(Read(id).dirt>.005f);
 water=10;for(unsigned frame=0;frame<300;++frame)Update(1.0f/60,true,true);
 for(unsigned id=1;id<=64;++id)assert(Read(id).wet[0]==1&&Read(id).wet[1]==0);
 assert(!HorseCoatPolicy::RecordShape(1,0,0));assert(!HorseCoatPolicy::RecordShape(1,4,4097));
 assert(!HorseCoatPolicy::RecordShape(2,4,0));assert(HorseCoatPolicy::RecordShape(1,4,0));
 assert(HorseCoatPolicy::RecordShape(1,32772,4096));
 Init();Tick();Paint(1,5);Paint(1,12);
 auto appearance=Inspect(1,&horses[0]);assert(appearance.sampled&&appearance.dirt==1&&appearance.sweat==1);
 auto probeCount=probes;for(unsigned n=0;n<100;++n)Inspect(1,&horses[0]);assert(probes==probeCount);
 assert(!Inspect(1,nullptr).sampled&&!Inspect(1,&horses[1]).sampled);
 auto oldRoot=horses[0].root;horses[0].root=nullptr;assert(!Inspect(1,&horses[0]).sampled);horses[0].root=oldRoot;
 BrushChecks();
 RuntimeChecks();
 ResolveChecks();
 SweatChecks();
 RainChecks();
 puts("HorseCoatRuntimeHarness: exposure, masks, drying, pause, cache, isolation, persistence and reset checks passed");
}
'''
with TemporaryDirectory(prefix='horse-coat-runtime-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(fixture + source + checks)
    subprocess.run(['g++', '-std=c++17', '-g', '-O1', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-Wno-multichar', '-I', str(ROOT),
                    str(path / 'test.cpp'), '-o', str(path / 'test')], check=True)
    subprocess.run([str(path / 'test')], check=True)
