"""Run the production journey lifecycle against observable engine-operation doubles."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/RiderJourneys.cpp").read_text()
source = "\n".join(s for s in source.splitlines() if not s.startswith("#include"))
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <vector>
#include "drivables/JourneyContent.h"
#include "drivables/JourneyLedger.h"
#include "drivables/JourneySchedule.h"
#include "drivables/JourneyPackages.h"
#include "drivables/JourneyPair.h"
#include "drivables/JourneyNavigation.h"
#include "drivables/JourneyDetour.h"
#include "drivables/EncounterRefusals.h"
#include "src/RiderOnFootTrace.h"
using UInt32=unsigned;using UInt8=unsigned char;
#include "drivables/JourneyPilot.h"
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){} NiVector3 PS()const{return *this;} };
struct NiNode {struct {NiVector3 translate;} m_transformWorld;};
enum {kFormType_TESNPC=1,kFormType_TESLevCharacter=2,kFormType_TESCreature=3,kFormType_TESLevCreature=4};
struct TESForm {unsigned refID=0,typeID=0;virtual bool IsActor(){return false;}
 virtual bool GetIsReference(){return false;} };
struct Cell;struct World:TESForm {Cell*cell=nullptr;Cell*GetCellAtPos(NiVector3){return cell;}};using TESWorldSpace=World;
struct Cell {World*worldSpace=nullptr;bool attached=true;bool IsInterior(){return false;}bool IsAttached(){return attached;}};
struct TESObjectREFR:TESForm {TESForm*baseForm=nullptr;Cell*parentCell=nullptr;Cell*persistentCell=nullptr;
 NiVector3 position,rotation;NiNode root;bool disabled=false,deleted=false,loaded=true;
 bool GetIsReference()override{return true;}virtual bool IsCharacter(){return false;}bool GetDisabled(){return disabled;}
 bool IsDeleted(){return deleted;}World*GetParentWorld(){Cell*c=parentCell?parentCell:persistentCell;return c?c->worldSpace:nullptr;}NiNode*GetRefNiNode(){root.m_transformWorld.translate=position;return loaded?&root:nullptr;} };
struct TESPackage {unsigned refID=0,type=0,packageFlags=0;bool created=false;bool IsCreated(){return created;}};
struct BaseProcess {TESPackage*package=nullptr;TESPackage*GetStablePackage(){return package;}
 TESPackage*GetCurrentPackage(){return package;}TESPackage*GetInterruptPackage(){return nullptr;}};
struct Actor:TESObjectREFR {enum{kLifeState_Alive=0};unsigned lifeState=0,sitSleepState=0;bool dead=false;
 BaseProcess process;BaseProcess*baseProcess=&process;
 bool IsActor()override{return true;}bool IsCharacter()override{return true;}bool GetDead(){return dead;}};
struct PlayerCharacter:Actor {static PlayerCharacter player;static PlayerCharacter*GetSingleton(){return &player;}};
PlayerCharacter PlayerCharacter::player;
struct Global{double data=1;};
struct GameTimeGlobals {Global days,scale;Global*daysPassed=&days,*timeScale=&scale;
 static GameTimeGlobals clock;static GameTimeGlobals*Get(){return &clock;}};
GameTimeGlobals GameTimeGlobals::clock;
std::map<unsigned,TESForm*> forms;
TESForm*LookupForm(unsigned id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
template<class...T>void Log(const char*,T...){}
unsigned epoch=1,live=0,starts=0,stops=0,moves=0,poses=0,creations=0,orderTarget=0;
bool clear=true,clearOther=false,exitOther=false,vergeOther=false,visible=false,retained=false,combat=false,ready=true;
std::vector<unsigned> leftovers,remounts,kinds,letGo;unsigned noted=0,clearing=0;
std::function<void()> onOrder,onMove,onRelocate,onGround,onEnd;
NiVector3 lastPose;
void Run(std::function<void()>&f){if(f){auto copy=f;f={};copy();}}
namespace Drivables {
namespace RiderOnFootTrace {void Update(State&,Actor*,unsigned,bool,bool,float){}}
 struct Config {bool bicycle=true,motorcycle=false,hoverBike=false,oneBody=true,livingMount=false;};
 struct DriveActions {float throttle=0,brake=0,reverse=0,steer=0,pace=0;bool analogueSteer=false;};
 enum {kRide_Journey=6,kNav_Journey=5,kState_None=0,kEnd_WorldReset=6};
 struct RideRequest {TESObjectREFR*vehicle=nullptr;Actor*driver=nullptr;unsigned navMode=0,source=0;float cruise=0;};
 namespace RiderJourneys {struct Start{unsigned trip=0,direction=0;float along=0;};void Reset();void Ended(unsigned,unsigned,unsigned);
  bool Spawn(unsigned,TESForm*,TESForm*,bool,unsigned&,const char**,EncounterRefusals::Kind*,const Start* =nullptr);}
 unsigned RideStateForVehicle(unsigned id){return id==1?live:0;}
 bool StopRideByVehicle(unsigned id,bool){++stops;live=0;RiderJourneys::Ended(id,3,2);return true;}
 namespace AiRideEnd {void ExitOther(unsigned id){if(id)exitOther=true;}}
 namespace RiderStepsAside {unsigned asked=0;float askedReach=0,askedPatience=0;NiVector3 askedAt;bool takes=true,walking=false;void Update(float){}void Reset(){}bool Ask(unsigned,const NiVector3&at,float reach,float patience){++asked;askedAt=at;askedReach=reach;askedPatience=patience;return takes;}bool Walking(unsigned){return walking;}}
 namespace RiderWhistle {unsigned calls=0,called=0;void Call(unsigned,unsigned horse){++calls;called=horse;}void Update(float){}void Reset(){}}
 namespace MineHazards {enum User:unsigned{kJourneys=1,kLanes=2};unsigned gathers=0,resets=0;void Gather(float,unsigned user){assert(user==kJourneys);++gathers;}void Release(unsigned user){assert(user==kJourneys);++resets;}void Reset(){++resets;}}
 bool StartRide(const RideRequest&r,const char**){assert(((r.vehicle->refID==1&&r.driver->refID==3)||(r.vehicle->refID==11&&r.driver->refID==13))&&r.source==kRide_Journey);++starts;live=1;return true;}
 bool AiVehicleReady(TESObjectREFR*){return ready;}bool AiDriverReady(unsigned){return ready;}
 bool bikeWrecked=false;bool VehicleWrecked(unsigned){return bikeWrecked;}float VehicleSpeed(unsigned){return 0;}
 Config profile;const Config*ProfileForForm(unsigned){return &profile;}
 namespace RideClaims {bool PlayerClaims(unsigned){return false;}}
 namespace VehicleAccess {bool IsRetained(unsigned){return retained;}}
 namespace RiderBrain {bool Fighting(Actor*){return combat;}void ForgetParked(unsigned){}void NoteUnseated(unsigned rider,unsigned){remounts.push_back(rider);}}
 namespace Traffic {bool Enabled(){return true;}bool SpawnBudget(){return true;}}
 namespace RideShares {bool RideAllowed(unsigned){return true;}}
 namespace TrafficOwnership {void Assign(TESObjectREFR*,Actor*){}void Release(unsigned,Actor*,bool){}}
 namespace TrafficNotices {unsigned notices=0;void Journey(const NiVector3&,const char*){++notices;}}
 namespace CensusKinds {constexpr int kUnrecognised=-1;const char*kind="";const char*listed="";int Of(Actor*,unsigned){return *kind?0:kUnrecognised;}int Count(){return 2;}const char*Name(int row){return row?listed:kind;}}
 namespace CensusRiders {unsigned standing=0;int standingAsked=-2;unsigned RiderFor(int kind){standingAsked=kind;return standing;}}
 namespace PlacementCensus {struct Pick{unsigned placement=0,base=0;int kind=-1;};unsigned own=0;int asked=-2;bool Draw(const NiVector3&,float reach,int kind,double roll,Pick*out){assert(reach>0&&roll>=0&&roll<1);asked=kind;if(!own)return false;out->base=own;out->kind=kind;return true;}}
 namespace TrafficLeftovers {enum Kind{kLeftover,kRetiree,kAbandoned};void Forget(unsigned){}void Add(unsigned id,Kind kind,bool,unsigned=0){leftovers.push_back(id);kinds.push_back(kind);}
  void NoteBlocking(unsigned id){noted=id;}void LetGo(unsigned id){letGo.push_back(id);}bool Clearing(unsigned id){return id&&id==clearing;}}
 namespace SpawnSafety {void Begin(bool){}bool Clear(const NiVector3&,const char**){return true;}bool ClearOfDanger(const NiVector3&,const char**){return true;}NiVector3 hostileAt;float hostileReach=0;bool Unwelcome(unsigned,const NiVector3&at,unsigned*who){if(!(std::hypot(at.x-hostileAt.x,at.y-hostileAt.y)<hostileReach)){return false;}
  if(who){*who=99;}
  return true;}
 bool InView(TESObjectREFR*){return visible;}bool PointInView(const NiVector3&){return visible;}}
 namespace OneBody {bool IsBumped(unsigned){return false;}bool EnsureHull(TESObjectREFR*){return ready;}bool ReadyForDrive(unsigned){return ready;}
 bool Relocate(TESObjectREFR*,const NiVector3&at,float){lastPose=at;++poses;Run(onRelocate);return true;}}
 namespace JourneyLedger {Entry saved[kMaxEntries];unsigned Count(){unsigned n=0;for(auto&e:saved)n+=Valid(e);return n;}
 bool Read(unsigned i,Entry&e){if(i>=kMaxEntries){e={};return false;}e=saved[i];return Valid(e);}
 bool Put(unsigned i,const Entry&e){if(i>=kMaxEntries||!Valid(e))return false;saved[i]=e;return true;}
 void Erase(unsigned i){if(i<kMaxEntries)saved[i]={};}void Clear(){for(auto&e:saved)e={};}}
 namespace JourneyContent {Trip content,second,none;unsigned trips=1;Catalogue catalogue;Settings population;const Trip&Get(){return content;}const char*Failure(){return content.valid?nullptr:"invalid test content";}void Reset(){}
 Catalogue noCatalogue;const Catalogue&Load(unsigned,unsigned quest){if(quest&&quest!=content.quest)return noCatalogue;catalogue.quest=content.quest;catalogue.world=content.world;catalogue.revision=content.revision;
  catalogue.enabled=content.enabled;catalogue.approved=content.approved;catalogue.valid=content.valid;catalogue.count=trips;return catalogue;}
 const Trip&At(unsigned i){return i==0?content:i==1&&trips>1?second:none;}const Trip&Roads(unsigned i){return At(i);}
 unsigned Edges(unsigned,unsigned*,unsigned,unsigned){return 0;}const Settings&Population(){return population;}bool Select(unsigned i){return i==0&&content.valid;}}
 namespace JourneyStops {unsigned placed=0;bool placeOk=true;
 TESObjectREFR*Marker(unsigned id){auto*f=LookupForm(id);if(!f||!f->GetIsReference())return nullptr;auto*r=static_cast<TESObjectREFR*>(f);return r->IsDeleted()||r->GetDisabled()?nullptr:r;}
 bool Place(JourneyLedger::Entry&e,const JourneyContent::Trip&t){++placed;if(!placeOk)return false;e.markers[0]=t.stops[0].activity;e.markers[1]=t.stops[1].activity;return true;}
 void Retire(JourneyLedger::Entry&e){e.markers[0]=e.markers[1]=0;}}
 unsigned markerMoves=0;void MoveToRef(TESObjectREFR*,TESObjectREFR*,float,float,float){++markerMoves;}
 unsigned turns=0;void SetAngleZ(TESObjectREFR*r,float,float,float z){++turns;r->rotation.z=z;}
 namespace JourneyPair {
 Identity Capture(unsigned id,unsigned base){auto*f=LookupForm(id);if(!f||!f->GetIsReference())return {};
 auto*r=static_cast<TESObjectREFR*>(f);return r->baseForm&&r->baseForm->refID==base?Identity{id,base,epoch,r}:Identity{};}
 Identity Rider(unsigned id){auto*f=LookupForm(id);if(!f||!f->GetIsReference())return {};
 auto*r=static_cast<TESObjectREFR*>(f);return r->IsCharacter()&&r->baseForm?Capture(id,r->baseForm->refID):Identity{};}
 TESObjectREFR*Resolve(const Identity&i){auto now=Capture(i.id,i.base);return i.world==epoch&&i.pointer==now.pointer?now.pointer:nullptr;}
 bool Move(const Identity&i,unsigned,const NiVector3&at){++moves;auto*r=Resolve(i);if(!r)return false;r->position=at;Run(onMove);return Resolve(i);}
 bool Create(JourneyLedger::Entry&,unsigned,const NiVector3&,const NiVector3&){++creations;return false;}
 }
 namespace JourneyPackages {Kind last=Kind::Hold;bool foreign=false,leased=false,ran=false;unsigned orders=0;
 Result Set(unsigned,unsigned,Kind kind,unsigned target,unsigned,Pool pool,bool run){assert(pool==Pool::Journey);ran=run;++orders;last=kind;orderTarget=target;leased=true;Run(onOrder);
 return foreign?Result::Foreign:Result::Installed;}
 void End(Pool pool){assert(pool==Pool::Journey);orderTarget=0;leased=false;Run(onEnd);}void End(unsigned,Pool pool){assert(pool==Pool::Journey);orderTarget=0;leased=false;Run(onEnd);}
 void Reset(Pool pool){assert(pool==Pool::Journey);orderTarget=0;leased=false;}bool Owns(unsigned,Pool pool){assert(pool==Pool::Journey);return leased;}
 bool ScriptOrdered(unsigned){return false;}}
 namespace JourneyNavigation {
 bool GroundedPosition(TESObjectREFR*,Actor*,const Config&,float,NiVector3&at){at.z+=17;Run(onGround);return clear;}
 bool BoardingClear(TESObjectREFR*,Actor*){return clear;}
 bool DismountClear(TESObjectREFR*,Actor*,const Config&,Refusal*,bool other){return other?clearOther:clear;}
 bool VergeOther(unsigned,const Config&){return vergeOther;}
 float RideHalfWidth(const Config& c){return c.livingMount?40.0f:35.0f;}
 float turnedFrom=0;float TurnedFrom(TESObjectREFR*,float){return turnedFrom;}
 RoadSectionFollow::Phase phase=RoadSectionFollow::Phase::Driving;unsigned blocker=0;float askedCruise=0,askedRoadPace=0;bool groundless=false;
 //the road steered by, the follower's progress it was given, how far it carries the ride on, how long it says the ride has been held
 const RoadSectionFollow::Route*steered=nullptr;float enteredAt=0,advance=0,heldFor=0,drive=0;
 RoadSectionFollow::Command Controls(const RoadSectionFollow::Route&road,RoadSectionFollow::State&s,
 TESObjectREFR*,unsigned,const Config&,float,float,float,bool,Trace*trace,float cruise,unsigned,float roadPace){askedCruise=cruise;askedRoadPace=roadPace;if(trace)trace->lanes[1].hit=blocker;if(trace&&groundless){trace->lanes[1].allowed=true;trace->lanes[1].supported=false;trace->lanes[1].groundSample=2;s.stalled=2;}s.phase=phase;
  steered=&road;enteredAt=s.progress;s.progress+=advance;if(heldFor>0)s.held=heldFor;RoadSectionFollow::Command c;c.throttle=drive;c.brake=drive>0?0:1;c.steer=drive;return c;}
 }
 //the way round: asked for when the follower says it has been held long, ridden while the double holds one, mapped onto the trip's road
 namespace JourneyDetour {
 Detour fake;unsigned asked=0,askedSlot=99,drops=0,updates=0;Want askedWant=Want::None;const RoadSectionFollow::Route*askedRoad=nullptr;float askedProgress=-1;
 //the road each judgement was made against
 const RoadSectionFollow::Route*judged=nullptr;
 bool Enabled(){return true;}
 Want Wanted(unsigned,unsigned,const Config&,const RoadSectionFollow::Route&road,const RoadSectionFollow::State&s,const JourneyNavigation::Trace&,bool held,float,float,float){judged=&road;return !held&&s.held>=9?Want::Held:Want::None;}
 void Ask(unsigned slot,Want want,TESObjectREFR*,unsigned,const Config&,const RoadSectionFollow::Route&road,float progress,const JourneyNavigation::Trace&,float){++asked;askedSlot=slot;askedWant=want;askedRoad=&road;askedProgress=progress;}
 void Update(float){++updates;}
 bool searching=false;bool Searching(unsigned,unsigned){return searching;}
 const char*Asked(unsigned,unsigned){return "";}
 Detour*Route(unsigned slot,unsigned vehicle){return slot==0&&fake.active&&fake.vehicle==vehicle?&fake:nullptr;}
 Leg Advance(unsigned,const RoadSectionFollow::State&s,const JourneyNavigation::Trace&,float,float,float&main){fake.state=s;
  main=fake.leave+(fake.join-fake.leave)*std::min(s.progress,fake.joinAt)/fake.joinAt;
  if(s.progress>=fake.joinAt||s.phase==RoadSectionFollow::Phase::Arrived){main=fake.join+std::max(0.0f,s.progress-fake.joinAt);fake.active=false;return Leg::Rejoined;}
  if(s.phase==RoadSectionFollow::Phase::Blocked){fake.active=false;return Leg::Blocked;}return Leg::Riding;}
 void Drop(unsigned slot,const char*){if(slot==0&&fake.active){++drops;fake.active=false;}}
 void Reset(){fake.active=false;}
 void Found(){fake.active=true;fake.vehicle=1;fake.leave=3000;fake.join=3600;fake.joinAt=700;fake.state={};}
 }
 //the pilot's ride of the trip's road: off until a case turns it on, then it carries the ride on and says what its frame came to
 namespace JourneyPilot {
 bool pilots=false;unsigned rode=0,forgets=0;Frame next;float advance=0,drive=0,askedCruise=0;const JourneyContent::Trip*askedTrip=nullptr;UInt8 askedDirection=9;
 bool Controls(TESObjectREFR*,const Config&,const JourneyContent::Trip&trip,UInt8 direction,float progress,float,float,float cruise,float,bool,DriveActions&out,Frame&frame){
  if(!pilots){return false;}
  ++rode;askedTrip=&trip;askedDirection=direction;askedCruise=cruise;frame=next;frame.progress=progress+advance;
  out={};out.analogueSteer=true;out.throttle=drive;out.brake=drive>0?0:1;out.steer=.25f;return true;}
 void Forget(UInt32,const char*){++forgets;}
 void Reset(){++forgets;}
 }
}
'''
checks = r'''
int main(){using namespace Drivables;using JourneyLedger::Stage;
 World world;world.refID=6;Cell cell{&world};world.cell=&cell;TESForm bikeBase,riderBase;bikeBase.refID=2;riderBase.refID=4;
 TESObjectREFR bike,parking[2],activity[2];Actor rider;bike.refID=1;rider.refID=3;
 bike.baseForm=&bikeBase;rider.baseForm=&riderBase;bike.parentCell=rider.parentCell=&cell;
 auto&player=PlayerCharacter::player;player.parentCell=&cell;player.position={1000,1000,0};
 forms={{1,&bike},{3,&rider}};
 auto&content=JourneyContent::content;content.quest=5;content.world=6;content.revision=7;
 content.valid=content.approved=content.enabled=true;
 for(unsigned d=0;d<2;++d){auto&road=content.roads[d];
  for(unsigned i=0;i<=20;++i){road.nodes.push_back({{0,float(d?6000-i*300:i*300),0},180,100,4,true});content.travelSeconds[d].push_back(i*300.0/280);}
  assert(!RoadSectionFollow::Prepare(road));parking[d].refID=10+d;activity[d].refID=20+d;
  parking[d].position={0,float(d*6000),0};activity[d].position={500,float(d*6000),0};
  forms[10+d]=&parking[d];forms[20+d]=&activity[d];content.stops[d].parking=10+d;content.stops[d].activity=20+d;content.stops[d].seconds=90;
 }
 auto seed=[&](Stage stage){RiderJourneys::Reset();epoch++;live=stage==Stage::Riding;retained=combat=false;clear=ready=true;
  visible=false;starts=stops=moves=poses=0;leftovers.clear();kinds.clear();remounts.clear();letGo.clear();noted=clearing=0;JourneyPackages::foreign=false;cell.attached=true;
  bike.parentCell=rider.parentCell=&cell;bike.persistentCell=rider.persistentCell=nullptr;player.position={1000,1000,0};bike.position={0,6000,0};rider.position=bike.position;
  JourneyLedger::Entry e;e.vehicle=1;e.vehicleBase=2;e.rider=3;e.riderBase=4;e.quest=5;e.world=6;e.revision=7;
  e.stage=stage;e.progress=6000;e.legs=3;JourneyLedger::Put(0,e);};
 auto tick=[](float dt=.3f){RiderJourneys::Update(dt);};
 JourneyLedger::Entry e;
 World strip;strip.refID=77;Cell stripCell{&strip};
 for(auto stage:{Stage::Activity,Stage::Riding}){
  seed(stage);player.parentCell=&stripCell;
  assert(JourneyLedger::Read(0,e));e.trip=e.physicalTrip=21;assert(JourneyLedger::Put(0,e));
  tick();tick();RiderJourneys::BeforeSave();
  assert(JourneyLedger::Read(0,e)&&e.stage==stage&&e.trip==21&&stops==0);
  player.parentCell=&cell;tick();
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Finished);
 }
 seed(Stage::Riding);player.parentCell=&stripCell;
 auto before=JourneyStops::placed;
 tick();assert(JourneyStops::placed==before && live);
 player.parentCell=&cell;tick();tick();
 assert(JourneyStops::placed>before && JourneyLedger::Read(0,e)&&e.stage==Stage::Riding);
 seed(Stage::Parking);live=1;clear=false;tick();assert(live==1 && stops==0);
 clear=true;tick();assert(live==0 && stops==1 && !exitOther);
 //no level ground on the side he climbed on from: he steps off on the other
 seed(Stage::Parking);live=1;clear=false;clearOther=true;tick();assert(live==0 && stops==1 && exitOther);clearOther=exitOther=false;
 //the far side is the verge and has level ground: he steps down there, away from the middle of the road, at a stop and wherever else his ride is stopped
 seed(Stage::Parking);live=1;clear=true;clearOther=true;vergeOther=true;tick();assert(live==0 && stops==1 && exitOther);exitOther=false;
 seed(Stage::Riding);tick();retained=true;tick();assert(live==0 && exitOther);retained=false;exitOther=false;
 seed(Stage::Parking);live=1;clear=true;clearOther=false;tick();assert(live==0 && stops==1 && !exitOther);clearOther=vergeOther=false;
 //neither side level: the ride rolls on a little three times, then he gets down where he is
 seed(Stage::Parking);live=1;clear=false;tick();assert(live==1 && stops==0);
 {Config plain;auto rolling=RiderJourneys::Controls(&bike,plain,0,0,.1f,false,4);assert(rolling.brake==0&&rolling.throttle>0);}
 tick(3);tick(3);assert(live==1 && stops==0);tick(3);assert(live==0 && stops==1 && !exitOther);clear=true;
 seed(Stage::WalkToActivity);forms.erase(3);tick();
 assert(leftovers.size()==1 && leftovers[0]==1);forms[3]=&rider;
 //a load rebuilds a levelled rider's base under a new id, the trip keeps its rider
 TESForm rebuilt;rebuilt.refID=40;seed(Stage::Parking);rider.baseForm=&rebuilt;tick();
 assert(JourneyLedger::Read(0,e)&&e.stage!=Stage::Finished&&e.riderBase==40&&leftovers.empty());
 assert(JourneyPackages::last==JourneyPackages::Kind::Travel && orderTarget==21);
 seed(Stage::Finished);tick();assert(leftovers.size()==2 && leftovers[1]==3);
 rider.baseForm=&riderBase;
 seed(Stage::Parking);tick();assert(!live && starts==0 && moves==0);
 assert(JourneyPackages::last==JourneyPackages::Kind::Travel && orderTarget==21);
 rider.position=activity[1].position;tick();tick();assert(JourneyPackages::last==JourneyPackages::Kind::Activity);
 UInt32 riding=0,parked=0,total=0;RiderJourneys::Census(riding,parked,total);
 assert(riding==0 && parked==1 && total==1 && RiderJourneys::AliveFor(5)==1);
 RiderJourneys::BeforeSave();tick();assert(JourneyPackages::last==JourneyPackages::Kind::Activity);
 tick(91);tick();assert(orderTarget==1 && starts==0 && moves==0);
 bike.position={0,3500,0};tick();assert(orderTarget==1 && starts==0 && moves==0);
 rider.position=bike.position;tick();tick();assert(starts==1 && live==1 && moves==0);
 assert(JourneyLedger::Read(0,e) && e.direction==1 && e.progress>2000 && e.vehicle==1 && e.rider==3);
 assert(!RiderJourneys::MayBoard(1,99,kRide_Journey) && !RiderJourneys::MayBoard(1,3,2));
 retained=true;tick();assert(!live && RiderJourneys::AliveFor(5)==0);
 assert(leftovers.size()==1 && leftovers[0]==3);
 seed(Stage::WalkToBike);bike.position={1000,3500,0};rider.position=bike.position;tick();
 assert(JourneyLedger::Read(0,e) && e.stage==Stage::Finished && starts==0);
 //the live mines are read only while a journey is under way, and forgotten when none is
 MineHazards::gathers=MineHazards::resets=0;tick();assert(!MineHazards::gathers&&MineHazards::resets);
 seed(Stage::Boarding);MineHazards::gathers=0;tick();assert(MineHazards::gathers==1);
 //a rider off at a distance is sent to its ride at a run
 seed(Stage::Boarding);rider.position={0,5600,0};JourneyPackages::ran=false;RiderWhistle::calls=0;tick();assert(starts==0 && orderTarget==1 && JourneyPackages::ran);
 //a rider sent on toward a ride out of reach asks for it to be whistled over each time, the whistle itself knows a horse from a bicycle
 assert(RiderWhistle::calls==1 && RiderWhistle::called==1);
 seed(Stage::Boarding);clear=false;tick();assert(starts==1 && live==1);
 //a horse comes to a whistle, so its rider away from his road is walked back first, neither whistling nor mounting until he is there
 profile.livingMount=true;
 seed(Stage::Boarding);rider.position={0,5600,0};RiderWhistle::calls=0;RiderStepsAside::asked=0;tick();
 assert(starts==0 && RiderStepsAside::asked==1 && RiderWhistle::calls==0 && RiderStepsAside::askedReach==4000 && RiderStepsAside::askedPatience>15);
 RiderStepsAside::walking=true;tick();assert(starts==0 && RiderStepsAside::asked==1 && RiderWhistle::calls==0);RiderStepsAside::walking=false;
 //an order he does not take up leaves him to call his horse and mount where he stands
 seed(Stage::Boarding);rider.position={0,5600,0};RiderStepsAside::takes=false;RiderWhistle::calls=0;tick();
 assert(RiderWhistle::calls==1 && orderTarget==1);RiderStepsAside::takes=true;
 //beside his road he mounts as any rider does, and a bicycle's rider is never walked to the road
 seed(Stage::Boarding);RiderStepsAside::asked=0;tick();assert(starts==1 && RiderStepsAside::asked==0);
 profile.livingMount=false;
 seed(Stage::Boarding);rider.position={0,5600,0};RiderStepsAside::asked=0;tick();assert(RiderStepsAside::asked==0 && orderTarget==1);
 //a parked bike left facing away from its road is set to face it as its rider takes it, one that faces it is ridden off as it stands
 seed(Stage::Boarding);tick();assert(starts==1 && poses==0);
 seed(Stage::Boarding);JourneyNavigation::turnedFrom=3;tick();assert(starts==1 && poses==1);JourneyNavigation::turnedFrom=0;
 //a horse left with its back to its road is stood to face it where nobody sees, watched it is ridden off as it stands and comes about itself
 {Actor mount;mount.refID=1;mount.baseForm=&bikeBase;mount.parentCell=&cell;forms[1]=&mount;
  auto stand=[&](float faces,bool seen){seed(Stage::Boarding);mount.position=rider.position=bike.position;mount.rotation={0,0,faces};visible=seen;turns=0;tick();visible=false;};
  stand(3,false);assert(starts==1 && poses==0 && turns==1 && mount.rotation.z==0);
  stand(.5f,false);assert(starts==1 && poses==0 && turns==0 && mount.rotation.z==.5f);
  stand(3,true);assert(starts==1 && poses==0 && turns==0 && mount.rotation.z==3);
  forms[1]=&bike;}
 seed(Stage::WalkToActivity);JourneyPackages::foreign=true;tick();assert(JourneyLedger::Read(0,e) && e.stage==Stage::Finished);
 seed(Stage::WalkToActivity);onOrder=[](){RiderJourneys::Reset();};tick();assert(!JourneyLedger::Read(0,e)&&starts==0);
 seed(Stage::Activity);player.position={1000,6000,0};tick();GameTimeGlobals::clock.days.data+=3600.0/86400;
 tick();assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Activity&&e.observedSeconds<1);
 tick(21);assert(JourneyLedger::Read(0,e)&&e.stage==Stage::WalkToBike);
 //a glance away from a pair out of range stops nothing, unseen for a while its ride brakes with the rider in the saddle
 seed(Stage::Riding);player.position={0,20000,0};tick();tick();assert(JourneyLedger::Read(0,e)&&!e.suspended&&live);
 visible=true;tick();visible=false;tick(5);assert(JourneyLedger::Read(0,e)&&!e.suspended&&live);
 seed(Stage::Riding);player.position={0,20000,0};tick(7);assert(JourneyLedger::Read(0,e)&&e.suspended&&live&&stops==0&&orderTarget==0);
 //a ride stopped out of range has ridden off: watched it sits in the saddle, unseen the pair is let go to clear at once
 visible=true;tick(10);assert(stops==0 && moves==0 && poses==0 && JourneyLedger::Read(0,e) && e.suspended && !e.handoff && live);
 visible=false;tick();assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Finished&&stops==1&&!live&&moves==0&&leftovers.size()==2&&noted==3&&letGo.empty());
 seed(Stage::Riding);player.position={0,20000,0};tick(7);visible=true;tick();assert(JourneyLedger::Read(0,e)&&e.suspended&&moves==0);
 player.position={0,6000,0};tick();
 assert(JourneyLedger::Read(0,e)&&!e.suspended&&!e.handoff&&moves==0&&e.stage==Stage::Riding&&live&&stops==0&&e.progress==6000);
 seed(Stage::Riding);player.position={0,20000,0};tick(7);
 assert(JourneyLedger::Read(0,e)&&e.suspended&&!e.handoff&&moves==0);
 //inside the resume band over a loaded cell the pair is moved together, then grounded and handed back
 player.position={3000,6000,0};visible=false;tick();
 assert(moves==0 && !live && stops==1 && JourneyLedger::Read(0,e)&&e.suspended&&!e.handoff);
 tick();assert(moves==2 && poses==0 && !live && stops==1 && JourneyLedger::Read(0,e)&&e.suspended&&e.handoff==1);
 onMove=[](){assert(!JourneyPackages::leased);};
 tick();assert(moves==3 && poses==1 && JourneyLedger::Read(0,e)&&!e.suspended&&!e.handoff&&e.stage==Stage::WalkToActivity);
 assert(lastPose.z==17);
 //an unloaded cell at the new point keeps the pair where it stands
 seed(Stage::Riding);player.position={0,20000,0};tick(7);cell.attached=false;
 player.position={3000,6000,0};tick();assert(moves==0&&JourneyLedger::Read(0,e)&&e.suspended&&!e.handoff);
 cell.attached=true;tick();tick();assert(moves==2&&JourneyLedger::Read(0,e)&&e.handoff==1);
 //walking away from a published handoff withdraws it and the clock carries on
 player.position={0,20000,0};tick(7);assert(poses==0&&JourneyLedger::Read(0,e)&&e.suspended&&!e.handoff);
 float progress=e.progress;tick(30);assert(JourneyLedger::Read(0,e)&&(e.progress!=progress||e.stage!=Stage::Riding));
 seed(Stage::Riding);player.position={0,20000,0};tick(7);
 player.position={3000,6000,0};clear=false;tick();tick();assert(poses==0&&JourneyLedger::Read(0,e)&&e.handoff);
 clear=true;onGround=[](){RiderJourneys::Reset();};tick();assert(poses==0&&!JourneyLedger::Read(0,e));
 seed(Stage::Riding);JourneyLedger::saved[0].progress=3000;bike.position=rider.position={0,3000,0};
 player.position={0,20000,0};tick(7);player.position={3000,3200,0};tick();
 tick();onMove=[](){assert(!JourneyPackages::leased);};tick();
 assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Boarding&&!e.handoff&&poses==1);
 rider.position={0,3600,0};tick();
 assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Boarding&&orderTarget==1&&starts==0);
 seed(Stage::Riding);player.position={0,20000,0};tick(7);
 player.position={3000,6000,0};tick();tick();onEnd=[](){RiderJourneys::Reset();};tick();
 assert(moves==2&&poses==1&&!JourneyLedger::Read(0,e));
 //seen again before any move: the pair continues from where it stopped
 seed(Stage::Riding);player.position={0,20000,0};tick(7);assert(JourneyLedger::Read(0,e)&&e.suspended&&moves==0);
 player.position={0,6000,0};visible=true;tick();
 assert(JourneyLedger::Read(0,e)&&!e.suspended&&moves==0&&e.stage==Stage::Riding&&live&&e.progress==6000);
 //the timetable moved on to the next leg meanwhile: seen where it stood, the pair is back on the leg it stands on
 seed(Stage::Riding);live=0;player.position={0,20000,0};tick(7);assert(JourneyLedger::Read(0,e)&&e.suspended&&e.legs==3&&e.physicalLegs==3);
 tick(200);assert(JourneyLedger::Read(0,e)&&e.suspended&&e.legs==2&&e.direction==1&&e.physicalLegs==3);
 player.position={0,6000,0};visible=true;tick();
 assert(JourneyLedger::Read(0,e)&&!e.suspended&&e.legs==3&&e.direction==0&&e.trip==0&&e.stage==Stage::Boarding&&e.progress==6000);
 seed(Stage::Riding);bike.parentCell=rider.parentCell=nullptr;bike.persistentCell=rider.persistentCell=&cell;player.position={0,20000,0};tick(7);
 assert(JourneyLedger::Read(0,e)&&e.suspended&&e.stage!=Stage::Finished&&leftovers.empty());
 seed(Stage::Riding);combat=true;tick();assert(!live&&JourneyLedger::Read(0,e)&&e.stage==Stage::Boarding);
 tick();assert(!live&&starts==0);combat=false;tick();assert(live&&starts==1&&JourneyLedger::Read(0,e)&&e.stage==Stage::Riding);
 //the ride ending under the rider (a fall) sends them back to the bike
 seed(Stage::Riding);StopRideByVehicle(1,false);tick();assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Boarding);
 tick();assert(live&&JourneyLedger::Read(0,e)&&e.stage==Stage::Riding);
 //a bike that rolled on along the road after the fall is ridden from where it lies
 seed(Stage::Riding);JourneyLedger::saved[0].progress=3000;bike.position={0,3000,0};rider.position=bike.position;tick();
 StopRideByVehicle(1,false);bike.position={0,3600,0};rider.position=bike.position;tick();tick();
 assert(live&&JourneyLedger::Read(0,e)&&e.stage==Stage::Riding&&e.progress==3600);
 //one that left the road keeps the place the trip last had
 seed(Stage::Riding);JourneyLedger::saved[0].progress=3000;bike.position={0,3000,0};rider.position=bike.position;tick();
 StopRideByVehicle(1,false);bike.position={400,3600,0};rider.position=bike.position;tick();tick();
 assert(JourneyLedger::Read(0,e)&&e.progress==3000);
 auto checkCompleted=[&](){
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Finished&&e.legs==0&&starts==0);
  assert(leftovers.size()==2&&leftovers[0]==bike.refID&&leftovers[1]==rider.refID);
  assert(kinds[0]==TrafficLeftovers::kAbandoned&&kinds[1]==TrafficLeftovers::kLeftover);
  assert(remounts.empty()&&letGo.size()==1&&letGo[0]==bike.refID&&noted==bike.refID);
 };
 seed(Stage::WalkToBike);JourneyLedger::saved[0].legs=1;bike.position={0,3500,0};rider.position=bike.position;tick();
 checkCompleted();
 seed(Stage::Activity);JourneyLedger::saved[0].suspended=true;JourneyLedger::saved[0].legs=1;JourneyLedger::saved[0].seconds=90;
 tick();checkCompleted();
 seed(Stage::Activity);JourneyLedger::saved[0].suspended=true;
 {auto times=std::move(content.travelSeconds[0]);content.travelSeconds[0].clear();tick();content.travelSeconds[0]=std::move(times);}
 assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Finished&&e.legs==3&&leftovers.size()==2);
 assert(kinds[0]==TrafficLeftovers::kLeftover&&kinds[1]==TrafficLeftovers::kLeftover&&letGo.empty()&&noted==0);
 //a dead journey rider abandons its intact bike with no remount grace while its corpse keeps its days
 seed(Stage::Riding);rider.dead=true;tick();rider.dead=false;
 assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Finished&&leftovers.size()==2&&leftovers[0]==bike.refID&&leftovers[1]==rider.refID);
 assert(kinds[0]==TrafficLeftovers::kAbandoned&&kinds[1]==TrafficLeftovers::kLeftover&&remounts.empty()&&letGo.empty()&&noted==0);
 //a wrecked bike leaves both behind with no remount grace
 seed(Stage::Riding);bikeWrecked=true;tick();bikeWrecked=false;
 assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Finished&&leftovers.size()==2&&kinds[0]==TrafficLeftovers::kLeftover&&kinds[1]==TrafficLeftovers::kLeftover&&remounts.empty()&&letGo.empty());
 //a ride blocked on the road turns back by the trip's other road for the stop it left
 {Config ridden;seed(Stage::Riding);tick();JourneyNavigation::phase=RoadSectionFollow::Phase::Blocked;
  RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);tick();
  //the ride's own pace reaches the road follower with the pace the road was written for
  assert(JourneyNavigation::askedCruise==6&&JourneyNavigation::askedRoadPace>0);
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Riding&&e.direction==1&&e.progress==0&&leftovers.empty()&&remounts.empty());
  //blocked again on the way back the pair has nowhere to ride, it is given up with no remount and goes once unseen
  RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);tick();
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Finished&&leftovers.size()==2&&remounts.empty()&&letGo.empty()&&noted==3);
  assert(kinds[0]==TrafficLeftovers::kAbandoned&&kinds[1]==TrafficLeftovers::kAbandoned);
  //behind a ride that is being cleared out of its lane the rider keeps its trip
  JourneyNavigation::phase=RoadSectionFollow::Phase::Driving;seed(Stage::Riding);tick();
  JourneyNavigation::phase=RoadSectionFollow::Phase::Blocked;JourneyNavigation::blocker=77;clearing=77;
  RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);tick();
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Riding&&noted==77&&leftovers.empty()&&remounts.empty());
  //a blocker nobody is clearing turns the ride back
  JourneyNavigation::phase=RoadSectionFollow::Phase::Driving;seed(Stage::Riding);tick();
  JourneyNavigation::phase=RoadSectionFollow::Phase::Blocked;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);tick();
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Riding&&e.direction==1&&noted==77&&leftovers.empty());
  JourneyNavigation::phase=RoadSectionFollow::Phase::Driving;JourneyNavigation::blocker=0;}
 //a trip its pilot rides is steered by the pilot alone: its place on the road, its arrival, its blocked road and the end of loaded ground all come from the pilot's frame
 {Config ridden;auto onRoad=[&](){seed(Stage::Riding);JourneyLedger::saved[0].progress=3000;bike.position=rider.position={0,3000,0};tick();JourneyNavigation::steered=nullptr;JourneyPilot::next={};};
  JourneyPilot::pilots=true;JourneyPilot::advance=40;JourneyPilot::drive=.7f;
  onRoad();{auto on=RiderJourneys::Controls(&bike,ridden,0,3,.1f,false,6);assert(on.throttle==.7f&&on.brake==0&&on.steer==.25f&&on.analogueSteer);}
  assert(!JourneyNavigation::steered&&JourneyPilot::askedTrip==&content&&JourneyPilot::askedDirection==0&&JourneyPilot::askedCruise==6&&JourneyLedger::Read(0,e)&&e.progress==3040);
  //a way round its follower was on ends as its pilot takes it
  JourneyPilot::pilots=false;onRoad();JourneyDetour::Found();JourneyDetour::drops=0;JourneyPilot::pilots=true;RiderJourneys::Controls(&bike,ridden,0,3,.1f,false,6);
  assert(JourneyDetour::drops==1&&!JourneyDetour::fake.active&&!JourneyNavigation::steered);
  //come to a stand at its road's end it parks
  onRoad();JourneyPilot::next.phase=RoadSectionFollow::Phase::Arrived;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);tick();
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Parking);
  //blocked for one frame it stays blocked until its trip has answered: it turns back by the other road, and what its pilot knew of the first is forgotten
  onRoad();JourneyPilot::next.phase=RoadSectionFollow::Phase::Blocked;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);
  JourneyPilot::next.phase=RoadSectionFollow::Phase::Driving;JourneyPilot::advance=0;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);JourneyPilot::forgets=0;tick();
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Riding&&e.direction==1&&JourneyPilot::forgets>0);
  RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(JourneyPilot::askedDirection==1);
  //behind a ride that is being cleared out of its lane it keeps its trip
  onRoad();JourneyPilot::next.phase=RoadSectionFollow::Phase::Blocked;JourneyPilot::next.blocker=77;clearing=77;noted=0;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);tick();
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Riding&&e.direction==0&&noted==77);
  //a static on its lane ahead that asked for a way round is noted blocking immediately
  onRoad();JourneyPilot::next.askOn=88;noted=0;RiderJourneys::Controls(&bike,ridden,0,3,.1f,false,6);
  assert(noted==88);
  //stood where no ground lies under its road ahead far from the player it is stopped in the saddle, near the player it rides on
  onRoad();player.position={0,12000,0};visible=true;JourneyPilot::next.edge=true;RiderJourneys::Controls(&bike,ridden,0,0,.016f,false,6);tick();
  assert(JourneyLedger::Read(0,e)&&e.suspended&&live);
  onRoad();player.position={0,6000,0};visible=true;JourneyPilot::next.edge=true;RiderJourneys::Controls(&bike,ridden,0,0,.016f,false,6);tick();
  assert(JourneyLedger::Read(0,e)&&!e.suspended&&live);visible=false;
  //stood still in the saddle it stands for whoever meets it, not while its way round is sought
  onRoad();JourneyPilot::next={};for(unsigned i=0;i<51;++i)RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(RiderJourneys::Stood(1));
  JourneyPilot::next.searching=true;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(!RiderJourneys::Stood(1));
  //its trip's stage changing, and its journeys reset, end what its pilot knows of it
  onRoad();JourneyPilot::forgets=0;StopRideByVehicle(1,false);tick();assert(JourneyPilot::forgets>0);
  onRoad();JourneyPilot::forgets=0;RiderJourneys::Reset();assert(JourneyPilot::forgets>0);
  //its pilot off, its follower rides it from where its pilot left it
  onRoad();JourneyPilot::advance=40;RiderJourneys::Controls(&bike,ridden,0,3,.1f,false,6);JourneyPilot::pilots=false;RiderJourneys::Controls(&bike,ridden,0,3,.1f,false,6);
  assert(JourneyNavigation::steered==&content.roads[0]&&JourneyNavigation::enteredAt==3040);
  JourneyPilot::advance=JourneyPilot::drive=0;JourneyPilot::next={};clearing=0;player.position={0,3000,0};}
 //a rider held behind a standing thing asks for a way round, rides it in place of its road with its own follower and is back on the road at the join
 {Config ridden;auto onRoad=[&](){seed(Stage::Riding);JourneyLedger::saved[0].progress=3000;bike.position=rider.position={0,3000,0};tick();JourneyDetour::asked=JourneyDetour::drops=0;};
  onRoad();RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(JourneyDetour::asked==0&&JourneyNavigation::steered==&content.roads[0]);
  JourneyNavigation::heldFor=9;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);JourneyNavigation::heldFor=0;
  assert(JourneyDetour::asked==1&&JourneyDetour::askedWant==JourneyDetour::Want::Held&&JourneyDetour::askedSlot==0&&JourneyDetour::askedRoad==&content.roads[0]&&JourneyDetour::updates>0);
  JourneyDetour::Found();JourneyNavigation::advance=350;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);
  assert(JourneyNavigation::steered==&JourneyDetour::fake.route&&JourneyNavigation::enteredAt==0&&JourneyLedger::Read(0,e)&&e.progress==3300&&e.stage==Stage::Riding);
  //on it the ride asks for no other
  JourneyNavigation::heldFor=9;tick();RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);JourneyNavigation::heldFor=0;
  assert(JourneyDetour::asked==1&&!JourneyDetour::fake.active&&JourneyLedger::Read(0,e)&&e.progress==3600&&e.stage==Stage::Riding);
  JourneyNavigation::advance=0;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);
  assert(JourneyNavigation::steered==&content.roads[0]&&JourneyNavigation::enteredAt==3600&&JourneyLedger::Read(0,e)&&e.progress==3600&&e.direction==0);
  //no way found leaves the old ending: blocked, it turns back by the trip's other road
  onRoad();JourneyNavigation::heldFor=9;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);JourneyNavigation::heldFor=0;assert(JourneyDetour::asked==1);
  JourneyNavigation::phase=RoadSectionFollow::Phase::Blocked;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);tick();
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Riding&&e.direction==1&&leftovers.empty());JourneyNavigation::phase=RoadSectionFollow::Phase::Driving;
  //blocked on the way round it is blocked on its road and turns back the same
  onRoad();JourneyDetour::Found();JourneyNavigation::phase=RoadSectionFollow::Phase::Blocked;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);
  assert(JourneyNavigation::steered==&JourneyDetour::fake.route&&!JourneyDetour::fake.active);tick();
  assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Riding&&e.direction==1);JourneyNavigation::phase=RoadSectionFollow::Phase::Driving;
  //while its way round is sought the ride stands where it is, backing for room it rolls straight back whatever the follower steers
  JourneyNavigation::drive=.6f;
  onRoad();{auto on=RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(on.throttle==.6f&&on.brake==0&&on.steer==.6f);}
  onRoad();JourneyDetour::searching=true;{auto stood=RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(stood.throttle==0&&stood.brake==1&&stood.steer==0&&stood.reverse==0);}JourneyDetour::searching=false;
  onRoad();JourneyDetour::Found();JourneyDetour::fake.backing=true;{auto back=RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(back.throttle==0&&back.brake==0&&back.steer==0&&back.reverse>0);}
  JourneyDetour::fake.backing=false;{auto on=RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(on.throttle==.6f&&on.reverse==0);}
  JourneyNavigation::drive=0;JourneyDetour::fake.active=false;
  //held on its way round it is judged against the way round and asks again, sought on the trip's road from where the way round puts it
  onRoad();JourneyDetour::Found();JourneyNavigation::advance=100;JourneyNavigation::heldFor=9;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);JourneyNavigation::heldFor=0;JourneyNavigation::advance=0;
  assert(JourneyDetour::asked==1&&JourneyDetour::judged==&JourneyDetour::fake.route&&JourneyDetour::askedRoad==&content.roads[0]&&JourneyDetour::fake.active);
  assert(std::fabs(JourneyDetour::askedProgress-(3000+600*100/700.0f))<.01f&&JourneyLedger::Read(0,e)&&std::fabs(e.progress-JourneyDetour::askedProgress)<.01f);
  //while it is sought from the way round the ride stands where it is
  JourneyNavigation::drive=.6f;JourneyDetour::searching=true;{auto stood=RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(stood.throttle==0&&stood.brake==1&&stood.steer==0&&stood.reverse==0);}JourneyDetour::searching=false;
  //backing through its points it is driven in reverse with the steer its way round gives it
  JourneyDetour::fake.backing=true;JourneyDetour::fake.steer=-.3f;{auto back=RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(back.throttle==0&&back.brake==0&&back.steer==-.3f&&back.reverse>0);}
  JourneyDetour::fake.backing=false;JourneyDetour::fake.steer=0;JourneyNavigation::drive=0;JourneyDetour::fake.active=false;
  //on its road it is judged against its road
  onRoad();RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);assert(JourneyDetour::judged==&content.roads[0]);
  //every way the trip leaves the road it was riding drops the way round
  onRoad();JourneyDetour::Found();retained=true;tick();retained=false;assert(!JourneyDetour::fake.active&&JourneyDetour::drops==1);
  onRoad();JourneyDetour::Found();combat=true;tick();combat=false;assert(!JourneyDetour::fake.active&&JourneyDetour::drops==1&&JourneyLedger::Read(0,e)&&e.stage==Stage::Boarding);
  onRoad();JourneyDetour::Found();StopRideByVehicle(1,false);tick();assert(!JourneyDetour::fake.active&&JourneyDetour::drops==1);
  onRoad();JourneyDetour::Found();player.position={0,20000,0};tick(7);assert(!JourneyDetour::fake.active&&JourneyDetour::drops==1&&JourneyLedger::Read(0,e)&&e.suspended);
  onRoad();JourneyNavigation::phase=RoadSectionFollow::Phase::Arrived;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);
  JourneyNavigation::phase=RoadSectionFollow::Phase::Driving;JourneyDetour::Found();tick();assert(!JourneyDetour::fake.active&&JourneyDetour::drops==1&&JourneyLedger::Read(0,e)&&e.stage==Stage::Parking);
  onRoad();JourneyDetour::Found();RiderJourneys::Reset();assert(!JourneyDetour::fake.active);}
 //a ride stood still in the saddle long enough stands for anyone who meets it, moving, seeking its way round or unwatched it does not
 {Config ridden;seed(Stage::Riding);JourneyLedger::saved[0].progress=3000;bike.position=rider.position={0,3000,0};tick();
  for(unsigned i=0;i<49;++i){RiderJourneys::Controls(&bike,ridden,0,.2f,.1f,false,6);}assert(!RiderJourneys::Stood(1));
  for(unsigned i=0;i<2;++i){RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);}assert(RiderJourneys::Stood(1)&&!RiderJourneys::Stood(11));
  RiderJourneys::Controls(&bike,ridden,0,.6f,.1f,false,6);assert(!RiderJourneys::Stood(1));
  for(unsigned i=0;i<51;++i){RiderJourneys::Controls(&bike,ridden,0,0,.1f,i<30,6);}assert(RiderJourneys::Stood(1));
  JourneyDetour::searching=true;RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);JourneyDetour::searching=false;assert(!RiderJourneys::Stood(1));
  for(unsigned i=0;i<51;++i){RiderJourneys::Controls(&bike,ridden,0,0,.1f,false,6);}assert(RiderJourneys::Stood(1));
  player.position={0,20000,0};tick(7);assert(JourneyLedger::Read(0,e)&&e.suspended&&!RiderJourneys::Stood(1));
  player.position={0,3000,0};visible=true;tick();visible=false;assert(JourneyLedger::Read(0,e)&&!e.suspended&&!RiderJourneys::Stood(1));}
 //a leg change places the stop markers for the next trip (the restore on the first tick placed them once already)
 seed(Stage::WalkToBike);bike.position={0,3500,0};rider.position=bike.position;unsigned placedBefore=JourneyStops::placed;tick();
 assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Boarding&&e.legs==2&&JourneyStops::placed==placedBefore+2);
 //two journeys run side by side, each answering for its own bicycle
 seed(Stage::Riding);TESForm bikeBase2,riderBase2;bikeBase2.refID=12;riderBase2.refID=14;TESObjectREFR bike2;Actor rider2;
 bike2.refID=11;rider2.refID=13;bike2.baseForm=&bikeBase2;rider2.baseForm=&riderBase2;bike2.parentCell=rider2.parentCell=&cell;
 bike2.position=rider2.position={0,300,0};forms[11]=&bike2;forms[13]=&rider2;
 {JourneyLedger::Entry second;second.vehicle=11;second.vehicleBase=12;second.rider=13;second.riderBase=14;second.quest=5;second.world=6;second.revision=7;
  second.stage=Stage::Boarding;second.progress=300;second.legs=2;assert(JourneyLedger::Put(3,second));}
 tick();tick();riding=parked=total=0;RiderJourneys::Census(riding,parked,total);
 assert(total==2&&RiderJourneys::AliveFor(5)==2&&RiderJourneys::Owns(1)&&RiderJourneys::Owns(11)&&RiderJourneys::RiderOf(11)==13&&RiderJourneys::RideOf(3)==1);
 assert(RiderJourneys::OwnsPair(11,13)&&!RiderJourneys::OwnsPair(11,3));
 retained=true;tick();assert(RiderJourneys::AliveFor(5)==0);retained=false;
 //a ride whose road ahead has no loaded ground is stopped in the saddle though it is watched and stays so while watched, one still inside the resume band rides on
 seed(Stage::Riding);JourneyLedger::saved[0].progress=3000;bike.position=rider.position={0,3000,0};player.position={0,10800,0};visible=true;cell.attached=false;tick();
 assert(JourneyLedger::Read(0,e)&&e.suspended&&live&&stops==0&&moves==0&&e.physicalProgress==3000&&e.physicalStage==Stage::Riding&&bike.position.y==3000);
 tick();tick();assert(JourneyLedger::Read(0,e)&&e.suspended&&live&&stops==0&&moves==0);
 cell.attached=true;tick();assert(JourneyLedger::Read(0,e)&&e.suspended&&live);
 player.position={0,7500,0};tick();assert(JourneyLedger::Read(0,e)&&!e.suspended&&live&&e.stage==Stage::Riding);
 //no ground under the road ahead far from the player is the same end of loaded ground, near the player it is only a gap
 seed(Stage::Riding);tick();player.position={0,12000,0};visible=true;JourneyNavigation::groundless=true;{Config plain;RiderJourneys::Controls(&bike,plain,0,0,.016f,false,4);}tick();
 assert(JourneyLedger::Read(0,e)&&e.suspended&&live&&stops==0);
 seed(Stage::Riding);tick();player.position={0,9000,0};visible=true;{Config plain;RiderJourneys::Controls(&bike,plain,0,0,.016f,false,4);}tick();
 assert(JourneyLedger::Read(0,e)&&!e.suspended&&live);JourneyNavigation::groundless=false;
 seed(Stage::Riding);JourneyLedger::saved[0].progress=3000;bike.position=rider.position={0,3000,0};player.position={0,10800,0};visible=true;cell.attached=false;tick();
 visible=false;tick();assert(JourneyLedger::Read(0,e)&&e.stage==Stage::Finished&&leftovers.size()==2&&noted==3);
 seed(Stage::Riding);JourneyLedger::saved[0].progress=3000;bike.position=rider.position={0,3000,0};player.position={0,9000,0};visible=true;cell.attached=false;tick();
 assert(JourneyLedger::Read(0,e)&&!e.suspended&&live&&moves==0);
 //the loaded cap holds a third pair suspended until a slot frees
 seed(Stage::Riding);JourneyContent::population.loaded=1;
 {JourneyLedger::Entry second;second.vehicle=11;second.vehicleBase=12;second.rider=13;second.riderBase=14;second.quest=5;second.world=6;second.revision=7;
  second.stage=Stage::Riding;second.progress=300;second.legs=2;second.suspended=true;assert(JourneyLedger::Put(3,second));}
 bike2.position=rider2.position={0,-20000,0};player.position={20000,20000,0};tick(7);
 assert(JourneyLedger::Read(0,e)&&e.suspended&&JourneyLedger::Read(3,e)&&e.suspended);
 player.position={3000,6000,0};visible=false;live=0;tick(10);tick();tick();
 assert(JourneyLedger::Read(0,e)&&!e.suspended&&JourneyLedger::Read(3,e)&&e.suspended);
 bike2.position=rider2.position={0,300,0};player.position={3000,300,0};
 tick();tick();assert(JourneyLedger::Read(3,e)&&e.suspended);
 JourneyContent::population.loaded=2;forms.erase(11);forms.erase(13);
 assert(creations==0);std::puts("journey lifecycle contracts passed");
}
'''
if __name__ == "__main__":
    with TemporaryDirectory() as tmp:
        cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
        cpp.write_text(fixture + source + checks)
        for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
            subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-multichar",
                            *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
