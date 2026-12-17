"""Replay tether ownership, placement and cosave transitions before/after extraction."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
before = subprocess.check_output(['git', 'show', '195aa417:Drivables.cpp'], cwd=root, text=True)
after = (root / 'drivables/HorseTethers.cpp').read_text()


def block(source, signature):
    start = source.index(signature)
    opening = source.index('{', start)
    depth, end = 1, opening + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def baseline():
    state = before[before.index('\tstruct TetheredHorse\n'):before.index('\tstatic bool s_prevExitKey')]
    result = 'constexpr UInt32 kHorseTetherRecordVersion=1,kHorseTetherRecordEntrySize=9;\n' + state
    result += before[before.index('\tstatic void ResolveHitchingPostBase()'):before.index('\tbool IsLivingMountActor(')]
    result += before[before.index('\tstatic bool ValidHorseTetherLifeState('):before.index('\tstatic void ClearHitchingPostPrompt(')]
    for signature in ['bool RideHorseTethered(', 'bool TetherRideHorse(', 'bool ReleaseRideHorseTether(',
                      'static bool ReleaseHorseTether(', 'static void ForgetHorseTetherRef(',
                      'static void CompletePendingHorseTether(']:
        result += block(before, '\t' + signature) + '\n'
    result += 'void Save(NVSESerializationInterface* ser) {\n'
    result += block(before, "\t\tif (ser->OpenRecord('DRVQ', kHorseTetherRecordVersion))") + '\n}\n'
    load = block(before, "\t\t\telse if (type == 'DRVQ')")
    load = load[load.index('\t\t\t\tif (version !='):load.rindex('\n\t\t\t}')]
    # the outer single iteration stands in for the enclosing record loop's continue
    result += 'void LoadRecord(NVSESerializationInterface* ser,UInt32 version,UInt32 length) { do {\n' + load + '\n} while(false); }\n'
    clear = block(before, '\tvoid ClearPersist(')
    result += 'void ClearPersistent(bool loadingSave) {\n' + clear[clear.index('\t\ts_pendingHorseTether ='):clear.index('\t\ts_persist.clear();')] + '\n}\n'
    result += 'void OnPostLoad(bool succeeded) {\n' + block(block(before, '\tvoid OnPostLoad('), '\t\tif (s_tetherLoadAttempt)') + '\n}\n'
    result += 'void PrepareLoad() { s_tetheredHorses.clear(); s_pendingHorseTether=PendingHorseTether(); }\n'
    queue = block(before, '\tstatic bool TryBeginHorseTether(')
    queue = queue[queue.index('\t\tUInt32 occupied ='):queue.index('\t\tBankScope player')]
    result += 'bool QueuePending(Actor* horse,TESObjectREFR* post) {\n' + queue + 'return true; }\n'
    result += '''
void Init(){ResolveHitchingPostBase();}
bool Contains(UInt32 id){return RideHorseTethered(id);}
TESObjectREFR* NearestPost(Actor* horse){return NearestHitchingPost(horse);}
bool Attach(UInt32 horse,UInt32 post,bool(*)(UInt32),const SceneQueries::Context&){return TetherRideHorse(horse,post);}
bool ReleaseRide(UInt32 id){return ReleaseRideHorseTether(id);}
bool Release(Actor* horse){return ReleaseHorseTether(horse);}
void Forget(UInt32 id){ForgetHorseTetherRef(id);}
void Reconcile(){ReconcileHorseTethers();}
void CompletePending(Actor* horse,UInt32 id,const SceneQueries::Context&){CompletePendingHorseTether(horse,id);}
void OnWorldReset(bool loading){PrepareHorseTetherWorldReset(loading);}
void Update(float dt,const SceneQueries::Context&){UpdateTetheredHorsePresentations(dt);s_tetherReconcileTimer+=dt;if(s_tetherReconcileTimer>=1){s_tetherReconcileTimer=0;ReconcileHorseTethers();}}
bool HasPending(){return s_pendingHorseTether.horseRefID!=0;}
UInt32 PendingPost(){return s_pendingHorseTether.postRefID;}
void CancelPending(UInt32 id){if(s_pendingHorseTether.horseRefID==id)s_pendingHorseTether=PendingHorseTether();}
'''
    return result


fixture = r'''
#include "drivables/HorseIdlePolicy.h"
#include "drivables/MountNoun.h"
namespace MountNoun=Drivables::MountNoun;
#include "audio/ContextActionAudio.h"

namespace ContextActionAudio=Drivables::ContextActionAudio;
#include <functional>
#include <cstdint>
#include <cmath>
#include <cfloat>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include <string>
using UInt32=uint32_t;using UInt8=uint8_t;
struct NiVector3{float x=0,y=0,z=0;};
struct Transform{NiVector3 translate;};
struct NiAVObject{
    enum{kNiFlag_Hidden=1};
    NiAVObject* m_parent=nullptr;UInt32 m_flags=0;bool shape=false;
    Transform m_transformLocal,m_transformWorld;
    std::map<std::string,NiAVObject*> children;
    NiAVObject* GetTriShape(){return shape?this:nullptr;}
    void SetHidden(bool hidden){if(hidden)m_flags|=1;else m_flags&=~1u;}
};
using NiNode=NiAVObject;
constexpr UInt32 kFormType_TESObjectREFR=1,kFormType_TESObjectACTI=2,kFormType_BGSListForm=3;
struct TESForm{UInt32 refID=0,typeID=1;bool actor=false;bool IsActor(){return actor;}bool GetIsReference(){return actor||typeID==kFormType_TESObjectREFR;}};
struct TESObjectCELL;
struct TESObjectREFR:TESForm{
    TESForm* baseForm=nullptr;TESObjectCELL* parentCell=nullptr;NiNode* node=nullptr;
    NiVector3 position,rotation;bool deleted=false,disabled=false,present=true;
    bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}
    NiNode* GetRefNiNode(){return node;}
};
struct Actor:TESObjectREFR{
    enum{kLifeState_Alive=0,kLifeState_Restrained=6};
    UInt32 lifeState=0;bool dead=false,living=true,petting=false,feed=false,idle=false;
    bool GetDead(){return dead;}
};
struct RefList{
    std::vector<TESObjectREFR*> refs;
    struct Iterator{RefList* list;size_t index=0;explicit operator bool(){return index<list->refs.size();}void operator++(){++index;}TESObjectREFR* Get(){return list->refs[index];}};
    Iterator Begin(){return{this};}
};
struct TESObjectCELL{bool interior=false;RefList objectList;int locked=0;bool IsInterior(){return interior;}};
struct GridCellArray{UInt32 gridSize=0;TESObjectCELL**gridCells=nullptr;};
struct TES{GridCellArray*gridCellArray=nullptr;static TES*GetSingleton();};
struct DataHandler{static DataHandler*GetSingleton();};
struct BGSListForm:TESForm{struct{struct Iterator{explicit operator bool(){return false;}void operator++(){}TESForm*Get(){return nullptr;}};Iterator Begin(){return{};}}list;};
static TES world;static DataHandler data;static bool dataAvailable=true;
TES*TES::GetSingleton(){return &world;}DataHandler*DataHandler::GetSingleton(){return dataAvailable?&data:nullptr;}
static Actor horses[12];static TESObjectREFR posts[3];static TESForm postBase;
static NiNode roots[12],spare[12],lead[12],head[12],middle[12],endNode[12],parents[12],postRoots[3];
static TESObjectCELL cells[4];static TESObjectCELL*cellPointers[4];static GridCellArray grid;
static UInt32 riding=0,lookups=0,idleCount=8;static bool playWorks=true,probeWorks=true;
static float probeHeight=0;static UInt32 teleportRemoves=0,restrainRemoves=0;
static uint64_t digest=1469598103934665603ull;
static void Hash(UInt32 n){digest=(digest^n)*1099511628211ull;}
static void Hash(float f){UInt32 n;memcpy(&n,&f,4);Hash(n);}
static void Event(UInt32 kind,UInt32 id=0){Hash(kind);Hash(id);}
static void Log(const char*,...){}
static TESForm*LookupForm(UInt32 id){for(auto&h:horses)if(h.present&&h.refID==id)return &h;for(auto&p:posts)if(p.present&&p.refID==id)return &p;return nullptr;}
static bool AnySessionDriving(UInt32 id){return id==riding;}
static bool IsLivingMountActor(TESObjectREFR*r){return r&&r->IsActor()&&((Actor*)r)->living;}
static bool HorsePettingActive(UInt32 id){auto*f=LookupForm(id);return f&&f->IsActor()&&((Actor*)f)->petting;}
static TESForm*EditorLookup(const char*name){if(!strcmp(name,"DrvHorseHitchingPostBases"))return nullptr;assert(!strcmp(name,"DrvHorseHitchingPost"));++lookups;return &postBase;}
static void Lock(TESObjectCELL*c){assert(c->locked==0);++c->locked;Event(1);}
static void Unlock(TESObjectCELL*c){assert(c->locked==1);--c->locked;Event(2);}
static UInt8* Find(UInt8*raw,const char*name){auto*n=(NiAVObject*)raw;auto it=n->children.find(name);Event(3);return it==n->children.end()?nullptr:(UInt8*)it->second;}
static UInt32*Filter(Actor*h,UInt32*out){Event(4,h->refID);*out=0x12340001;return out;}
static void UpdateSceneObject(UInt8*raw){auto*n=(NiAVObject*)raw;Event(5);Hash(n->m_transformLocal.translate.x);Hash(n->m_transformLocal.translate.y);Hash(n->m_transformLocal.translate.z);Hash(n->m_flags);}
static NiVector3 WorldDeltaToLocal(NiAVObject*,const NiVector3&v){return v;}
static void SetAngleZ(TESObjectREFR*r,float x,float y,float z){Event(6,r->refID);Hash(z);r->rotation={x,y,z};}
static void TeleportActor(Actor*h,const NiVector3&v){Event(7,h->refID);h->position=v;if(teleportRemoves==h->refID)h->present=false;}
static void SetVehicleLifeState(Actor*h,UInt32 state){Event(8,h->refID);Hash(state);h->lifeState=state;if(restrainRemoves==h->refID)h->present=false;}
static void PlayOneShotVol(const char*file,float vol,const NiVector3*at){Event(9);for(;*file;++file)Hash((UInt32)(unsigned char)*file);Hash(vol);Hash(at->x);Hash(at->y);Hash(at->z);}
namespace Drivables::ContextActionAudio {void PlayAt(const NiVector3& at,Cue cue){assert(cue==Cue::Untether);PlayOneShotVol("Data\\Sound\\fx\\drivables\\actions\\untether.wav",.8f,&at);}}
static void CornerMessage(const char*){Event(10);}
static const char* MountNounOf(void*){return "horse";}
namespace HorseAppearance{void SetTetherBridle(Actor*h,bool on){Event(11,h->refID);Hash((UInt32)on);}}
static bool campEnabled=false,socialBusy=false;static unsigned campSelections=0;static std::function<void()> onIdleStop,onIdlePlay;
namespace HorseCamp{bool Applies(unsigned){return campEnabled;}float Delay(unsigned,unsigned,bool){return 3;}unsigned char Select(unsigned,unsigned,unsigned char){++campSelections;return HorseIdlePolicy::kLook;}}
namespace HorseSocial{bool Busy(unsigned){return socialBusy;}}
namespace HorseVoice{const char* Path(TESObjectREFR*,const char* path,char(&)[260]){return path;}const char* Route(TESObjectREFR*,const char* path,char(&)[260],bool){return path;}}
namespace HorseMount{
bool FeedIdleActive(Actor*h){return h->feed;}
bool TetherIdleActive(Actor*h){return h->idle;}
void StopTetherIdle(Actor*h){Event(12,h->refID);h->idle=false;if(onIdleStop)onIdleStop();}
UInt32 TetherIdleCount(){return idleCount;}
bool PlayTetherIdle(Actor*h,UInt32 variation){Event(13,h->refID);Hash(variation);h->idle=playWorks;if(onIdlePlay)onIdlePlay();return playWorks;}
float TetherIdleSeconds(UInt32 variation){return 1.0f+variation;}
}
static std::function<void()> onLeaderReleased;
namespace CompanionMounts{void LeaderUntethered(UInt32 horse,UInt32 post){Event(14,horse);Hash(post);if(onLeaderReleased)onLeaderReleased();}}
namespace Hints{inline void Used(const char*){}}
namespace SceneQueries{
struct Context{void*driveBody=nullptr;UInt32 frame=0;bool(*isVehicleBase)(TESForm*)=nullptr;};
struct GroundRequest{NiVector3 position;UInt32 filterInfo;TESObjectREFR*ignoreA=nullptr,*ignoreB=nullptr;};
struct GroundOutputs{float*height;};
bool ProbeGroundSelected(const Context&,const GroundRequest&r,const GroundOutputs&o){assert(r.filterInfo==0x12340025);assert(r.ignoreA&&r.ignoreB);Event(15,r.ignoreA->refID);Hash(r.position.x);Hash(r.position.y);Hash(r.position.z);*o.height=probeHeight;return probeWorks;}
}
static SceneQueries::Context context;
static bool ProbeGround(float x,float y,float z,UInt32 filter,float*out,void*,void*,TESObjectREFR*a,TESObjectREFR*b){return SceneQueries::ProbeGroundSelected(context,{{x,y,z},filter,a,b},{out});}
struct NVSESerializationInterface{
    std::vector<UInt8> bytes;size_t cursor=0;UInt32 tag=0,version=0;bool open=true;std::map<UInt32,UInt32> remap;
    bool OpenRecord(UInt32 t,UInt32 v){tag=t;version=v;return open;}
    void WriteRecord8(UInt8 v){bytes.push_back(v);}
    void WriteRecord32(UInt32 v){for(int i=0;i<4;++i)bytes.push_back((v>>(8*i))&255);}
    UInt8 ReadRecord8(){assert(cursor<bytes.size());return bytes[cursor++];}
    UInt32 ReadRecord32(){UInt32 v=0;for(int i=0;i<4;++i)v|=(UInt32)ReadRecord8()<<(8*i);return v;}
    bool ResolveRefID(UInt32 id,UInt32*out){auto i=remap.find(id);if(i!=remap.end()){*out=i->second;return i->second!=0;}*out=id;return id!=0;}
};
'''

rest = (root / 'drivables/HorseTetherRest.cpp').read_text()
commands = (root / 'drivables/HorseCommandRuntime.cpp').read_text()
rest_fixture = r'''
#include "drivables/HorseTetherRestPolicy.h"
namespace HorseTetherRest {
    std::map<UInt32,HorseTetherRestPolicy::Entry> s_entries;
    BEGIN_HITCH
    ANNOUNCE
}
'''.replace('BEGIN_HITCH', block(rest, 'void BeginHitch(')).replace('ANNOUNCE', block(rest, 'void NotifyMountOrUntether('))

untether = r'''
namespace HorseTethers {using ::Release;}
namespace HorseCommandMenu {enum {kActionUntether};}
namespace RideContinuation {bool Current(Actor* captured){return LookupForm(1)==captured;}}
namespace HorseOwnership {
    unsigned reads=0;
    const char* DisplayName(Actor* horse){assert(horse==LookupForm(1)&&!horse->IsDeleted());++reads;return "Horse";}
}
static void Untether(Actor* horse){
    auto action=HorseCommandMenu::kActionUntether;
    auto continuation=horse;
    UInt32 refID=horse->refID;
    UNTETHER_COMMAND
}
'''.replace('UNTETHER_COMMAND', block(commands, 'if (action == HorseCommandMenu::kActionUntether)'))

driver = r'''
static void Setup(){
    s_tetheredHorses.clear();s_tetherLoadSnapshot.clear();s_pendingHorseTether={};s_tetherLoadAttempt=false;s_tetherReconcileTimer=0;
    s_hitchingPostBaseFormID=0;s_hitchingPostBaseResolved=false;
    dataAvailable=playWorks=probeWorks=true;riding=lookups=teleportRemoves=restrainRemoves=0;idleCount=8;probeHeight=0;
    postBase={99,kFormType_TESObjectACTI,false};
    for(auto&c:cells)c={};for(int i=0;i<4;++i)cellPointers[i]=&cells[i];grid={2,cellPointers};world.gridCellArray=&grid;
    for(int i=0;i<3;++i){posts[i]={};postRoots[i]={};posts[i].refID=100+i;posts[i].baseForm=&postBase;posts[i].parentCell=&cells[i];posts[i].node=&postRoots[i];posts[i].position={(float)i*250,0,0};cells[i].objectList.refs.push_back(&posts[i]);}
    for(int i=0;i<12;++i){
        horses[i]={};horses[i].actor=true;horses[i].refID=1+i;horses[i].parentCell=&cells[0];horses[i].node=&roots[i];horses[i].position={(float)i*10,25,0};
        roots[i]={};spare[i]={};lead[i]={};head[i]={};middle[i]={};endNode[i]={};parents[i]={};
        lead[i].shape=true;middle[i].m_parent=endNode[i].m_parent=&parents[i];head[i].m_transformWorld.translate={3,4,50};
        roots[i].children={{"Tether Lead",&lead[i]},{"Reins_Bn_Head_L",&head[i]},{"Reins_Bn_Neck_L",&middle[i]},{"Reins_Bn_Hand_L",&endNode[i]}};
        spare[i].children=roots[i].children;
    }
    Init();assert(lookups==1&&s_hitchingPostBaseFormID==99);Init();assert(lookups==1);
}
static void State(){
    auto rows=[](const auto&map){Hash((UInt32)map.size());for(auto&entry:map){const auto&r=entry.second;Hash(entry.first);Hash(r.postRefID);Hash((UInt32)r.savedLifeState);Hash((UInt32)r.unresolvedPasses);Hash((UInt32)r.positioned);Hash((UInt32)r.idleScheduled);Hash((UInt32)r.idleRequested);Hash((UInt32)r.nodesMissingLogged);Hash(r.anchorAlong);Hash(r.postSide);Hash(r.idleTimer);Hash(r.idleCycle);Hash((UInt32)(r.sceneRoot!=nullptr));Hash((UInt32)(r.leadShape!=nullptr));Hash((UInt32)(r.leadHead!=nullptr));Hash((UInt32)(r.leadMiddle!=nullptr));Hash((UInt32)(r.leadEnd!=nullptr));}};
    rows(s_tetheredHorses);rows(s_tetherLoadSnapshot);Hash(s_pendingHorseTether.horseRefID);Hash(s_pendingHorseTether.postRefID);Hash((UInt32)s_pendingHorseTether.savedLifeState);Hash((UInt32)s_tetherLoadAttempt);Hash(s_tetherReconcileTimer);
    for(auto&h:horses){Hash(h.lifeState);Hash(h.position.x);Hash(h.position.y);Hash(h.position.z);Hash(h.rotation.z);Hash((UInt32)h.idle);}
}
int main(){
    Setup();assert(NearestPost(&horses[0])==&posts[0]);posts[0].disabled=true;assert(NearestPost(&horses[0])==&posts[1]);cells[0].interior=true;assert(!NearestPost(&horses[0]));cells[0].interior=false;posts[0].disabled=false;
    assert(!Attach(500,100,AnySessionDriving,context));riding=1;assert(!Attach(1,100,AnySessionDriving,context));riding=0;
    assert(QueuePending(&horses[0],&posts[0]));assert(HasPending()&&PendingPost()==100);
    for(UInt32 i=2;i<=6;++i)assert(Attach(i,100,AnySessionDriving,context));assert(!Attach(7,100,AnySessionDriving,context));
    CompletePending(&horses[0],1,context);assert(!HasPending()&&s_tetheredHorses.size()==6);
    for(auto&a:s_tetheredHorses){assert(a.second.positioned);for(auto&b:s_tetheredHorses)if(a.first!=b.first)assert(a.second.anchorAlong!=b.second.anchorAlong||a.second.postSide!=b.second.postSide);}
    assert(!QueuePending(&horses[7],&posts[0]));assert(Attach(1,100,AnySessionDriving,context));assert(!Attach(1,101,AnySessionDriving,context));
    NVSESerializationInterface saved;Save(&saved);assert(saved.tag=='DRVQ'&&saved.version==1&&saved.bytes.size()==4+6*9);assert(saved.bytes[0]==6&&saved.bytes[4]==1&&saved.bytes[8]==100&&saved.bytes[12]==0);
    Update(.2f,context);State();OnWorldReset(true);assert(s_tetheredHorses.empty()&&s_tetherLoadSnapshot.size()==6);for(auto&r:s_tetherLoadSnapshot)assert(!r.second.sceneRoot&&!r.second.positioned&&!r.second.idleRequested);
    ClearPersistent(true);PrepareLoad();OnPostLoad(false);assert(s_tetheredHorses.size()==6);Reconcile();for(int i=0;i<6;++i)assert(horses[i].lifeState==Actor::kLifeState_Restrained);State();
    OnWorldReset(true);PrepareLoad();auto copy=saved;copy.remap[1]=0;copy.remap[100]=101;LoadRecord(&copy,1,(UInt32)copy.bytes.size());assert(s_tetheredHorses.size()==5&&s_tetheredHorses.begin()->second.postRefID==101);OnPostLoad(true);assert(s_tetherLoadSnapshot.empty());State();
    PrepareLoad();auto malformed=saved;LoadRecord(&malformed,2,(UInt32)malformed.bytes.size());assert(malformed.cursor==0&&s_tetheredHorses.empty());LoadRecord(&malformed,1,3);assert(malformed.cursor==0);LoadRecord(&malformed,1,5);assert(malformed.cursor==4&&s_tetheredHorses.empty());
    NVSESerializationInterface tooMany;tooMany.WriteRecord32(4097);LoadRecord(&tooMany,1,4);assert(s_tetheredHorses.empty());
    auto invalidState=saved;invalidState.bytes[12]=4;invalidState.remap[100]=0;LoadRecord(&invalidState,1,(UInt32)invalidState.bytes.size());assert(s_tetheredHorses[1].savedLifeState==0&&s_tetheredHorses[1].postRefID==0);Reconcile();assert(s_tetheredHorses.empty());
    Setup();assert(Attach(1,100,AnySessionDriving,context));posts[0].present=false;for(int i=0;i<4;++i){Reconcile();assert(Contains(1));}Reconcile();assert(!Contains(1)&&horses[0].lifeState==0);
    Setup();teleportRemoves=1;assert(!Attach(1,100,AnySessionDriving,context)&&!Contains(1));Setup();restrainRemoves=1;assert(!Attach(1,100,AnySessionDriving,context)&&!Contains(1));
    Setup();assert(Attach(1,100,AnySessionDriving,context));horses[0].present=false;Forget(100);assert(s_tetheredHorses[1].postRefID==0);horses[0].present=true;Reconcile();assert(!Contains(1));
    Setup();assert(Attach(1,100,AnySessionDriving,context));assert(ReleaseRide(1)&&horses[0].lifeState==0);assert(!ReleaseRide(1));assert(Attach(1,100,AnySessionDriving,context));assert(Release(&horses[0]));
    assert(QueuePending(&horses[0],&posts[0]));CancelPending(2);assert(HasPending());CancelPending(1);assert(!HasPending());assert(QueuePending(&horses[0],&posts[0]));CompletePending(nullptr,1,context);assert(!Contains(1)&&!HasPending());
    Setup();UInt32 seed=81723;
    for(unsigned step=0;step<16000;++step){
        seed=seed*1664525u+1013904223u;unsigned i=(seed>>8)%12,op=(seed>>16)%16;auto&h=horses[i];
        switch(op){
        case 0:Hash((UInt32)Attach(h.refID,100+(i%3),AnySessionDriving,context));break;
        case 1:Hash((UInt32)ReleaseRide(h.refID));break;
        case 2:h.node=h.node?nullptr:&roots[i];break;
        case 3:h.node=&spare[i];break;
        case 4:h.feed=!h.feed;break;
        case 5:h.petting=!h.petting;break;
        case 6:playWorks=!playWorks;break;
        case 7:posts[i%3].disabled=!posts[i%3].disabled;break;
        case 8:Forget(h.refID);break;
        case 9:idleCount=(seed>>4)%12;break;
        case 10:probeHeight=(float)((seed>>6)%900)-450;break;
        case 11:probeWorks=!probeWorks;break;
        case 12:if(!HasPending())QueuePending(&h,&posts[i%3]);break;
        case 13:CompletePending(&h,h.refID,context);break;
        case 14:if(step%41==0){OnWorldReset(true);PrepareLoad();OnPostLoad((seed&1)!=0);}break;
        case 15:if(step%43==0)ClearPersistent(false);break;
        }
        Update(.016f+(step%5)*.08f,context);State();
    }
    ClearPersistent(false);assert(s_tetheredHorses.empty()&&s_tetherLoadSnapshot.empty());
    for(auto&c:cells)assert(c.locked==0);
    printf("horse tethers: 16000 steps, lifecycle/placement/serialization digest %016llx\n",(unsigned long long)digest);
}
'''


def native_fixture(source):
    replacements = {
        '((TESForm*(__cdecl*)(const char*))0x483A00)': 'EditorLookup',
        '((void(__thiscall*)(TESObjectCELL*))0x541AC0)': 'Lock',
        '((void(__thiscall*)(TESObjectCELL*))0x541AE0)': 'Unlock',
        '((UInt32*(__thiscall*)(Actor*, UInt32*))kAddr_GetActorFilterInfo)': 'Filter',
        '((UInt32*(__thiscall*)(Actor*, UInt32*))0x931ED0)': 'Filter',
        '((UInt8*(__cdecl*)(UInt8*, const char*))\n\t\t\t\tkAddr_GetObjectByName)': 'Find',
        'UInt8* tes = *(UInt8**)kAddr_TESPtr;\n\t\tGridCellArray* grid = tes ? *(GridCellArray**)(tes + 0x08) : nullptr;':
            'TES* tes=TES::GetSingleton();GridCellArray*grid=tes?tes->gridCellArray:nullptr;',
    }
    for old, new in replacements.items():
        source = source.replace(old, new)
    source = re.sub(
        r'\(\(UInt8\s*\*\s*\(__cdecl\*\)\(UInt8\*, const char\*\)\)\s*kAddr_GetObjectByName\)',
        'Find',
        source,
    )
    assert '__thiscall' not in source and '__cdecl' not in source
    return source


with TemporaryDirectory(prefix='horse-tethers-') as temp:
    temp = Path(temp)
    current = block(after, 'namespace Drivables::HorseTethers')
    current = current[current.index('{') + 1:-1]
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']]:
        outputs = []
        for name, source in [('before', baseline().replace(r'hap_horse\\untether.wav', r'actions\\untether.wav').replace('1.0f, &soundAt', '.8f, &soundAt')), ('after', current)]:
            path = temp / (name + '.cpp')
            extra = r"""
    using namespace HorseTetherRestPolicy;
    for(bool pending:{false,true}){
        Setup();
        auto& rest=HorseTetherRest::s_entries[1];
        rest={};
        assert(Attach(1,100,AnySessionDriving,context));
        for(int i=0;i<49;++i)StepHitched(rest,.5f,10,true);
        assert(Attach(1,100,AnySessionDriving,context));
        assert(rest.realSeconds==24.5f);
        assert(Release(&horses[0]));
        if(pending){
            assert(QueuePending(&horses[0],&posts[0]));
            CompletePending(&horses[0],1,context);
        }else assert(Attach(1,100,AnySessionDriving,context));
        assert(Contains(1));
        auto first=StepHitched(rest,.5f,10+1.f/24,true);
        assert(!first.fullRest&&!rest.earned&&rest.realSeconds==.5f);
        assert(StepHitched(rest,.1f,10+2.f/24,true).fullRest);
        assert(Release(&horses[0]));
        StepRiding(rest,.5f);
        assert(Attach(1,100,AnySessionDriving,context));
        assert(rest.wellRestedRemaining==kWellRestedDurationSeconds-.5f);
    }
    for(int mode:{0,1,2}){
        Setup();
        assert(Attach(1,100,AnySessionDriving,context));
        onLeaderReleased=[mode](){
            if(mode==1)horses[0].present=false;
            if(mode==2)horses[0].deleted=true;
        };
        HorseOwnership::reads=0;
        Untether(&horses[0]);
        assert(HorseOwnership::reads==(mode==0?1u:0u));
        onLeaderReleased={};
    }
    Setup();assert(Attach(1,100,AnySessionDriving,context));
    onIdleStop=[](){s_tetheredHorses.clear();horses[0].present=false;};
    assert(!Release(&horses[0]));
    onIdleStop={};
    Setup();campEnabled=true;assert(Attach(1,100,AnySessionDriving,context));
    for(unsigned n=0;n<100;++n)Update(.1f,context);
    assert(campSelections>0);
    auto& row=s_tetheredHorses[1];row.idleRequested=true;horses[0].idle=true;
    socialBusy=true;onIdleStop=[](){s_tetheredHorses.clear();};
    Update(.1f,context);assert(s_tetheredHorses.empty());onIdleStop={};socialBusy=false;
    for(bool stop:{false,true}){
        Setup();assert(Attach(1,100,AnySessionDriving,context));
        auto& active=s_tetheredHorses[1];active.idleScheduled=true;active.idleRequested=stop;active.idleTimer=0;
        (stop?onIdleStop:onIdlePlay)=[](){s_tetheredHorses.clear();};
        UpdateTetheredHorsePresentations(.1f,context);assert(s_tetheredHorses.empty());onIdleStop=onIdlePlay={};
    }
""" if name == 'after' else ''
            run_driver = driver[:driver.rfind('}')] + extra + driver[driver.rfind('}'):]
            command = untether if name == 'after' else ''
            path.write_text(fixture + rest_fixture + native_fixture(source) + command + run_driver)
            exe = temp / name
            subprocess.run(['g++', '-std=c++17', '-Wno-multichar', '-I', str(root), *flags, str(path), '-o', str(exe)], check=True)
            outputs.append(subprocess.check_output([str(exe)], text=True))
        assert outputs[0] == outputs[1], outputs
        print(flags[0], outputs[1].strip())
