from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/CompanionParachutes.cpp').read_text()
source = source[source.index('namespace CompanionParachutes'):source.rfind('}') ]
assert source.count('*(void**)0x11C3B3C') == 1
source = source.replace('*(void**)0x11C3B3C', '&loader')

stubs = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <tuple>
#include <vector>
#include "drivables/CompanionParachutePolicy.h"
using UInt32=unsigned;using UInt8=unsigned char;using LONG=int;
unsigned loader=0,loads=0,unloads=0,clones=0,destroyed=0,moves=0;
bool failModel=false,failClone=false;
struct NiVector3 {float x=0,y=0,z=0;};
struct hkVector4 {float x=0,y=0,z=0,w=0;};
struct Matrix {};
struct NiNode;
struct NiAVObject {
 int m_uiRefCount=0;NiNode* m_parent=nullptr;
 struct {Matrix rotate;NiVector3 translate;float scale=1;} m_transformLocal;
 void SetHidden(bool){}
 virtual ~NiAVObject()=default;
};
void NiReleaseObject(NiAVObject* object){assert(object->m_uiRefCount>0);if(!--object->m_uiRefCount){++destroyed;delete object;}}
struct NiNode:NiAVObject {
 std::vector<NiAVObject*> children;
 void AddObject(NiAVObject* o,bool){assert(!o->m_parent);children.push_back(o);o->m_parent=this;++o->m_uiRefCount;}
 void RemoveObject(NiAVObject* o){assert(o->m_parent==this);auto it=std::find(children.begin(),children.end(),o);assert(it!=children.end());children.erase(it);o->m_parent=nullptr;NiReleaseObject(o);}
};
void InterlockedIncrement(LONG* value){++*value;}
void UpdateSceneObject(UInt8*){}
enum {kChuteAnimNone,kChuteAnimHang,kChuteAnimCrouch,kChuteOpen};
constexpr UInt32 kAnimAction_None=0,kAnimAction_Force_Script_Anim=14;
constexpr unsigned kAddr_QueueAnimAction=1,kAddr_SetLifeState=2,kAddr_MakeZRotation=3;
namespace LivingMount {constexpr unsigned kJumpLoopGroup=228;}
const char* kChutePath="canopy";
const char* ChuteModelPath(){return "faction-canopy";}
const char* hang[]={"h0","h1","h2","h3","h4"};
const char* crouch[]={"c0","c1","c2","c3","c4"};
const char* kChuteLandKfs[6][5]={
 {"l00","l01","l02","l03","l04"},{"l10","l11","l12","l13","l14"},{"l20","l21","l22","l23","l24"}};
void ChuteAnimFiles(UInt32 set,const char* const** files,UInt32* count){*files=set==kChuteAnimCrouch?crouch:hang;*count=set==kChuteAnimNone?0:5;}
struct AnimData {enum {kSequence_Movement};UInt32 animGroupIDs[1]={0};};
struct Process {AnimData anim;UInt32 action=0;AnimData* GetAnimData(){return &anim;}UInt32 GetCurrentAction(){return action;}};
struct bhkCharacterController {struct {int supportedState=0;}surfaceInfo;float fallTimeElapsed=1,startingHeight=0;hkVector4 velocity;};
struct TESForm {UInt32 refID=0;bool actor=true;bool IsActor(){return actor;}};
struct TESObjectREFR:TESForm {NiVector3 position,rotation;};
struct Actor:TESObjectREFR {
 enum {kLifeState_Alive=0,kLifeState_Restrained=5};
 UInt32 lifeState=0,type=1,plays=0;bool isTeammate=true,deleted=false,hasCC=true,hasRoot=true,water=false,passenger=false,driver=false;
 unsigned world=1;Process process;Process* baseProcess=&process;bhkCharacterController cc;NiNode root;
 bool IsDeleted(){return deleted;}bool GetDead(){return lifeState==1||lifeState==2;}bool GetRestrained(){return lifeState==5;}
 UInt32 GetActorType(){return type;}NiNode* GetRefNiNode(){return hasRoot?&root:nullptr;}
 void PlayAnimGroup(UInt32 group){++plays;process.anim.animGroupIDs[0]=group;process.action=kAnimAction_Force_Script_Anim;}
};
struct Mates {
 std::vector<TESObjectREFR*> refs;
 struct Iter {Mates* mates;unsigned i;explicit operator bool()const{return i<mates->refs.size();}void operator++(){++i;}TESObjectREFR* Get(){return mates->refs[i];}};
 Iter Begin(){return {this,0};}
};
struct PlayerCharacter:Actor {Mates teammates;static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
std::map<UInt32,TESForm*> forms;
TESForm* LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
std::set<std::pair<UInt32,const char*>> overrides;
void Override(const void* ref,const char* path,bool,bool enable,void*,bool){auto id=((TESForm*)ref)->refID;if(enable)overrides.emplace(id,path);else overrides.erase({id,path});}
auto s_chuteAnimOverride=&Override;bool knvse=true;
void BindChuteAnimations(){s_chuteAnimOverride=knvse?&Override:nullptr;}
ParachutePolicy::FallState s_chuteFall;UInt32 s_chuteState=0;
struct {bool driving=false;}s_playerSession;
namespace RideSave {bool s_original=true;}
namespace SeatOccupancy {bool IsSeatedOccupant(UInt32 id){auto f=LookupForm(id);return f&&f->IsActor()&&((Actor*)f)->passenger;}}
bool IsAiSessionDriver(UInt32 id){auto f=LookupForm(id);return f&&f->IsActor()&&((Actor*)f)->driver;}
bool IsRegisteredVehicleActor(Actor*){return false;}
bool HorseWhistleSameSpace(Actor* a,Actor* b){return a->world==b->world;}
bool ActorInWater(Actor* a){return a->water;}
void* GetCharCtrl(Actor* a){return a&&a->hasCC?&a->cc:nullptr;}
hkVector4 ChuteVelocity(bhkCharacterController* cc){return cc?cc->velocity:hkVector4{};}
void SetWalkerVelocity(Actor* a,float x,float y,float z){assert(std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z));a->cc.velocity={x,y,z,0};}
void ResetFallTime(Actor* a,UInt8*){a->cc.fallTimeElapsed=0;a->cc.startingHeight=a->position.z;}
void ResetFallTime(Actor* a){ResetFallTime(a,nullptr);}
void MoveToRef(Actor* a,Actor* target,float x,float y,float z){++moves;a->position={target->position.x+x,target->position.y+y,target->position.z+z};player.teammates.refs.clear();}
bool IsChuteLoopGroup(unsigned group){return group==228||(group>=236&&group<=239);}
void Log(const char*,...){}
template<class R> R ThisCall(unsigned addr,Actor* actor,UInt32 state){assert(addr==kAddr_SetLifeState);actor->lifeState=state;}
void QueueAnimAction(Actor* actor,int action,std::nullptr_t){actor->process.action=UInt32(action);}
template<class R> R ThisCall(unsigned addr,Matrix*,float){assert(addr==kAddr_MakeZRotation);}
NiAVObject model;
template<class R> R ThisCall(unsigned addr,void*,const char* path,int,int,int,int,int){assert(addr==0x447080&&!strcmp(path,"faction-canopy"));if(failModel)return nullptr;++loads;return &model;}
template<class R> R ThisCall(unsigned addr,NiAVObject* src){assert(addr==0xA5D680&&src==&model);if(failClone)return nullptr;++clones;return new NiAVObject;}
template<class R> R ThisCall(unsigned addr,void*,const char* path,UInt8,int){assert(addr==0x445300&&!strcmp(path,"faction-canopy"));++unloads;}
struct NVSESerializationInterface {
 std::vector<UInt32> data;unsigned offset=0;UInt32 type=0,version=0;bool shortRead=false;
 bool OpenRecord(UInt32 t,UInt32 v){type=t;version=v;return true;}
 void WriteRecord32(UInt32 n){data.push_back(n);}
 UInt32 ReadRecordData(void* dest,UInt32 length){assert(length==4);if(offset>=data.size()||shortRead)return 0;memcpy(dest,&data[offset++],4);return 4;}
 bool ResolveRefID(UInt32 saved,UInt32* id){*id=saved;return saved!=999;}
};
'''

stubs += r'''
auto GetChuteAnimOverride(){return s_chuteAnimOverride;}
const char* const* ChuteLandFiles(UInt32 variant){return kChuteLandKfs[variant];}
bool ChutePlayerDriving(){return s_playerSession.driving;}
bool ChuteCanopyOpen(){return s_chuteState==kChuteOpen;}
bool s_chuteCutAway=false;
bool ChuteCutAway(){return s_chuteCutAway;}
bool ChuteSaveReady(){return RideSave::s_original;}
bool ChuteAiDriver(UInt32 id){return IsAiSessionDriver(id);}
'''

tests = r'''
Actor actors[4];
void clear(){
 CompanionParachutes::Reset();assert(overrides.empty());assert(loads==unloads&&clones==destroyed);
 forms.clear();s_chuteFall={};s_chuteState=0;s_chuteCutAway=false;s_playerSession.driving=false;player.lifeState=0;player.world=1;player.position={0,0,1000};player.rotation={};player.cc.velocity={};player.teammates.refs.clear();
 failModel=failClone=false;knvse=true;s_chuteAnimOverride=&Override;moves=0;RideSave::s_original=true;
 for(unsigned i=0;i<4;i++){auto& a=actors[i];assert(a.root.children.empty());a.refID=100+i;a.lifeState=0;a.plays=0;a.type=1;a.isTeammate=true;a.deleted=false;a.hasCC=a.hasRoot=true;a.water=a.passenger=a.driver=false;a.world=1;a.cc={};a.process={};a.position=player.position;forms[a.refID]=&a;player.teammates.refs.push_back(&a);}
}
void start(){s_chuteState=kChuteOpen;UInt32 refs[]={100,101};CompanionParachutes::Start(refs,2);unsigned before=clones;CompanionParachutes::Update(.1f);assert(clones<=before+1);CompanionParachutes::Update(.1f);}
int main(){
 setvbuf(stdout,nullptr,_IONBF,0);
 using namespace CompanionParachutes;
 for(float height : {15.0f,300.0f}) {
  clear();player.position.z=height*CompanionParachutePolicy::kUnitsPerMetre;
  s_chuteFall.armed=true;UInt32 id=100;Start(&id,1);
  actors[0].cc.velocity={1,2,-30,0};actors[0].cc.fallTimeElapsed=1;
  unsigned before=clones;
  for(int i=0;i<20;++i)Update(.1f);
  assert(states[0].refID==100&&!states[0].deployed&&!states[0].lifeOwned);
  assert(!states[0].canopy&&clones==before&&overrides.empty());
  assert(actors[0].lifeState==Actor::kLifeState_Alive&&actors[0].plays==0);
  assert(actors[0].cc.velocity.z==-30&&actors[0].cc.fallTimeElapsed==1);
  if(height==15) {
   actors[0].cc.surfaceInfo.supportedState=1;Update(.1f);Update(.1f);
   assert(!states[0].refID&&clones==before&&actors[0].cc.fallTimeElapsed==1);
   s_chuteState=kChuteOpen;Update(.1f);assert(clones==before);
  } else {
   s_chuteState=kChuteOpen;Update(.1f);
   assert(states[0].deployed&&states[0].canopy&&actors[0].GetRestrained());
   s_chuteState=0;Update(.1f);assert(states[0].canopy&&actors[0].GetRestrained());
   Suspend();Update(.1f);assert(states[0].canopy&&actors[0].GetRestrained());
   s_chuteCutAway=true;Update(.1f);assert(!states[0].deployed&&!states[0].canopy&&!actors[0].GetRestrained());
  }
 }
 puts("PASS 15 m crash has no canopy or flight assistance; high bailout waits for player deployment, survives a closed canopy and save suspension, releases on a player cut away");
 clear();s_chuteFall.armed=true;Update(.1f);assert(!states[0].refID);
 s_chuteState=kChuteOpen;Update(.1f);assert(states[0].canopy&&moves==0);
 puts("PASS on-foot scanning starts only when the player's canopy opens");
 clear();start();assert(moves==2&&states[0].refID==100&&states[1].refID==101);
 assert(actors[0].GetRestrained()&&actors[1].GetRestrained());
 assert(states[0].canopy&&states[1].canopy&&states[0].canopy!=states[1].canopy);
 assert(states[0].canopy->m_parent==&actors[0].root&&states[0].canopy->m_uiRefCount==2);
 assert(model.m_parent==nullptr&&overrides.size()==20);
 unsigned plays=actors[0].plays;for(int i=0;i<30;i++)Update(.02f);assert(actors[0].plays==plays);
 actors[0].process.anim.animGroupIDs[0]=236;Update(.1f);assert(actors[0].plays==plays);
 actors[0].process.anim.animGroupIDs[0]=3;Update(.1f);assert(actors[0].plays==plays+1);
 puts("PASS snapshot handoff, independent native clones, five-group overrides, held animation and ownership reacquisition");
 player.cc.velocity.z=-8*CompanionParachutePolicy::kHavokPerMetre;Update(.1f);assert(states[0].anim==kChuteAnimCrouch);
 player.cc.velocity.z=-5.5f*CompanionParachutePolicy::kHavokPerMetre;actors[0].position.z=player.position.z;Update(.1f);assert(states[0].anim==kChuteAnimCrouch);
 player.cc.velocity.z=0;Update(.1f);assert(states[0].anim==kChuteAnimHang);
 actors[0].cc.surfaceInfo.supportedState=1;Update(.1f);assert(states[0].lifeOwned);Update(.1f);
 assert(!actors[0].GetRestrained()&&!states[0].canopy&&states[0].landOwned&&states[0].linger>0);
 assert(actors[0].process.action==kAnimAction_None);for(int i=0;i<21;i++)Update(.1f);assert(!states[0].refID);
 puts("PASS sink/tuck hysteresis, confirmed touchdown, native action handback and landing override linger");
 clear();start();Suspend();assert(!actors[0].GetRestrained()&&!states[0].canopy&&overrides.empty());
 NVSESerializationInterface ser;Save(&ser);assert(ser.version==2&&ser.data.size()==5&&ser.data[0]==2);
 Update(.1f);assert(actors[0].GetRestrained()&&states[0].canopy);Reset();s_chuteState=0;Load(&ser,2,20);assert(!actors[0].GetRestrained());Update(.1f);assert(actors[0].GetRestrained());
 Reset();ser.offset=0;Load(&ser,1,8);assert(!states[0].refID);ser.data={33};ser.offset=0;Load(&ser,1,136);assert(!states[0].refID);
 ser.data={3,100,100,999};ser.offset=0;Load(&ser,1,16);assert(states[0].refID==100&&!states[1].refID);Reset();
 ser.data={1,100};ser.offset=0;ser.shortRead=true;Load(&ser,1,8);assert(!states[0].refID);
 clear();UInt32 pending=100;Start(&pending,1);Update(.1f);
 NVSESerializationInterface waiting;Save(&waiting);assert(waiting.data==std::vector<UInt32>({1,100,0}));
 Reset();Load(&waiting,2,12);Update(.1f);assert(states[0].refID==100&&!states[0].deployed&&!states[0].canopy);
 s_chuteState=kChuteOpen;Update(.1f);assert(states[0].canopy);
 clear();start();forms.erase(100);Update(.1f);Reset();s_chuteState=0;
 waiting.offset=0;Load(&waiting,2,12);assert(states[0].resumeAfterCleanup&&!states[0].deployed);
 forms[100]=&actors[0];actors[0].lifeState=Actor::kLifeState_Alive;
 Update(.1f);Update(.1f);assert(states[0].refID==100&&!states[0].deployed&&!states[0].canopy);
 s_chuteState=kChuteOpen;Update(.1f);assert(states[0].canopy);
 clear();ser.shortRead=false;ser.offset=0;ser.data={1,100};Load(&ser,1,8);Update(.1f);
 assert(states[0].refID==100&&!states[0].deployed&&!states[0].canopy);
 Reset();ser.offset=0;ser.data={1,100,2};Load(&ser,2,12);assert(!states[0].refID);
 ser.offset=0;ser.data={1,100};Load(&ser,2,12);assert(!states[0].refID);
 puts("PASS save releases transient actor state, live resume, refID load, malformed counts/lengths, duplicate and unresolved IDs");
 clear();actors[0].type=0;knvse=false;start();assert(states[0].canopy&&actors[0].GetRestrained()&&overrides.empty());
 clear();actors[0].type=0;start();assert(states[0].anim==kChuteAnimNone&&states[1].anim==kChuteAnimHang);
 actors[0].isTeammate=false;actors[1].lifeState=1;Update(.1f);assert(!states[0].refID&&!states[1].refID&&actors[1].lifeState==1);
 clear();actors[0].lifeState=5;start();assert(states[0].refID==101&&actors[0].lifeState==5);
 actors[1].lifeState=6;Update(.1f);assert(!states[0].refID&&actors[1].lifeState==6);
 clear();start();actors[0].water=true;actors[1].world=2;Update(.1f);assert(!states[0].refID&&!states[1].refID);
 clear();start();actors[0].hasRoot=false;Update(.1f);assert(!actors[0].GetRestrained()&&!states[0].canopy);actors[0].hasRoot=true;Update(.1f);assert(states[0].canopy);
 actors[0].hasCC=false;for(int i=0;i<52;i++)Update(.1f);assert(!states[0].refID&&!actors[0].GetRestrained());
 clear();start();forms.erase(100);Update(.1f);assert(states[0].cleanupPending&&actors[0].root.children.empty());
 Reset();assert(states[0].cleanupPending&&!states[0].lifeOwned);forms[100]=&actors[0];actors[0].lifeState=0;
 Update(.1f);assert(!states[0].refID&&overrides.empty()&&actors[0].lifeState==0);
 clear();start();forms.erase(100);Update(.1f);Reset();
 NVSESerializationInterface oldSave;oldSave.data={1,100};Load(&oldSave,1,8);assert(states[0].resumeAfterCleanup);
 forms[100]=&actors[0];actors[0].lifeState=0;Update(.1f);assert(states[0].refID==100&&!states[0].cleanupPending);
 Update(.1f);assert(states[0].lifeOwned&&states[0].canopy);
 clear();failModel=true;start();assert(actors[0].GetRestrained()&&!states[0].canopy);unsigned attempts=loads;Update(.1f);assert(loads==attempts);
 clear();failClone=true;start();assert(!states[0].canopy&&loads==unloads);
 puts("PASS creature/absent kNVSE fallback, foreign life state, death, dismissal, water, world change, missing actor/controller/root and model failure");
 clear();s_chuteFall.armed=true;actors[0].cc.surfaceInfo.supportedState=1;actors[2].position.x+=3000;actors[3].world=2;
 Scan(&player);assert(states[0].refID==101&&!states[1].refID&&moves==0);
 clear();start();player.lifeState=1;Update(.1f);assert(!states[0].refID&&!states[1].refID);
 clear();actors[0].cc.surfaceInfo.supportedState=1;UInt32 id=100;Start(&id,1);for(int i=0;i<8;i++)Update(.1f);assert(!states[0].refID&&!actors[0].GetRestrained());
 clear();player.cc.velocity.x=NAN;Start(&id,1);assert(!states[0].refID&&moves==0);
 clear();start();actors[0].cc.velocity.z=NAN;Update(.1f);assert(!states[0].refID&&!actors[0].GetRestrained());
 clear();RideSave::s_original=false;Start(&id,1);assert(!states[0].refID&&moves==0);
 clear();puts("PASS airborne-only nearby scan, player death, supported bailout grace and idempotent cleanup");
}
'''

with TemporaryDirectory(prefix='companion-chute-') as temp:
    path = Path(temp)
    cpp = path / 'harness.cpp'
    cpp.write_text(stubs + source + tests)
    exe = path / 'harness'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', '-Wno-multichar', '-I', str(root),
                    str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
