"""Run production catch-up and stand selection against travel, collision and callback contracts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]


def body(name):
    return '\n'.join(line for line in (root / name).read_text().splitlines()
                     if not line.startswith(('#include', '#pragma')))


fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <functional>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=int;
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESForm {unsigned refID=0;};
struct TESWorldSpace:TESForm {};
struct TESObjectCELL:TESForm {
 TESWorldSpace* worldSpace=nullptr;bool interior=false,attached=true;
 bool IsInterior(){return interior;}bool IsAttached(){return attached;}
};
struct BaseProcess {unsigned processLevel=0;};
struct TESObjectREFR:TESForm {
 NiVector3 position,rotation;TESObjectCELL* parentCell=nullptr;TESObjectREFR* linked=nullptr;
 bool deleted=false,disabled=false,persistent=false,loaded=true;
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}bool IsPersistent(){return persistent;}
 void* GetRefNiNode(){return loaded?this:nullptr;}
};
struct Actor:TESObjectREFR {
 BaseProcess* baseProcess=nullptr;bool dead=false;int health=73,inventory=21;
 bool GetDead(){return dead;}void SetStartingPosition();
};
struct PositionRequest {TESObjectREFR* fastTravelRef=nullptr;};
struct PlayerCharacter:Actor {PositionRequest* posRequest=nullptr;static PlayerCharacter* GetSingleton();};
struct TimeGlobal {float secondsPassed=.1f;static TimeGlobal* Get(){static TimeGlobal t;return &t;}};
#include "drivables/SceneQueries.h"
#include "drivables/RideContinuation.h"
#include "drivables/HorseArrival.h"
#include "drivables/HorseFastTravel.h"
constexpr unsigned LAYER_CAMERAPICK=40;
static PlayerCharacter player;static Actor horse;static Actor* liveHorse=&horse;
static PlayerCharacter* livePlayer=&player;static BaseProcess process;
static TESWorldSpace world,otherWorld;static TESObjectCELL source,destination;
static TESObjectREFR marker,anchor;static PositionRequest request;
static unsigned generation=1,active=42,command=0,whistle=0;
static bool tethered=false,ridden=false,driving=false,mounting=false,hostile=false;
static bool ground=true,rayBlocked=false,complete=true,water=false,cliff=false;
static float normalZ=1;static unsigned moves=0,homes=0,grounds=0,rays=0,waterQueries=0;
static std::function<void(const char*)> callback;
static std::vector<std::string> logs;
static void Callback(const char* phase){if(callback)callback(phase);}
PlayerCharacter* PlayerCharacter::GetSingleton(){return livePlayer;}
void Actor::SetStartingPosition(){++homes;Callback("home");}
template<class R, class T, class... Args> R ThisCall(unsigned address,T* object,Args... args){
 if constexpr(std::is_void_v<R>){
  assert(address==0x565480);static_cast<TESObjectREFR*>(object)->persistent=true;Callback("persist");
 }else if constexpr(std::is_same_v<R,TESObjectREFR*>){
  assert(address==0x569B80);return object->linked;
 }else {assert(address==0x575D70);return object->parentCell?object->parentCell->worldSpace:nullptr;}
}
namespace Drivables {
 namespace SeatNodeEpoch {void Begin(){}}
 void Log(const char* fmt,...){char b[512];va_list ap;va_start(ap,fmt);vsnprintf(b,sizeof b,fmt,ap);va_end(ap);logs.emplace_back(b);}
 namespace HorseOwnership {
  enum {kCommandFree,kCommandFollow,kCommandWait};
  unsigned ActiveHorseRefID(){return active;}unsigned GetCommand(unsigned){return command;}
 }
 namespace HorseTethers {bool Contains(unsigned){return tethered;}}
 Actor* ResolveWhistleHorse(unsigned id){return liveHorse&&id==42?liveHorse:nullptr;}
 bool HorseWhistleDriving(){return driving;}bool HorseWhistleMounting(){return mounting;}
 bool HorseWhistleRidden(unsigned){return ridden;}bool LivingMountHostile(Actor*){return hostile;}
 bool HorseWhistlePlayerOutdoors(PlayerCharacter* p){return p&&p->parentCell&&!p->parentCell->interior&&p->parentCell->worldSpace;}
 bool HorseWhistleSameSpace(TESObjectREFR* a,TESObjectREFR* b){return a->parentCell&&b->parentCell&&a->parentCell->worldSpace==b->parentCell->worldSpace;}
 unsigned HorseWhistleRefID(){return whistle;}
 void ClearHorseWhistle(bool stop,const char*){assert(stop);whistle=0;Callback("whistle");}
 void SuspendHorseFollowForWhistle(unsigned id){assert(id==42);Callback("follow");}
 void MoveToRefRaw(TESObjectREFR* ref,TESObjectREFR* target,float x,float y,float z){
  assert(ref==liveHorse&&target==livePlayer);++moves;
  ref->position={target->position.x+x,target->position.y+y,target->position.z+z};
  ref->rotation=target->rotation;ref->parentCell=target->parentCell;Callback("move");
 }
 unsigned VehicleFilterInfo(TESObjectREFR*,unsigned layer){assert(layer==LAYER_CAMERAPICK);return 9;}
 namespace RideContinuation {
  Token Capture(Actor* a,AnimData*,bool){Token t;t.generation=generation;t.actor=a;t.actorID=a->refID;return t;}
  bool Current(const Token& t){return t.generation==generation&&((t.actorID==42&&t.actor==liveHorse)||(t.actorID==20&&t.actor==livePlayer));}
  PlayerToken CapturePlayer(TESObjectREFR*){PlayerToken t;t.generation=generation;return t;}
 }
 namespace RideNavigationAccess {
  SceneQueries::Context RayContext(){return {};}
  SceneQueries::Context GroundContext(){return {};}
 }
 namespace SceneQueries {
  bool ProbeGroundSelected(const Context&,const GroundRequest& r,const GroundOutputs& out){
   ++grounds;assert(r.ignoreA==&player&&r.ignoreB==liveHorse&&r.policy->parkedSupport);
   if(out.height)*out.height=(cliff&&std::fabs(r.position.y-player.position.y+220)>1)?-500:player.position.z;
   if(out.normal)*out.normal={0,0,normalZ};Callback("ground");return ground;
  }
  bool ProbeRay(const Context&,const RayRequest& r,const RayOutputs& out){
   ++rays;assert(r.ignoreA==0||r.ignoreA==20);assert(r.ignoreB==0||r.ignoreB==42);
   if(out.complete)*out.complete=complete;if(out.fraction)*out.fraction=rayBlocked?0.5f:1;
   Callback("ray");return rayBlocked;
  }
  bool ProbeWaterHeight(const NiVector3& p,TESObjectCELL*,float& out){++waterQueries;out=p.z+20;Callback("water");return water;}
 }
}
'''

checks = r'''
using namespace Drivables;
static void Frame(int count=1,bool riding=false){for(int i=0;i<count;++i)HorseFastTravel::Observe(livePlayer,riding);}
static void Reset(){
 callback={};++generation;player=PlayerCharacter();horse=Actor();livePlayer=&player;liveHorse=&horse;
 world.refID=1;otherWorld.refID=2;source=TESObjectCELL();destination=TESObjectCELL();
 source.worldSpace=&world;destination.worldSpace=&world;
 player.refID=20;horse.refID=42;player.parentCell=&source;horse.parentCell=&source;
 player.baseProcess=&process;horse.baseProcess=nullptr;process.processLevel=0;
 marker=TESObjectREFR();marker.refID=33;marker.position={20000,30000,100};marker.parentCell=&destination;
 anchor=marker;anchor.refID=34;request.fastTravelRef=&marker;
 active=42;command=whistle=0;tethered=ridden=driving=mounting=hostile=false;
 ground=complete=true;rayBlocked=water=cliff=false;normalZ=1;
 moves=homes=grounds=rays=waterQueries=0;TimeGlobal::Get()->secondsPassed=.1f;logs.clear();Frame();
}
static void Queue(){player.posRequest=&request;Frame();}
static void Land(){player.posRequest=nullptr;player.parentCell=&destination;player.position=marker.linked?anchor.position:marker.position;Frame(4);}
static void Success(){assert(moves==1&&homes==1&&horse.health==73&&horse.inventory==21);assert(horse.position.y<player.position.y-100);Frame(30);assert(moves==1);}
int main(){
 Reset();Queue();Frame(10);assert(!moves);Land();Success();
 Reset();command=HorseOwnership::kCommandFollow;destination.worldSpace=&otherWorld;marker.linked=&anchor;anchor.position={40000,50000,100};Queue();Land();Success();assert(command==HorseOwnership::kCommandFollow);
 //real map requests only, exterior arrival and on foot
 Reset();request.fastTravelRef=nullptr;Queue();Land();assert(!moves);
 Reset();destination.worldSpace=nullptr;destination.interior=true;Queue();Land();assert(!moves);
 Reset();Queue();player.posRequest=nullptr;Frame(200);assert(!moves&&grounds==0);
 Reset();player.posRequest=&request;Frame(1,true);Land();assert(!moves);
 Reset();mounting=true;Queue();mounting=false;Land();assert(!moves);
 for(int mode=0;mode<8;++mode){
  Reset();if(mode==0)command=HorseOwnership::kCommandWait;if(mode==1)tethered=true;
  if(mode==2)ridden=true;if(mode==3)horse.dead=true;if(mode==4)horse.deleted=true;
  if(mode==5)horse.disabled=true;if(mode==6)hostile=true;if(mode==7)active=0;
  Queue();Land();assert(!moves);
 }
 Reset();Queue();command=HorseOwnership::kCommandWait;Land();assert(!moves);
 Reset();Queue();tethered=true;Land();assert(!moves);
 Reset();Queue();active=99;Land();assert(!moves);
 Reset();Queue();++generation;Land();assert(!moves);
 Reset();Queue();player.posRequest=nullptr;player.parentCell=&destination;player.position={90000,90000,0};Frame(200);assert(!moves);
 //content-based request tracking, including reused and replacement allocations
 Reset();Queue();PositionRequest replacement=request;player.posRequest=&replacement;Frame();Land();Success();
 Reset();Queue();marker.position={80000,20000,100};Frame();Land();Success();
 Reset();command=HorseOwnership::kCommandWait;Queue();command=0;Frame();Land();assert(!moves);
 Reset();Queue();request.fastTravelRef=nullptr;Frame();Land();assert(!moves);
 //loading, retry budget, water, cliffs, bad normals and incomplete casts
 Reset();Queue();destination.attached=false;Land();assert(!moves&&grounds==0);destination.attached=true;Frame(4);Success();
 for(int mode=0;mode<6;++mode){
  Reset();if(mode==0)ground=false;if(mode==1)rayBlocked=true;if(mode==2)complete=false;
  if(mode==3)water=true;if(mode==4)cliff=true;if(mode==5)normalZ=NAN;
  Queue();Land();Frame(40);assert(!moves);assert(grounds<=81&&rays<=135);
  unsigned old=grounds;Frame(200);assert(grounds==old);
 }
 Reset();ground=false;Queue();Land();ground=true;Frame(10);Success();
 //state invalidated by any engine boundary never reaches the next mutation
 for(const char* phase:{"ground","water","ray","whistle","follow","persist","move"}){
  Reset();whistle=42;Queue();bool fired=false;
  callback=[&](const char* call){if(!fired&&std::string(call)==phase){fired=true;++generation;Frame();}};
  Land();assert(fired&&homes==0);assert(moves==(std::string(phase)=="move"?1u:0u));
 }
 //callbacks can delete either actor, replace a horse, or move the player
 for(const char* phase:{"ground","follow","persist","move"}){
  Reset();Queue();callback=[&](const char* call){if(std::string(call)==phase)liveHorse=nullptr;};Land();assert(!homes);
  Reset();Queue();callback=[&](const char* call){if(std::string(call)==phase)livePlayer=nullptr;};Land();assert(!homes);
 }
 Reset();Queue();callback=[](const char* call){if(std::string(call)=="ground")player.position.x+=1;};Land();assert(!moves);
 Reset();Queue();callback=[](const char* call){if(std::string(call)=="move")Frame(5);};Land();Success();
 //mounted gate mode still tries the player origin first and does not add water/footprint probes
 Reset();NiVector3 point;float heading=0;assert(HorseArrival::FindStand(&player,&horse,point,heading,false));
 assert(point.x==0&&point.y==0&&point.z==4&&grounds==1&&rays==4&&waterQueries==0);
 puts("horse fast travel: eligibility, arrival, collision, cancellation and reentrancy PASS");
}
'''
code = fixture + '\n' + body('drivables/HorseGateTransitPolicy.h') + '\n'
code += body('drivables/HorseArrival.cpp') + '\n' + body('drivables/HorseFastTravel.cpp') + '\n' + checks
with TemporaryDirectory() as folder:
    cpp = Path(folder) / 'horse_travel.cpp'
    cpp.write_text(code)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']]:
        exe = Path(folder) / 'horse_travel'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
