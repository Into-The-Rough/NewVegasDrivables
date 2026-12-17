from pathlib import Path
from TransitionFixtureSchema import legacy_transition_schema
import argparse
import configparser
import json
import re
import subprocess

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path)
parser.add_argument('--revision')
parser.add_argument('--lifetime', action='store_true')
parser.add_argument('--expect-baseline-failure', action='store_true')
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
def load(path):
    return (subprocess.check_output(['git', 'show', args.revision + ':' + path], cwd=root, text=True)
            if args.revision else legacy_transition_schema((root / path).read_text()))


companion = legacy_transition_schema(args.source.read_text()) if args.source else load('drivables/CompanionPassenger.cpp')
occupancy = load('drivables/SeatOccupancy.cpp')
clone = load('drivables/SeatClone.cpp')
clone_interface = load('drivables/SeatClone.h')
source = companion + occupancy + clone


def definition(name, struct=False, text=None):
    text = source if text is None else text
    pattern = (r'\b(?:struct|enum)\s+' + name + r'[^{};]*\{' if struct else
               r'\b(?:static\s+)?[\w:*&<>]+\s+' + name + r'\([^;{}]*\)\s*\{')
    match = re.search(pattern, text)
    assert match, name
    depth = 1
    for pos in range(match.end(), len(text)):
        depth += (text[pos] == '{') - (text[pos] == '}')
        if not depth:
            return text[match.start():pos + 1] + (';' if struct else '')
    raise AssertionError(name)


preamble = r'''
#include <cassert>
#include <cmath>
#include <cstring>
#include <map>
#include <vector>
#include <cstdio>
#include <functional>
#include <cstdint>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
#else
#include <strings.h>
#endif
#include "drivables/ConfigKeys.h"
#include "drivables/RideContinuation.h"
#include "drivables/FloatingPassengerPolicy.h"
#include "drivables/SeatOccupancy.h"
using namespace Drivables;
#ifndef _MSC_VER
using LONG=long;
#define _stricmp strcasecmp
#define __cdecl
#endif
#undef InterlockedExchange
#undef InterlockedCompareExchange
#define InterlockedExchange TestInterlockedExchange
#define InterlockedCompareExchange TestInterlockedCompareExchange
LONG InterlockedExchange(volatile LONG* p,LONG v){LONG old=*p;*p=v;return old;}
LONG InterlockedCompareExchange(volatile LONG* p,LONG v,LONG old){LONG r=*p;if(r==old)*p=v;return r;}
struct NiVector3 {float x=0,y=0,z=0;};
struct NiFixedString {const char* name;static NiFixedString Intern(const char* n){return {n};}};
struct NiNode;
struct NiAVObject {enum {kNiFlag_Hidden=1};UInt32 m_flags=0;struct {NiVector3 translate;} m_transformWorld;NiNode* GetNiNode();};
NiAVObject deckExits[3];bool deckLoaded=false,deckSockets=true;unsigned deckLookups=0;
struct NiNode {UInt32 m_flags=0;NiNode* m_parent=nullptr;void RemoveObject(NiNode* n){n->m_parent=nullptr;}
 NiAVObject* GetObjectByName(NiFixedString* name){++deckLookups;
  for(unsigned i=0;i<3;i++){std::string expected="BoatPassengerExit"+std::to_string(i+1);if(expected==name->name)return deckSockets?&deckExits[i]:nullptr;}
  assert(false);return nullptr;}
} deckRoot;
NiNode* NiAVObject::GetNiNode(){return &deckRoot;}
struct NiControllerSequence {enum {kState_Animating=1};UInt32 state=1;float weight=1,lastScaledTime=0;const char* sequenceName="seat";};
using BSAnimGroupSequence=NiControllerSequence;
constexpr UInt32 kFormType_TESObjectREFR=1,kFormType_TESIdleForm=2,kAVCode_Health=3;
struct TESForm {UInt32 refID=0,typeID=0;bool actor=false,actorBase=false;bool IsActor(){return actor;}bool IsActorBase(){return actorBase;}const char* GetEditorID(){return "";}};
struct TESIdleForm:TESForm {};
struct TESActorBaseData {enum {kFlags_NoKnockdowns=1<<26};UInt32 flags=0;};
struct TESActorBase:TESForm {TESActorBaseData baseData;struct {const char* path="";const char* GetModelPath(){return path;}} model;};
struct TESObjectREFR:TESForm {TESForm* baseForm=nullptr;NiVector3 position;TESForm* parentCell=nullptr;NiNode* GetRefNiNode(){return actor||deckLoaded?&deckRoot:nullptr;}};
struct AnimIdle {TESForm* idleForm=nullptr;BSAnimGroupSequence* agSequence=nullptr;};
std::function<void()> onPlay,onStop;unsigned plays=0,stops=0;
bool stopPlaying=false;
struct AnimData {bool live=true;enum {kSequence_Movement=1,kSequence_Idle=3};BSAnimGroupSequence* animSequence[8]={};AnimIdle* idleAnim=nullptr;void PlayIdle(TESIdleForm*){++plays;auto call=onPlay;if(call)call();}void StopIdle(){idleAnim=nullptr;++stops;auto call=onStop;if(call)call();}};
class BaseProcess {public:bool wants=false,out=false;AnimData anim;AnimData* replacement=nullptr;bool GetWantsWeaponOut(){return wants;}bool IsWeaponOut(){return out;}AnimData* GetAnimData(){return replacement?replacement:&anim;}};
using Process=BaseProcess;
struct hkpCharacterProxy {NiVector3 velocity;};
struct bhkCharacterController {float gravityMult=1,startingHeight=0,fallTimeElapsed=0;NiVector3 velocity;void* refObject=nullptr;};
struct Actor:TESObjectREFR {
 enum {kLifeState_Alive=0,kLifeState_Unconscious=3,kLifeState_Restrained=5};
 UInt32 lifeState=0,actorType=1;bool dead=false,isTeammate=true,ghost=false,hidden=false,disabled=false;
 Process process;Process* baseProcess=&process;bhkCharacterController cc;
 struct {float value=100;float GetActorValue(UInt32){return value;}} avOwner;
 bool GetDisabled(){return disabled;}bool GetDead(){return dead;}bool GetIsGhost(){return ghost;}UInt32 GetActorType(){return actorType;}
 void SetWantsWeaponOut(bool b){if(baseProcess)baseProcess->wants=b;}
 const char* GetName(){return "follower";}
};
struct Mates {
 std::vector<TESObjectREFR*> refs;
 struct Iter {Mates* owner;size_t i;operator bool(){return i<owner->refs.size();}void operator++(){++i;}TESObjectREFR* Get(){return owner->refs[i];}};
 Iter Begin(){return {this,0};}
};
struct PlayerCharacter:Actor {AnimData* animData1stPerson=nullptr;Mates teammates;static PlayerCharacter* GetSingleton();} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
std::map<UInt32,TESForm*> forms;
TESForm* LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
TESObjectREFR vehicle;TESForm cell;
Actor actors[6];TESActorBase humanBase,dogBase,robotBase;TESIdleForm chair,dogIdle,humanIdle,seatIdle;NiNode clones[3];
UInt32 frame=10,cloneReleases=0,parkMoves=0;bool mutateList=false;
namespace Drivables {struct VehicleSessionState {bool driving=true,driveActive=true,airborne=false;struct {bool rollover=false;} rolloverPose;unsigned mountPhase=0;UInt32 vehRefID=10;float heading=0;Config cfg;
 struct {float fvWX=0,fvWY=0;} planarMotion;
 struct {float contactAccelerationLong=0,contactAccelerationLat=0;} dynamics;};}
VehicleSessionState s_playerSession;
Config s_cfgGlobal;
using Session=VehicleSessionState;Session otherSession;Session* s_cur=&s_playerSession;
unsigned s_cycleAPGeneration=0;
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->driveActive)
#define s_vehRefID (s_cur->vehRefID)
TESObjectREFR* ResolveVehicleRef(UInt32 id){TESForm* form=LookupForm(id);return form&&(form->IsActor()||form->typeID==kFormType_TESObjectREFR)?static_cast<TESObjectREFR*>(form):nullptr;}
UInt32 DrivablesFrame(){return frame;}
bool IsAiSessionDriver(UInt32){return false;}
bool IsRegisteredVehicleActor(TESObjectREFR*){return false;}
namespace OneBody {bool IsHull(UInt32 id){return id==10||id==11||(id>=200&&id<300);}}
bool ActorHasGhost(Actor* a){return a->ghost;}
void SetActorGhost(Actor* a,bool b){a->ghost=b;}
void SetLifeState(Actor* a,UInt32 v){a->lifeState=v;if(mutateList){mutateList=false;player.teammates.refs.clear();}}
void ClearWalkerVelocity(Actor* a){a->cc.velocity={};}
void* GetCharCtrl(Actor* a){return a?&a->cc:nullptr;}
void ResetFallTime(Actor* a,void*){a->cc.fallTimeElapsed=0;}
void MoveToRef(Actor* a,TESObjectREFR* v,float x,float y,float z){a->parentCell=v->parentCell;a->position={v->position.x+x,v->position.y+y,v->position.z+z};if(z==20)++parkMoves;}
unsigned teleports=0,hides=0,visualRestores=0;
void TeleportActor(Actor* a,NiVector3 p){++teleports;a->position=p;}
void SetAngleZ(Actor*,float,float,float){}
UInt32 SiblingFormID(TESObjectREFR*,UInt32 id){return 0x01000000|id;}
NiVector3 driverSeat={0,38,10};
bool ResolveDriverBodySeat(TESObjectREFR*,NiVector3& out){out=driverSeat;return true;}
void Log(const char*,...){}
void EndCompanionRide(bool=true);
void BeginCompanionRide(TESObjectREFR*,const Config&,bool=true);
namespace Boarding {
unsigned entries=0,exits=0;
void SeatChange(TESObjectREFR* ref,const NiVector3&,bool leaving){assert(ref==&vehicle);if(leaving)++exits;else ++entries;}
}
namespace OccupantMotion {
struct State {};
unsigned updates=0;
void Update(State&,float,float,float,bool){++updates;}
}
namespace OccupantSway {
struct State {OccupantMotion::State motion;};
void Restore(State&,NiNode*){++visualRestores;}
void Apply(State&,NiNode*,NiNode*,bool){}
bool Eligible(const Config&){return true;}
}
namespace TandemStoker {
unsigned presents=0;
void Present(NiNode*,TESObjectREFR*,const Config&){++presents;}
}
namespace RiderFitness {
bool armour=false;
bool PowerArmourRefused(Actor*,const Config&){return armour;}
}
bool IsCompanionPassenger(UInt32);
namespace IdleQueue {
constexpr float kPatience=2.5f;
bool Live(AnimData* data,Actor*){return data&&data->live;}
unsigned withdrawals=0;
std::function<void()> onWithdraw;
struct Request {
 AnimData* tree=nullptr;
 bool Bind(AnimData* data){bool changed=tree&&tree!=data;tree=data;return changed;}
 void Withdraw(AnimData*){++withdrawals;auto call=onWithdraw;if(call)call();}
 bool Observe(AnimData*,float){return true;}
 bool Ready(AnimData* data,Actor* actor){return Live(data,actor);}
 bool Submit(AnimData* data,TESIdleForm* form){data->PlayIdle(form);return true;}
 void Stop(AnimData* data){if(data&&data->idleAnim)data->StopIdle();}
};
}
namespace IdleCleanup {
void StopOwned(AnimData* data,UInt32 formID){if(data&&data->idleAnim&&data->idleAnim->idleForm&&formID&&data->idleAnim->idleForm->refID==formID)data->StopIdle();}
}
constexpr UInt32 kActorTypeCharacter=1;constexpr float kBoardRange=2000;
constexpr UInt32 kTeammateSnapshotCapacity=32;
'''

capacities = '\n'.join(re.findall(r'constexpr UInt32 k(?:SeatVehicle|Occupant)Capacity = [^;]*;', occupancy))
capacities += '\n' + '\n'.join(re.findall(r'constexpr UInt32 kLifeStateEssentialDown = [^;]*;', occupancy))
state_types = capacities + '\n' + '\n'.join(definition(n, True, occupancy) for n in (
    'PassengerPresentationState', 'OccupantView', 'PassengerState', 'SeatVehicle', 'PassengerBaseState'))
#a companion takes the real-body view only while the knockdown refusal is ready, the body's pose is a bound no-op here
body_types = r'''
namespace Drivables {
bool SaveLoadWindowOpen(){return false;}
unsigned occupantBodies=0;
void ReleaseOccupantBody(Actor*,TESObjectREFR*,const NiVector3&){++occupantBodies;}
}
namespace Drivables::HorseFalls {bool knockReady=false;bool KnockRefusalReady(){return knockReady;}}
#include "drivables/SeatedBodyPolicy.h"
namespace Drivables::SeatedBody {
unsigned bodyUpdates=0,bodyEnds=0,bodyDisarms=0;
struct Guard{Actor* actor=nullptr;Actor* OwnedActor() const{return actor;}Actor* Resolve() const{return actor&&!actor->dead?actor:nullptr;}void BeforeSave(bool){}};
struct Pose{Guard guard;NiVector3 rootTranslate{},ground{};float heldZ=0;UInt32 seat=0;bool announced=false,refused=false,groundValid=false,armsManaged=false,player=false;
 bool sealed=false,weaponSaved=false,savedWantsWeapon=false,savedWeaponOut=false;};
void Begin(Pose& p,Actor* a,const NiVector3&,float,UInt32){p=Pose();p.guard.actor=a;if(a&&a->baseProcess){p.weaponSaved=true;p.savedWantsWeapon=a->baseProcess->wants;}}
void Suspend(Pose&,Actor*){}
void Disarm(Pose&,Actor*){++bodyDisarms;}
void Update(Pose&,Actor*,TESObjectREFR*,const VehicleSessionState&,const NiVector3&,float,float){++bodyUpdates;}
void Present(Pose&,Actor*,TESObjectREFR*,bool){}
void End(Pose&,Actor*,bool,const char*){++bodyEnds;}
bool Shown(const Pose&){return false;}
}
#include "drivables/SeatFirePolicy.h"
namespace Drivables::SeatFire {bool Enabled(){return true;}}
namespace Drivables::PlayerSeat {unsigned lefts=0;void Left(UInt32,UInt32,const char*){++lefts;}}
namespace Drivables::CowboyLasso {bool HorseHasStowedCaptive(UInt32){return false;}}
namespace Drivables::SeatedCorpse {
SeatFirePolicy::Corpse stepResult=SeatFirePolicy::Corpse::Leave;unsigned released=0;
SeatFirePolicy::Corpse Step(Actor*,TESObjectREFR*,float,float){return stepResult;}
bool Holding(unsigned){return stepResult==SeatFirePolicy::Corpse::Hold;}
void Release(unsigned,const char*){++released;}
}
'''
clone_types = ('namespace Drivables::SeatClone {\n' + definition('Visual', True, clone_interface) + r'''
bool Build(Visual&,Actor*,NiNode*,const char*,const NiVector3&,float,bool=false);bool Attach(Visual&,NiNode*,UInt32,bool=false);void Advance(Visual&);
void Release(Visual&);bool Visible(const Visual&);bool ManagerBlending(AnimData*);BSAnimGroupSequence* HoverSequence(AnimData*);
}
''')
globals_ = r'''
PassengerState s_passengers[kOccupantCapacity];PassengerBaseState s_passengerBases[kOccupantCapacity];
SeatedBody::Pose s_bodies[kOccupantCapacity];
SeatVehicle s_vehicles[kSeatVehicleCapacity];unsigned s_generation=0;
volatile LONG s_passengerRootMotionRefIDs[kOccupantCapacity]={};
UInt32 s_cloneBuildFrame=0;
void HidePassengerRoot(PassengerState& s,Actor* a){++hides;if(!a->hidden){a->hidden=true;s.rootHideOwned=true;}}
''' + definition('InvalidatePassengerPresentation', False, occupancy) + r'''
void ResetPassengerVisual(PassengerState& s,Actor* a){if(s.rootHideOwned)a->hidden=false;s.rootHideOwned=false;}
bool PassengerIdlePlaying(PassengerState&,Actor* a,AnimData*& out){out=a->baseProcess?a->baseProcess->GetAnimData():nullptr;return out&&stopPlaying;}
'''
scene = r'''
UInt8* GetVehicleNode(TESObjectREFR*){return (UInt8*)&deckRoot;}
NiAVObject visualFrame,testDoor;
NiAVObject* __cdecl FindVisual(UInt8*,const char* name){if(!strcmp(name,"TestDoor"))return &testDoor;assert(!strcmp(name,"RotControl"));return &visualFrame;}
const std::uintptr_t kAddr_GetObjectByName=(std::uintptr_t)&FindVisual;
const char* cloneSequence=nullptr;bool failBuild=false;
'''
clone_stubs = r'''
namespace Drivables::SeatClone {
void ReleaseNiObject(NiNode* n){for(auto& s:SeatOccupancy::s_passengers)assert(s.clone.seatRoot!=n&&s.clone.sequence==nullptr);++cloneReleases;}
bool Attach(Visual& visual,NiNode*,UInt32,bool){return visual.seatRoot!=nullptr;}
void Advance(Visual&){}
bool ManagerBlending(AnimData*){return false;}
bool Build(Visual& visual,Actor*,NiNode*,const char* name,const NiVector3&,float,bool){cloneSequence=name;if(failBuild)return false;
 for(unsigned i=0;i<3;i++)if(&SeatOccupancy::s_passengers[i].clone==&visual)visual.seatRoot=&clones[i];return true;}
''' + '\n'.join(definition(n, False, clone) for n in ('Release', 'Visible', 'HoverSequence')) + '\n}\n'
companion_globals = 'UInt32 s_companionVehicleRefID=0;\n'
for late in re.findall(r'constexpr float kLateBoard\w+ = [^;]*;|static float s_lateBoardTimer[^;]*;', companion):
    companion_globals += late + '\n'
if 'struct PassengerContinuation' in occupancy:
    state_types += '\n' + definition('PassengerContinuation', True, occupancy)
    core = legacy_transition_schema((root / 'Drivables.cpp').read_text())
    def core_function(marker):
        begin = core.index(marker);opening = core.index('{', begin);depth = 1
        for end in range(opening + 1, len(core)):
            depth += (core[end] == '{') - (core[end] == '}')
            if not depth:
                return core[begin:end + 1]
        raise AssertionError(marker)
    scene += '\nnamespace Drivables {\n' + '\n'.join(core_function(marker) for marker in
        ['RideContinuation::Token RideContinuation::Capture(', 'bool RideContinuation::Current(']) + '\n}\n'
occupancy_names = ('OccupantIndex','BodyOf','VehicleOf','SeatsOf','FindVehicle','OpenRecord','SessionOf',
         'ResolveActor','ResolvePassenger','ResolvePassengerVehicle',
         'ApplyPassengerController','RestorePassengerController','PassengerCapsulePosition',
         'PassengerActorBase','ApplyPassengerNoKnockdown','RestorePassengerNoKnockdown','Down','Standing',
         'CapturePassenger','PassengerCurrent','StopPassengerIdle','ReleasePassengerPresentation','ExitPoint','MovePassengerOut',
         'ReleaseBodyOccupant','ReleasePassenger','ProtectPassenger','ApplyPassengerState','FloatingPassenger','OpenVehicle',
         'SeatAuthored','Seat','BodyToCopy','UpdateBodyOccupant','HoldCorpse','UpdatePassenger','LateUpdatePassenger','ApplyPassengerVisual',
         'PresentDoors','UpdateVehicle','LateUpdate','PresentBodyOccupant','Publish',
         'RestoreSway','BeginDismount','ReleaseVehicle','BeforeSave','OnWorldReset','IsOpen','Suspended',
         'Generation','ResolveVehicle','Inspect','SeatedIndex','IsSeatedOccupant','IsSeatedCompanion','IsSeatedBody',
         'OccupantVehicle','Count','At')
names = ('ResolveActor','TeammatePresent','PassengerSeatAccepts','PassengerSeatAuthored','AssignPassenger',
         'CompanionSeat','SnapshotTeammates','SelectSeatOccupant','LogUnboarded',
         'BeginCompanionRide','BoardLateCompanions','UpdateCompanionRide','LateUpdateCompanionRide',
         'ApplyCompanionPassengerVisual','SnapshotCompanionRide','BeginCompanionDismount','EndCompanionRide',
         'ReleaseCompanionRideForSave','HasCompanionPassenger','HasCompanionGunner',
         'SuppressCompanionRootMotion','IsCompanionPassenger','HasVisibleCompanionPassenger','SeatedCompanions')
floating = 'bool FloatingPassenger(' in occupancy
production = ('namespace Drivables::SeatOccupancy {\n' + state_types + globals_
    + '\n'.join(definition(n, False, occupancy) for n in occupancy_names) + '\n}\n'
    + clone_stubs + companion_globals + '\n'.join(definition(n, False, companion) for n in names)
    + '\nusing namespace Drivables::SeatOccupancy;\nstruct RideSeats {PassengerState* begin(){return s_passengers;}PassengerState* end(){return s_passengers+3;}} rideSeats;\n')

tests = r'''
void reset(){
 onPlay={};onStop={};stopPlaying=false;plays=stops=OccupantMotion::updates=0;s_cur=&s_playerSession;++s_cycleAPGeneration;s_playerSession.driveActive=true;
 EndCompanionRide(false);forms.clear();player.teammates.refs.clear();cloneReleases=parkMoves=0;mutateList=false;frame+=10;
 Boarding::entries=Boarding::exits=0;
 s_playerSession.cfg={};s_playerSession.heading=0;deckLoaded=false;deckSockets=true;deckLookups=0;
 humanBase={};humanBase.refID=50;humanBase.actorBase=true;dogBase={};dogBase.refID=51;dogBase.actorBase=true;dogBase.model.path="Creatures\\Dog\\Skeleton.nif";
 robotBase={};robotBase.refID=52;robotBase.actorBase=true;robotBase.model.path="Creatures\\Eyebot\\Skeleton.nif";
 vehicle={};vehicle.refID=10;vehicle.typeID=kFormType_TESObjectREFR;vehicle.parentCell=&cell;forms[10]=&vehicle;
 forms[50]=&humanBase;forms[51]=&dogBase;forms[52]=&robotBase;
 chair.refID=0x3BCB;chair.typeID=kFormType_TESIdleForm;forms[chair.refID]=&chair;
 dogIdle.refID=0x01000C12;dogIdle.typeID=kFormType_TESIdleForm;forms[dogIdle.refID]=&dogIdle;
 humanIdle.refID=0x01000C13;humanIdle.typeID=kFormType_TESIdleForm;forms[humanIdle.refID]=&humanIdle;
 seatIdle.refID=0x01000E0D;seatIdle.typeID=kFormType_TESIdleForm;forms[seatIdle.refID]=&seatIdle;
 for(int i=0;i<6;i++){actors[i]={};actors[i].baseProcess=&actors[i].process;actors[i].actor=true;actors[i].refID=100+i;actors[i].baseForm=&humanBase;actors[i].parentCell=&cell;forms[100+i]=&actors[i];player.teammates.refs.push_back(&actors[i]);}
 s_playerSession.driving=true;s_playerSession.vehRefID=10;
}
Config car(){Config c;c.numCompanions=3;c.passengerSeats[0].sideOffset=-76;
 for(int i=1;i<3;i++){c.passengerSeats[i].positionSet=true;c.passengerSeats[i].fwdOffset=-73.4f;c.passengerSeats[i].sideOffset=i==1?0:-76;c.passengerSeats[i].capsuleSideSet=true;c.passengerSeats[i].capsuleSideOffset=i==1?90:-90;}return c;}
void publish(){for(int i=0;i<3;i++)if(s_passengers[i].active)s_passengers[i].clone.seatRoot=&clones[i];}
void restored(int i){assert(actors[i].lifeState==Actor::kLifeState_Alive&&!actors[i].ghost&&!actors[i].hidden&&actors[i].cc.gravityMult==1);}
int main(){
 reset();Config enclosed;enclosed.numCompanions=1;enclosed.passengerSeats[0].enclosed=true;
 player.teammates.refs.resize(1);BeginCompanionRide(&vehicle,enclosed);
 assert(HasCompanionGunner(10)&&!HasCompanionGunner(11));
 assert(s_passengers[0].enclosed&&actors[0].hidden&&Boarding::entries==0);
 UpdateCompanionRide(.1f);ApplyCompanionPassengerVisual();
 assert(!s_passengers[0].clone.seatRoot&&plays==0&&actors[0].hidden);
 actors[0].disabled=true;assert(!HasCompanionGunner(10));actors[0].disabled=false;
 actors[0].isTeammate=false;assert(!HasCompanionGunner(10));actors[0].isTeammate=true;
 actors[0].actorType=0;assert(!HasCompanionGunner(10));actors[0].actorType=1;
 actors[0].lifeState=1;assert(!HasCompanionGunner(10));actors[0].lifeState=3;assert(!HasCompanionGunner(10));
 actors[0].lifeState=Actor::kLifeState_Restrained;assert(HasCompanionGunner(10));
 forms.erase(100);assert(!HasCompanionGunner(10));forms[100]=&actors[0];
 ReleaseCompanionRideForSave();assert(!HasCompanionGunner(10));
 UpdateCompanionRide(.1f);assert(HasCompanionGunner(10)&&actors[0].hidden);
 EndCompanionRide(true);assert(!HasCompanionGunner(10));restored(0);
 reset();Config c=car();mutateList=true;BeginCompanionRide(&vehicle,c);
 assert(Boarding::entries==3&&Boarding::exits==0);
 assert(HasCompanionPassenger()&&!HasVisibleCompanionPassenger(vehicle.refID));
 s_passengers[0].clone.seatRoot=&clones[0];clones[0].m_parent=&deckRoot;
 assert(HasVisibleCompanionPassenger(vehicle.refID)&&!HasVisibleCompanionPassenger(999));
 clones[0].m_flags=NiAVObject::kNiFlag_Hidden;assert(!HasVisibleCompanionPassenger(vehicle.refID));
 clones[0].m_flags=0;s_passengers[0].suspended=true;assert(!HasVisibleCompanionPassenger(vehicle.refID));
 s_passengers[0].suspended=false;clones[0].m_parent=nullptr;assert(!HasVisibleCompanionPassenger(vehicle.refID));
 s_passengers[0].clone.seatRoot=nullptr;
 for(int i=0;i<3;i++){assert(s_passengers[i].refID==100u+i&&IsCompanionPassenger(100+i)&&SuppressCompanionRootMotion(100+i));assert(actors[i].cc.gravityMult==0);}
 assert(!IsCompanionPassenger(0)&&!IsCompanionPassenger(999));for(int i=3;i<6;i++)assert(actors[i].lifeState==Actor::kLifeState_Alive&&!IsCompanionPassenger(100+i));
 UInt32 bailers[32]={};assert(SnapshotCompanionRide(bailers,32)==3);
 for(unsigned i=0;i<3;i++)assert(bailers[i]==100+i);
 s_playerSession.cfg.boat=1;assert(SnapshotCompanionRide(bailers,32)==3);s_playerSession.cfg.boat=0;
 assert(SnapshotCompanionRide(nullptr,32)==0&&SnapshotCompanionRide(bailers,0)==0);
 assert(SnapshotCompanionRide(bailers,2)==2&&bailers[2]==102);
 assert(humanBase.baseData.flags&TESActorBaseData::kFlags_NoKnockdowns);
 LateUpdateCompanionRide();assert(actors[0].position.x!=actors[1].position.x&&actors[0].position.y!=actors[2].position.y);
 publish();UpdateCompanionRide(.25f);for(auto& s:rideSeats)assert(s.clone.time==.25f);
 puts("PASS three independent seats, all owner filters, separated capsules, snapshot survives teammate-list mutation");
 ReleaseCompanionRideForSave();for(int i=0;i<3;i++){restored(i);assert(s_passengers[i].suspended&&!IsCompanionPassenger(100+i));}
 assert(cloneReleases==3&&!humanBase.baseData.flags);ReleaseCompanionRideForSave();assert(cloneReleases==3);
 UpdateCompanionRide(.1f);for(int i=0;i<3;i++)assert(!s_passengers[i].suspended&&IsCompanionPassenger(100+i)&&actors[i].cc.gravityMult==0);
 assert(Boarding::entries==3&&Boarding::exits==0);
 publish();actors[1].isTeammate=false;UpdateCompanionRide(.1f);restored(1);assert(!s_passengers[1].active&&s_passengers[0].active&&s_passengers[2].active);
 assert(humanBase.baseData.flags&TESActorBaseData::kFlags_NoKnockdowns);
 EndCompanionRide(true);for(int i=0;i<6;i++)restored(i);assert(!humanBase.baseData.flags&&!HasCompanionPassenger()&&parkMoves==0);
 assert(Boarding::entries==3&&Boarding::exits==2);
 auto released=cloneReleases;EndCompanionRide(true);assert(released==cloneReleases);
 assert(SnapshotCompanionRide(bailers,32)==0);
 puts("PASS save/resume, dismissal, last-owner base restoration, overflow release and idempotent teardown");
 reset();c=car();humanBase.baseData.flags=TESActorBaseData::kFlags_NoKnockdowns;actors[0].ghost=true;actors[0].process.wants=true;
 BeginCompanionRide(&vehicle,c);publish();actors[1].dead=true;actors[1].lifeState=2;forms.erase(102);UpdateCompanionRide(.1f);
 assert(actors[1].lifeState==2&&!s_passengers[1].active&&!s_passengers[2].active&&s_passengers[0].active);
 EndCompanionRide(false);assert(humanBase.baseData.flags&TESActorBaseData::kFlags_NoKnockdowns);assert(actors[0].ghost&&actors[0].process.wants);
 puts("PASS death does not resurrect, missing actors release clones, inherited ghost/no-knockdown and weapon intent survive");
 reset();c={};c.floatingPassengerSkeletons[0]=0;c.numCompanions=2;c.passengerSeats[0].idleLow=0xC12;strcpy(c.passengerSeats[0].skeleton,"creatures\\dog\\skeleton.nif");c.passengerSeats[0].sideOffset=-28;
 c.passengerSeats[1].idleLow=0xC13;c.passengerSeats[1].fwdOffset=-60;c.passengerSeats[1].sideOffset=28;c.passengerSeats[1].positionSet=true;
 actors[0].actorType=0;actors[0].baseForm=&robotBase;actors[1].actorType=0;actors[1].baseForm=&dogBase;
 BeginCompanionRide(&vehicle,c);assert(s_passengers[0].refID==101&&s_passengers[1].refID==102&&!IsCompanionPassenger(100));
 assert(s_passengers[0].idleFormID==dogIdle.refID&&s_passengers[1].idleFormID==humanIdle.refID);EndCompanionRide(true);
 actors[1].isTeammate=false;BeginCompanionRide(&vehicle,c);assert(!s_passengers[0].active&&s_passengers[1].active&&HasCompanionPassenger());EndCompanionRide(true);
 puts("PASS dog skeleton eligibility, separate poses, robot exclusion and human riding with an empty dog slot");
@FLOATING@

 reset();c=car();auto& dogSeat=c.passengerCreatureSeats[2];dogSeat=c.passengerSeats[2];
 strcpy(dogSeat.skeleton,"Creatures\\Dog\\Skeleton.nif");dogSeat.idleLow=0xC12;dogSeat.fwdOffset=-65;dogSeat.sideOffset=-62;dogSeat.zOffset=31;dogSeat.yawOffset=-55;
 actors[0].actorType=0;actors[0].baseForm=&dogBase;player.teammates.refs.resize(3);
 BeginCompanionRide(&vehicle,c);
 assert(s_passengers[0].refID==101&&s_passengers[1].refID==102&&s_passengers[2].refID==100);
 assert(s_passengers[2].idleFormID==dogIdle.refID&&s_passengers[0].idleFormID==chair.refID);
 assert(std::fabs(s_passengers[2].seatLocal.x+65)<.001f&&std::fabs(s_passengers[2].seatLocal.y+24)<.001f&&std::fabs(s_passengers[2].seatLocal.z-41)<.001f&&s_passengers[2].seatYawOffset==-55);
 assert(IsCompanionPassenger(100));
 ReleaseCompanionRideForSave();UpdateCompanionRide(.1f);assert(s_passengers[2].idleFormID==dogIdle.refID&&s_passengers[2].seatLocal.z==41);EndCompanionRide(true);
 for(int i=0;i<3;i++)restored(i);
 player.teammates.refs.push_back(&actors[3]);BeginCompanionRide(&vehicle,c);
 assert(s_passengers[2].refID==103&&s_passengers[2].idleFormID==chair.refID&&!IsCompanionPassenger(100));
 assert(std::fabs(s_passengers[2].seatLocal.x+73.4f)<.001f&&s_passengers[2].seatLocal.y==-38&&s_passengers[2].seatLocal.z==10);EndCompanionRide(true);
 player.teammates.refs.resize(3);actors[0].baseForm=&robotBase;c.floatingPassengerSkeletons[0]=0;BeginCompanionRide(&vehicle,c);assert(!s_passengers[2].active);EndCompanionRide(true);
 actors[0].baseForm=&dogBase;forms.erase(dogIdle.refID);BeginCompanionRide(&vehicle,c);assert(s_passengers[0].active&&s_passengers[1].active&&!s_passengers[2].active);EndCompanionRide(true);
 forms[dogIdle.refID]=&dogIdle;dogSeat.positionSet=false;BeginCompanionRide(&vehicle,c);assert(!s_passengers[2].active);EndCompanionRide(true);
 puts("PASS two humans plus Rex, creature placement and save/resume, human priority, robot rejection and incomplete fallback");
 reset();c=car();c.passengerSeats[1]={};c.passengerSeats[2]=c.passengerSeats[0];c.passengerSeats[2].positionSet=true;BeginCompanionRide(&vehicle,c);
 assert(s_passengers[0].active&&!s_passengers[1].active&&!s_passengers[2].active);EndCompanionRide(true);
 reset();c={};BeginCompanionRide(&vehicle,c);assert(!HasCompanionPassenger());for(int i=0;i<6;i++)assert(actors[i].lifeState==Actor::kLifeState_Alive);EndCompanionRide(true);assert(parkMoves==0);
 reset();c=car();actors[0].lifeState=Actor::kLifeState_Restrained;BeginCompanionRide(&vehicle,c);assert(!IsCompanionPassenger(100));EndCompanionRide(false);assert(actors[0].lifeState==Actor::kLifeState_Restrained);
 puts("PASS unauthored/duplicate seats, zero-seat overflow and pre-existing restraint");
 reset();c=car();BeginCompanionRide(&vehicle,c,false);
 assert(Boarding::entries==0&&Boarding::exits==0);
 ReleaseCompanionRideForSave();UpdateCompanionRide(.1f);
 assert(Boarding::entries==0&&Boarding::exits==0);
 EndCompanionRide(true);assert(Boarding::entries==0&&Boarding::exits==3);
 EndCompanionRide(true);assert(Boarding::exits==3);
 puts("PASS occupied seats notify without a visual clone, save restoration is silent and normal exits notify once");
 reset();c=car();BeginCompanionRide(&vehicle,c);BeginCompanionDismount();
 assert(Boarding::entries==3&&Boarding::exits==3);
 BeginCompanionDismount();assert(Boarding::exits==3);
 EndCompanionRide(true);assert(Boarding::exits==3);
 puts("PASS animated dismount queues occupants early and final teardown cannot add another bounce");
 reset();c=car();s_playerSession.cfg.openCab=1;BeginCompanionRide(&vehicle,c);
 for(int i=0;i<3;i++)assert(actors[i].ghost);
 UpdateCompanionRide(.1f);for(int i=0;i<3;i++)assert(actors[i].ghost);
 UInt32 seated[3]={};assert(SeatedCompanions(seated,3)==3&&seated[0]==100&&seated[2]==102);
 ReleaseCompanionRideForSave();assert(SeatedCompanions(seated,3)==0);for(int i=0;i<3;i++)assert(!actors[i].ghost);
 UpdateCompanionRide(.1f);for(int i=0;i<3;i++)assert(actors[i].ghost);
 EndCompanionRide(true);for(int i=0;i<6;i++)restored(i);s_playerSession.cfg.openCab=0;
 puts("PASS open-cab companions are protected like closed-cab ones and released on save and exit");
 reset();c=car();s_playerSession.cfg=c;player.teammates.refs.resize(3);actors[1].position.x=5000;actors[2].position.x=5000;
 BeginCompanionRide(&vehicle,c);assert(s_passengers[0].refID==100&&!s_passengers[1].active&&!s_passengers[2].active);
 actors[1].position.x=300;s_playerSession.planarMotion.fvWX=5;UpdateCompanionRide(1.1f);assert(!IsCompanionPassenger(101));
 s_playerSession.planarMotion.fvWX=0;s_playerSession.mountPhase=1;UpdateCompanionRide(1.1f);assert(!IsCompanionPassenger(101));
 s_playerSession.mountPhase=0;UpdateCompanionRide(1.1f);assert(s_passengers[1].refID==101&&IsCompanionPassenger(101)&&actors[1].ghost&&!s_passengers[2].active);
 actors[2].position.x=300;UpdateCompanionRide(.1f);assert(!s_passengers[2].active);UpdateCompanionRide(1.1f);assert(s_passengers[2].refID==102);
 actors[0].isTeammate=false;UpdateCompanionRide(1.1f);assert(!s_passengers[0].active);
 actors[0].isTeammate=true;actors[0].position.x=0;UpdateCompanionRide(1.1f);assert(s_passengers[0].refID==100);
 EndCompanionRide(true);for(int i=0;i<3;i++)restored(i);
 reset();c=car();c.numCompanions=1;s_playerSession.cfg=c;BeginCompanionRide(&vehicle,c);for(int i=1;i<6;i++)assert(actors[i].lifeState==Actor::kLifeState_Alive);
 actors[0].isTeammate=false;UpdateCompanionRide(1.1f);assert(s_passengers[0].refID==101&&!IsCompanionPassenger(100));
 EndCompanionRide(true);for(int i=0;i<6;i++)restored(i);
 puts("PASS seatless teammates stay free to follow, late arrivals board a standing ride into free seats, never a moving or transitioning one");
 reset();c={};c.numCompanions=1;c.passengerSeats[0].pedals=true;c.passengerSeats[0].fwdOffset=-54.5f;c.passengerSeats[0].positionSet=true;
 actors[0].actorType=0;actors[0].baseForm=&robotBase;actors[1].actorType=0;actors[1].baseForm=&dogBase;player.teammates.refs.resize(3);
 BeginCompanionRide(&vehicle,c);assert(s_passengers[0].refID==102&&s_passengers[0].pedals);EndCompanionRide(true);
 RiderFitness::armour=true;BeginCompanionRide(&vehicle,c);assert(!s_passengers[0].active);EndCompanionRide(true);RiderFitness::armour=false;
 puts("PASS a pedalling seat takes only a humanoid fit to ride, never a floating robot, a dog or power armour");
}
'''

floating_tests = r'''
 //a listed hovering creature takes a person's seat without a seated idle and clones its own hover
 reset();c=car();c.floatingPassengerZOffset=12;actors[0].actorType=0;actors[0].baseForm=&robotBase;player.teammates.refs.resize(1);
 BeginCompanionRide(&vehicle,c);
 assert(s_passengers[0].refID==100&&s_passengers[0].floating&&IsCompanionPassenger(100)&&s_passengers[0].seatLocal.z==22);
 assert(actors[0].lifeState==Actor::kLifeState_Restrained&&actors[0].cc.gravityMult==0&&actors[0].hidden&&actors[0].ghost);
 UpdateCompanionRide(.1f);UpdateCompanionRide(.3f);assert(plays==0&&s_passengers[0].idleActive);
 cloneSequence=nullptr;ApplyCompanionPassengerVisual();assert(!s_passengers[0].clone.seatRoot&&!cloneSequence);
 NiControllerSequence walk,hover;walk.sequenceName="Forward";hover.sequenceName="Idle";hover.state=0;
 actors[0].process.anim.animSequence[AnimData::kSequence_Movement]=&walk;actors[0].process.anim.animSequence[AnimData::kSequence_Idle]=&hover;
 ++frame;ApplyCompanionPassengerVisual();assert(cloneSequence&&!strcmp(cloneSequence,"Forward"));
 s_passengers[0].clone.seatRoot=nullptr;hover.state=NiControllerSequence::kState_Animating;
 ++frame;ApplyCompanionPassengerVisual();assert(!s_passengers[0].clone.seatRoot);UpdateCompanionRide(.1f);ApplyCompanionPassengerVisual();assert(!strcmp(cloneSequence,"Idle")&&s_passengers[0].clone.seatRoot);
 assert(plays==0&&stops==0);EndCompanionRide(true);restored(0);
 //humans still come first, and only a floater sits where the person's idle is missing
 reset();c=car();actors[1].actorType=0;actors[1].baseForm=&robotBase;player.teammates.refs.resize(3);BeginCompanionRide(&vehicle,c);
 assert(s_passengers[0].refID==100&&s_passengers[1].refID==101&&s_passengers[1].floating&&!s_passengers[0].floating);EndCompanionRide(true);
 forms.erase(chair.refID);BeginCompanionRide(&vehicle,c);
 assert(s_passengers[0].refID==101&&s_passengers[0].floating&&!s_passengers[1].active&&!s_passengers[2].active);EndCompanionRide(true);
 //an unlisted robot or a dog never floats, a floater never takes a creature pose
 reset();c=car();actors[0].actorType=0;actors[0].baseForm=&dogBase;player.teammates.refs.resize(1);BeginCompanionRide(&vehicle,c);
 assert(!s_passengers[0].active);EndCompanionRide(true);
 actors[0].baseForm=&robotBase;strcpy(c.floatingPassengerSkeletons,"Creatures\\Dog\\Skeleton.nif");BeginCompanionRide(&vehicle,c);
 assert(!s_passengers[0].active);EndCompanionRide(true);
 strcpy(c.floatingPassengerSkeletons,"creatures/dog/skeleton.nif, creatures/eyebot/skeleton.nif");BeginCompanionRide(&vehicle,c);
 assert(s_passengers[0].floating);EndCompanionRide(true);
 c=car();c.numCompanions=1;strcpy(c.passengerSeats[0].skeleton,"Creatures\\Eyebot\\Skeleton.nif");c.passengerSeats[0].idleLow=0xC12;
 BeginCompanionRide(&vehicle,c);assert(s_passengers[0].active&&!s_passengers[0].floating&&s_passengers[0].idleFormID==dogIdle.refID);EndCompanionRide(true);
 puts("PASS floating robot: any person's seat, no idle request, own hover cloned, restrained and parked, human priority, list and creature seats");
'''
tests = tests.replace('@FLOATING@', floating_tests if floating else '')

profiles = configparser.ConfigParser(interpolation=None, inline_comment_prefixes=(';',))
profiles.optionxform = str
profiles.read(root / 'config/NewVegasDrivables.ini')
fleet = json.loads((root / 'tools/fleet_passenger_seats.json').read_text())
fleet_tests = []
for section, authored in fleet.items():
    fleet_tests.append('reset();c={};driverSeat={' + ','.join(str(v) + 'f' if '.' in str(v) else str(v) for v in authored['driver']) + '};')
    for key, value in profiles[section].items():
        if 'Passenger' in key or key in ('iNumCompanions', 'iAiDriverIdle'):
            fleet_tests.append(f'assert(ApplyKey(c,{json.dumps(key)},{json.dumps(value)},true));')
    fleet_tests.append('actors[0].actorType=0;actors[0].baseForm=&dogBase;player.teammates.refs.resize(3);BeginCompanionRide(&vehicle,c);')
    for slot, point in enumerate(authored['humans'][:2] + [authored['dog']]):
        fleet_tests.append(f'assert(s_passengers[{slot}].refID=={[101,102,100][slot]});')
        for axis, value in zip('xyz', point):
            fleet_tests.append(f'assert(std::fabs(s_passengers[{slot}].seatLocal.{axis}-({value}))<.001f);')
    fleet_tests.append('assert(s_passengers[2].idleFormID==dogIdle.refID);EndCompanionRide(true);')
    fleet_tests.append('player.teammates.refs.push_back(&actors[3]);BeginCompanionRide(&vehicle,c);assert(s_passengers[2].refID==103&&!IsCompanionPassenger(100));')
    for slot, idle in enumerate(authored['human_idles']):
        value = 0x3BCB if idle == 'chair' else 0x01000000 | int(idle, 16)
        fleet_tests.append(f'assert(s_passengers[{slot}].idleFormID=={value});')
    for axis, value in zip('xyz', authored['humans'][2]):
        fleet_tests.append(f'assert(std::fabs(s_passengers[2].seatLocal.{axis}-({value}))<.001f);')
    fleet_tests.append(f'EndCompanionRide(true);puts("PASS shipped {authored["name"]} profile: two humans plus Rex, three-human priority, distinct poses and authored coordinates");')
tests = tests.rstrip()[:-1] + '\n' + '\n'.join(fleet_tests) + '\n}\n'

boat_tests = ['reset();c={};driverSeat={-102,40,80};']
for key, value in profiles['Vehicle35'].items():
    if 'Passenger' in key or key in ('iNumCompanions', 'bBoat', 'bHasRadio'):
        boat_tests.append(f'assert(ApplyKey(c,{json.dumps(key)},{json.dumps(value)},true));')
boat_tests.append(r'''
assert(c.boat&&c.hasRadio&&c.numCompanions==3);s_playerSession.cfg=c;
actors[0].actorType=0;actors[0].baseForm=&dogBase;
actors[3].position={123,456,789};
BeginCompanionRide(&vehicle,c);
assert(s_passengers[0].refID==101&&s_passengers[1].refID==102&&s_passengers[2].refID==100);
assert(s_passengers[0].idleFormID==seatIdle.refID&&s_passengers[1].idleFormID==seatIdle.refID&&s_passengers[2].idleFormID==dogIdle.refID);
for(int i=3;i<6;i++)assert(actors[i].lifeState==Actor::kLifeState_Alive);
deckLoaded=true;s_playerSession.heading=1.2f;
for(unsigned i=0;i<3;i++)deckExits[i].m_transformWorld.translate={70000.0f+i*60,-90000.0f+i*20,-2200.0f+i*30};
ReleaseCompanionRideForSave();
for(unsigned slot=0;slot<3;slot++){
 Actor& actor=actors[slot==2?0:slot+1];auto p=deckExits[slot].m_transformWorld.translate;
 assert(actor.position.x==p.x&&actor.position.y==p.y&&actor.position.z==p.z);
 assert(actor.cc.velocity.z==0&&actor.cc.fallTimeElapsed==0);restored(slot==2?0:slot+1);
}
assert(deckLookups==3&&parkMoves==0&&actors[3].position.x==123&&actors[3].position.z==789);
UpdateCompanionRide(.1f);EndCompanionRide(true);assert(deckLookups==6&&parkMoves==0);
for(unsigned i=0;i<6;i++)restored(i);
PassengerState state;state.slot=0;state.seatLocal={-180,65,127.7f};
vehicle.position={1000,2000,-2368};s_playerSession.heading=0;deckSockets=false;
MovePassengerOut(state,&actors[0],&vehicle,&s_playerSession);
assert(actors[0].position.x==935&&actors[0].position.y==1820&&std::fabs(actors[0].position.z-(-2237.3f))<.001f);
unsigned before=deckLookups;deckLoaded=false;MovePassengerOut(state,&actors[0],&vehicle,&s_playerSession);assert(deckLookups==before);
deckLoaded=true;state.slot=kPassengerCapacity;MovePassengerOut(state,&actors[0],&vehicle,&s_playerSession);assert(deckLookups==before);
//a car: seat +y is the ride's left (the driver's door side of a left-hand drive), each seat steps out on its own side
s_playerSession.cfg.boat=false;state.exitOffset=130;state.seatLocal={-10,29,20};
MovePassengerOut(state,&actors[0],&vehicle,&s_playerSession);
assert(std::fabs(actors[0].position.x-830)<.01f&&std::fabs(actors[0].position.y-1990)<.01f);
state.seatLocal.y=-29;MovePassengerOut(state,&actors[0],&vehicle,&s_playerSession);
assert(std::fabs(actors[0].position.x-1170)<.01f&&std::fabs(actors[0].position.y-1990)<.01f);
s_playerSession.heading=1.5707963268f;state.seatLocal.y=29;MovePassengerOut(state,&actors[0],&vehicle,&s_playerSession);
assert(std::fabs(actors[0].position.x-990)<.01f&&std::fabs(actors[0].position.y-2170)<.01f);
s_playerSession.heading=0;s_playerSession.cfg.boat=true;
puts("PASS shipped boat: two standing humans and dog, radio enabled, native deck sockets at arbitrary world positions, save/resume, velocity reset, overflow stays ashore and missing-socket fallback");
''')
tests = tests.rstrip()[:-1] + '\n' + '\n'.join(boat_tests) + '\n}\n'

table_tests = r'''
 //seats are keyed by vehicle: a crew on another ride is independent of the player's companions
 reset();c=car();BeginCompanionRide(&vehicle,c);
 TESObjectREFR second=vehicle;second.refID=11;forms[11]=&second;second.position={500,-300,20};
 Session crew=s_playerSession;crew.vehRefID=11;crew.heading=1.5f;
 assert(OpenVehicle(11,&crew,false)&&IsOpen(11)&&!OpenVehicle(0,&crew,false)&&!OpenVehicle(12,nullptr,false)&&!IsOpen(12));
 //a door seat: its door node stands shut until the seat is taken, hidden while it is, and shuts behind a released ride
 PassengerSeatConfig doorSeat=c.passengerSeats[2];strcpy(doorSeat.doorNode,"TestDoor");
 assert(Seat(11,0,103,kNpc,c,c.passengerSeats[0],driverSeat,chair.refID)&&Seat(11,2,104,kNpc,c,doorSeat,driverSeat,chair.refID));
 assert(!testDoor.m_flags);
 assert(!Seat(11,kPassengerCapacity,105,kNpc,c,c.passengerSeats[0],driverSeat,chair.refID)&&!Seat(12,0,105,kNpc,c,c.passengerSeats[0],driverSeat,chair.refID));
 assert(Count(10)==3&&Count(11)==2&&!Count(12)&&At(11,1)==103&&!At(11,2)&&At(11,3)==104&&At(10,1)==100&&!At(11,0)&&!At(11,4));
 assert(OccupantVehicle(103)==11&&OccupantVehicle(100)==10&&!OccupantVehicle(105)&&!OccupantVehicle(0));
 assert(IsSeatedOccupant(103)&&IsSeatedOccupant(104)&&!IsSeatedCompanion(103)&&IsSeatedCompanion(100)&&!IsSeatedOccupant(105));
 assert(!IsCompanionPassenger(103)&&IsCompanionPassenger(100)&&SuppressCompanionRootMotion(103)&&SuppressCompanionRootMotion(100));
 OccupantInfo info;assert(Inspect(11,0,info)&&info.actorID==103&&info.kind==kNpc&&!Inspect(11,1,info)&&!Inspect(12,0,info));
 UInt32 snapshot[32]={};assert(SnapshotCompanionRide(snapshot,32)==3&&SeatedCompanions(snapshot,32)==3&&snapshot[0]==100);
 LateUpdate();
 assert(testDoor.m_flags&NiAVObject::kNiFlag_Hidden);
 NiVector3 crewCapsule=PassengerCapsulePosition(s_passengers[3],&second,1.5f),playerHeading=PassengerCapsulePosition(s_passengers[3],&second,0);
 assert(actors[3].position.x==crewCapsule.x&&actors[3].position.y==crewCapsule.y&&actors[3].position.x!=playerHeading.x);
 actors[3].isTeammate=false;UpdateVehicle(11,.1f);assert(At(11,1)==103&&Count(10)==3);actors[3].isTeammate=true;
 assert(ReleaseVehicle(11,false)&&!IsOpen(11)&&!Count(11)&&!IsSeatedOccupant(103)&&Count(10)==3&&IsSeatedOccupant(100));
 assert(!testDoor.m_flags);
 restored(3);restored(4);assert(humanBase.baseData.flags&TESActorBaseData::kFlags_NoKnockdowns);
 assert(OpenVehicle(11,&crew,false)&&Seat(11,0,103,kNpc,c,c.passengerSeats[0],driverSeat,chair.refID));
 crew.driving=false;UpdateVehicle(11,.1f);assert(!IsOpen(11)&&IsOpen(10)&&Count(10)==3);restored(3);crew.driving=true;
 assert(OpenVehicle(11,&crew,false)&&Seat(11,0,103,kNpc,c,c.passengerSeats[0],driverSeat,chair.refID));
 BeginCompanionRide(&vehicle,c);assert(IsOpen(11)&&At(11,1)==103&&IsSeatedOccupant(103)&&Count(10)==3);
 EndCompanionRide(true);assert(!IsOpen(10)&&IsOpen(11)&&At(11,1)==103&&IsSeatedOccupant(103));for(int i=0;i<3;i++)restored(i);
 assert(humanBase.baseData.flags&TESActorBaseData::kFlags_NoKnockdowns);
 BeginCompanionRide(&vehicle,c);assert(IsOpen(11)&&At(11,1)==103&&Count(10)==3&&s_passengers[0].refID==100);
 ReleaseCompanionRideForSave();assert(Suspended(10)&&Suspended(11)&&!IsSeatedOccupant(103)&&!IsSeatedOccupant(100));restored(3);
 UpdateVehicle(11,.1f);assert(!Suspended(11)&&IsSeatedOccupant(103)&&Suspended(10)&&!IsSeatedOccupant(100));
 UpdateCompanionRide(.1f);assert(!Suspended(10)&&IsSeatedOccupant(100));
 OnWorldReset();assert(!IsOpen(10)&&!IsOpen(11)&&!IsSeatedOccupant(103)&&!IsSeatedOccupant(100));
 for(int i=0;i<4;i++)restored(i);assert(!humanBase.baseData.flags);
 for(UInt32 i=0;i<kSeatVehicleCapacity;i++)assert(OpenVehicle(200+i,&crew,false));
 assert(!OpenVehicle(300,&crew,false)&&OpenVehicle(200,&crew,false));
 for(UInt32 i=0;i<kSeatVehicleCapacity;i++)assert(ReleaseVehicle(200+i,false)&&!IsOpen(200+i));
 assert(OpenVehicle(300,&crew,false)&&ReleaseVehicle(300,false)&&ReleaseVehicle(301,false));
 puts("PASS seat table: seats keyed by vehicle, a second crew independent of the player's companions on its own session, either release leaves the other, save and world reset cover every vehicle, capacity bounds and queries");
'''
if 'bool OpenVehicle(' in occupancy:
    tests = tests.rstrip()[:-1] + '\n' + table_tests + '\n}\n'

body_tests = r'''
 {
 //a humanoid companion sits as its own body wherever a body can sit, the copy only where none can
 reset();c=car();s_playerSession.cfg=c;HorseFalls::knockReady=true;SeatedBody::bodyEnds=0;occupantBodies=0;
 BeginCompanionRide(&vehicle,c);
 for(int i=0;i<3;i++)assert(s_passengers[i].view==kOccupantView_Body&&IsSeatedBody(100+i)&&IsCompanionPassenger(100+i)
  &&s_bodies[i].guard.actor==&actors[i]&&!actors[i].ghost&&!actors[i].hidden&&actors[i].lifeState==Actor::kLifeState_Alive);
 assert(Boarding::entries==3&&!(humanBase.baseData.flags&TESActorBaseData::kFlags_NoKnockdowns));
 UInt32 seated[3]={};assert(SeatedCompanions(seated,3)==3&&HasCompanionPassenger());
 UpdateCompanionRide(.1f);assert(SeatedBody::bodyUpdates>=3);
 //a seat clip that cannot hold the root leaves the copy, never an empty seat
 s_bodies[0].refused=true;UpdateCompanionRide(.1f);
 assert(s_passengers[0].active&&s_passengers[0].view==kOccupantView_Clone&&!IsSeatedBody(100)&&IsCompanionPassenger(100)
  &&actors[0].ghost&&actors[0].hidden&&actors[0].lifeState==Actor::kLifeState_Restrained&&actors[0].cc.gravityMult==0&&SeatedBody::bodyEnds==1);
 //a hit is read from the body's health
 actors[1].avOwner.value=60;UpdateCompanionRide(.1f);assert(s_passengers[1].lastHealth==60&&s_passengers[1].healthValid);
 //put down and held in its seat, it is no crew and steps out when it comes round
 SeatedCorpse::stepResult=SeatFirePolicy::Corpse::Hold;actors[1].lifeState=6;UpdateCompanionRide(.1f);
 OccupantInfo info;assert(s_passengers[1].active&&s_passengers[1].corpse&&Inspect(10,1,info)&&info.dead&&IsSeatedOccupant(101));
 assert(SeatedBody::bodyDisarms==1);
 unsigned exits=Boarding::exits;actors[1].lifeState=Actor::kLifeState_Alive;UpdateCompanionRide(.1f);
 assert(!s_passengers[1].active&&!IsSeatedOccupant(101)&&Boarding::exits==exits+1&&occupantBodies==0&&SeatedCorpse::released>0);
 //put down where no hold takes, left beside the ride the way a dead body is
 SeatedCorpse::stepResult=SeatFirePolicy::Corpse::Leave;actors[2].lifeState=Actor::kLifeState_Unconscious;UpdateCompanionRide(.1f);
 assert(!s_passengers[2].active&&!IsSeatedOccupant(102)&&occupantBodies==1);
 //a companion that came round boards again once the ride stands, one still down never does
 UpdateCompanionRide(1.1f);assert(s_passengers[1].active&&s_passengers[1].refID==101&&IsSeatedBody(101));
 UpdateCompanionRide(1.1f);assert(s_passengers[2].refID!=102&&!IsSeatedOccupant(102));
 //a save leaves a body beside the ride and seats it again after
 ReleaseCompanionRideForSave();assert(s_passengers[1].suspended&&!IsSeatedOccupant(101));
 UpdateCompanionRide(.1f);assert(!s_passengers[1].suspended&&IsSeatedBody(101));
 //dismissed in its seat, it steps out
 actors[1].isTeammate=false;exits=Boarding::exits;UpdateCompanionRide(.1f);assert(!s_passengers[1].active&&Boarding::exits==exits+1);
 actors[1].isTeammate=true;
 EndCompanionRide(true);assert(!HasCompanionPassenger()&&!IsSeatedOccupant(100));
 //no knockdown refusal, a creature seat or an enclosed seat keeps the copy
 reset();c=car();HorseFalls::knockReady=false;BeginCompanionRide(&vehicle,c);for(int i=0;i<3;i++)assert(s_passengers[i].view==kOccupantView_Clone);
 EndCompanionRide(true);
 reset();HorseFalls::knockReady=true;Config shut;shut.numCompanions=1;shut.passengerSeats[0].enclosed=true;player.teammates.refs.resize(1);
 BeginCompanionRide(&vehicle,shut);assert(s_passengers[0].active&&s_passengers[0].view==kOccupantView_Clone);EndCompanionRide(true);
 HorseFalls::knockReady=false;SeatedCorpse::stepResult=SeatFirePolicy::Corpse::Leave;
 puts("PASS companions sit as bodies where a body can sit, a refused clip falls back to the copy, down holds and comes round, save, dismissal and exits");
 }
'''
tests = tests.rstrip()[:-1] + '\n' + body_tests + '\n}\n'

if args.lifetime or 'struct PassengerContinuation' in source:
    lifetime = r'''
 unsigned checks=0,failures=0;
 auto check=[&](bool okay,const char* name){++checks;if(!okay){++failures;std::printf("FAIL %s\n",name);}};
 {
  reset();Config cfg=car();cfg.numCompanions=1;HorseFalls::knockReady=true;
  BeginCompanionRide(&vehicle,cfg);auto& state=s_passengers[0];s_bodies[0].refused=true;
  UpdatePassenger(state,.05f);
  check(state.active&&state.view==kOccupantView_Clone&&actors[0].ghost,"refused body switches to copy");
  actors[0].process.anim.live=false;
  for(int i=0;i<100;++i)UpdatePassenger(state,.05f);
  check(state.active&&!state.idleWait&&!state.idleRequests&&!plays,"unstreamed clone stays aboard without using its deadline");
  actors[0].process.anim.live=true;
  UpdatePassenger(state,.05f);
  check(plays==1&&state.idleRequests==1,"live clone starts acquisition");
  IdleQueue::withdrawals=0;
  for(int i=0;i<200;++i)UpdatePassenger(state,.05f);
  check(state.active&&state.visualBuildFailed&&actors[0].hidden&&actors[0].ghost&&!Boarding::exits
   &&plays==4&&IdleQueue::withdrawals==1,"copy timeout stays protected and stops retries");
  AnimData replacement;actors[0].process.replacement=&replacement;
  UpdatePassenger(state,.05f);
  check(state.active&&!state.visualBuildFailed&&state.idleRequests==1&&plays==5,"new tree can acquire a fresh copy");
  EndCompanionRide(true);actors[0].process.replacement=nullptr;restored(0);HorseFalls::knockReady=false;
 }
 {
  reset();Config cfg=car();cfg.numCompanions=1;BeginCompanionRide(&vehicle,cfg,false);
  auto& state=s_passengers[0];deckLoaded=true;stopPlaying=true;failBuild=true;
  BSAnimGroupSequence sequence;AnimIdle idle;idle.idleForm=&chair;idle.agSequence=&sequence;
  actors[0].process.anim.idleAnim=&idle;
  for(int i=0;i<3;++i){++frame;UpdatePassenger(state,.05f);ApplyPassengerVisual(state);}
  check(state.visualBuildFailed&&!state.clone.seatRoot,"failed clone build latched");
  failBuild=false;stopPlaying=false;actors[0].process.anim.idleAnim=nullptr;
  for(int i=0;i<100;++i)UpdatePassenger(state,.05f);
  check(state.active&&actors[0].hidden&&actors[0].ghost&&!Boarding::exits&&!plays,"lost idle after failed build keeps seat");
  EndCompanionRide(true);restored(0);
 }
 {
  reset();Config cfg=car();cfg.numCompanions=1;BeginCompanionRide(&vehicle,cfg,false);
  auto& state=s_passengers[0];UpdatePassenger(state,.05f);
  IdleQueue::onWithdraw=[&]{IdleQueue::onWithdraw={};BeginCompanionRide(&vehicle,cfg,false);state.idleRequests=77;};
  UpdatePassenger(state,2.6f);
  check(state.active&&state.idleRequests==77&&!state.visualBuildFailed,"withdraw callback preserves replacement seat");
  IdleQueue::onWithdraw={};EndCompanionRide(true);
 }
 auto mark=[&]{for(auto& state:rideSeats){state.idleRequests=77;state.idleRetry=9;state.idleOwned=false;}};
 auto intact=[&]{for(auto& state:rideSeats)if(state.idleRequests!=77||state.idleRetry!=9||state.idleOwned)return false;return true;};
 TESForm ownedIdleForm;AnimIdle ownedIdle;
 auto own=[&](AnimIdle& idle){ownedIdleForm.refID=s_passengers[0].idleFormID;idle.idleForm=&ownedIdleForm;actors[0].process.anim.idleAnim=&idle;};
 for(unsigned kind=0;kind<11;++kind){
  reset();Config cfg=car();BeginCompanionRide(&vehicle,cfg,false);
  Actor replacementActor=actors[0];TESObjectREFR replacementVehicle=vehicle;
  Process replacementProcess;AnimData replacementAnimation;
  unsigned callbacks=0;
  onPlay=[&]{
   onPlay={};++callbacks;
   if(kind==0)s_playerSession.driving=false;
   if(kind==1)++s_cycleAPGeneration;
   if(kind==2){otherSession=s_playerSession;s_cur=&otherSession;}
   if(kind==3)forms[10]=&replacementVehicle;
   if(kind==4)forms.erase(100);
   if(kind==5)forms[100]=&replacementActor;
   if(kind==6)actors[0].baseProcess=&replacementProcess;
   if(kind==7)actors[0].process.replacement=&replacementAnimation;
   if(kind==8)EndCompanionRide(false);
   if(kind==9)BeginCompanionRide(&vehicle,cfg,false);
   if(kind==10)ReleaseCompanionRideForSave();
   mark();
  };
  UpdateCompanionRide(.1f);
  check(callbacks==1&&s_passengers[0].idleRequests==77&&s_passengers[0].idleRetry==9&&!s_passengers[0].idleOwned,
    "passenger play callback cannot publish old request ownership/retry into reset state");
  if(kind<4||kind>=8)check(OccupantMotion::updates==1,"invalidated passenger pass does not update subsequent seats");
  onPlay={};onStop={};stopPlaying=false;s_cur=&s_playerSession;forms[10]=&vehicle;forms[100]=&actors[0];
  actors[0].baseProcess=&actors[0].process;actors[0].process.replacement=nullptr;
 }
 for(unsigned operation=0;operation<3;++operation){
  reset();Config cfg=car();BeginCompanionRide(&vehicle,cfg,false);
  s_passengers[0].idleOwned=true;stopPlaying=true;own(ownedIdle);unsigned callbacks=0;
  onStop=[&]{onStop={};++callbacks;BeginCompanionRide(&vehicle,cfg,false);mark();};
  if(operation==0)EndCompanionRide(false);
  if(operation==1)ReleaseCompanionRideForSave();
  if(operation==2)BeginCompanionRide(&vehicle,cfg,false);
  check(callbacks==1&&stops==1,"stop callback does not issue the same owned stop recursively");
  check(IsOpen(vehicle.refID)&&!Suspended(vehicle.refID)&&intact(),
    "end/save/begin callback cannot overwrite same-ID replacement companion lifecycle");
  onStop={};stopPlaying=false;
 }
 reset();Config cfg=car();BeginCompanionRide(&vehicle,cfg,false);UpdateCompanionRide(.1f);
 check(plays==3&&s_passengers[0].idleOwned&&s_passengers[0].idleRequests==1
   &&s_passengers[0].idleRetry==.25f,"ordinary passenger update keeps three original requests");
 for(unsigned stage=0;stage<3;++stage)for(unsigned kind=0;kind<8;++kind){
  reset();Config cfg=car();BeginCompanionRide(&vehicle,cfg,false);
  deckLoaded=true;stopPlaying=true;s_passengers[0].idleOwned=true;
  s_passengers[0].idleActive=true;s_passengers[0].idleStableFrames=2;
  BSAnimGroupSequence sequence;AnimIdle idle;idle.agSequence=&sequence;
  own(idle);
  TESForm oldCell;oldCell.refID=43;cell.refID=44;
  if(stage==2){actors[0].parentCell=&oldCell;frame+=120;}
  TESObjectREFR replacementVehicle=vehicle;Process replacementProcess;AnimData replacementAnimation;
  unsigned callbacks=0;
  onStop=[&]{
   onStop={};++callbacks;
   if(kind==0)++s_cycleAPGeneration;
   if(kind==1){otherSession=s_playerSession;s_cur=&otherSession;}
   if(kind==2)forms[10]=&replacementVehicle;
   if(kind==3)EndCompanionRide(false);
   if(kind==4)BeginCompanionRide(&vehicle,cfg,false);
   if(kind==5)ReleaseCompanionRideForSave();
   if(kind==6)actors[0].baseProcess=&replacementProcess;
   if(kind==7)actors[0].process.replacement=&replacementAnimation;
   actors[0].hidden=false;s_passengers[0].rootHideOwned=false;
   teleports=hides=visualRestores=0;
  };
  if(stage==0)ApplyPassengerVisual(s_passengers[0]);
  if(stage==1)ApplyCompanionPassengerVisual();
  if(stage==2)LateUpdateCompanionRide();
  check(callbacks==1&&!actors[0].hidden&&!s_passengers[0].rootHideOwned,
    "visual/cell-transfer stop callback cannot hide the stale or replacement actor");
  if(stage&&kind<6)check(teleports==0&&visualRestores==0,
    "invalidated visual or late pass cannot visit the next passenger");
  onStop={};stopPlaying=false;s_cur=&s_playerSession;forms[10]=&vehicle;
  actors[0].baseProcess=&actors[0].process;actors[0].process.replacement=nullptr;
 }
 reset();cfg=car();BeginCompanionRide(&vehicle,cfg,false);deckLoaded=true;stopPlaying=true;
 s_passengers[0].idleOwned=true;s_passengers[0].idleActive=true;s_passengers[0].idleStableFrames=2;
 BSAnimGroupSequence sequence;AnimIdle idle;idle.agSequence=&sequence;own(idle);
 teleports=hides=visualRestores=0;ApplyCompanionPassengerVisual();
 check(stops==1&&hides==1&&visualRestores==3&&s_passengers[0].clone.seatRoot
   &&!s_passengers[0].idleOwned&&actors[0].hidden,"ordinary visual stop hides once and visits all three slots");
 reset();cfg=car();BeginCompanionRide(&vehicle,cfg,false);stopPlaying=true;s_passengers[0].idleOwned=true;own(ownedIdle);
 TESForm oldCell;oldCell.refID=43;cell.refID=44;actors[0].parentCell=&oldCell;frame+=120;
 teleports=hides=0;LateUpdateCompanionRide();
 check(stops==1&&teleports==3&&hides==2&&actors[0].parentCell==&cell,
   "ordinary late cell transfer stops once and positions all three passengers");
 std::printf("CompanionLifetime: %u checks, %u failures\n",checks,failures);
 return failures?1:0;
'''
    tests = tests.rstrip()[:-1] + '\n' + lifetime + '\n}\n'

work = root / 'build/core_to_5000/companion_lifetime/replay' / ('native' if args.native else 'host')
work.mkdir(parents=True, exist_ok=True)
path = work / 'passengers.cpp'
path.write_text(preamble + clone_types + body_types + scene + production + tests)
modes = [] if args.native else [('optimized', ['-O2']),
    ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]
for name, flags in modes:
    exe = work / name
    subprocess.run(['g++', '-std=c++17', *flags, '-include', str(root / 'tests/msvc_compat.h'),
        '-I', str(root), str(path), str(root / 'drivables/ConfigKeys.cpp'), '-o', str(exe)], check=True)
    result = subprocess.run([str(exe)])
    assert result.returncode == (1 if args.expect_baseline_failure else 0)
if args.native:
    def windows(path):
        return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
    for name, flags in [('win32', ['/O2', '/fp:precise']), ('win32_rtc', ['/Od', '/RTC1'])]:
        exe = work / (name + '.exe')
        bat = work / (name + '.bat')
        command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
            '/I' + windows(root), windows(path), windows(root / 'drivables/ConfigKeys.cpp'), '/Fe:' + windows(exe)])
        bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'
            + command + '\nexit /b %errorlevel%\n')
        subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=work, check=True)
        result = subprocess.run([str(exe)])
        assert result.returncode == (1 if args.expect_baseline_failure else 0)
print('companion passenger contracts: PASS (production lifecycle with engine effects stubbed)')
