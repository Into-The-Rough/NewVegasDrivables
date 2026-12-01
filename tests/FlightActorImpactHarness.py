"""Exercise the production cast collector with NPC, creature and world contacts."""
from pathlib import Path
import subprocess
import tempfile
root=Path(__file__).resolve().parents[1]
source=(root/'drivables/FlightQuery.cpp').read_text()
header=(root/'drivables/FlightQuery.h').read_text()
def block(text,marker):
 start=text.index(marker);brace=text.index('{',start);depth=1;end=brace+1
 while depth:
  depth+=(text[end]=='{')-(text[end]=='}');end+=1
 return text[start:end]
code=r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "dynamics/FlightShellTypes.h"
#include "dynamics/LooseBody.h"
using UInt8=uint8_t;using SInt8=int8_t;using UInt16=uint16_t;using UInt32=uint32_t;
#define _finite std::isfinite
struct hkMatrix3x4;
struct TESObjectREFR { unsigned refID=0;TESObjectREFR* baseForm=nullptr;int kind=0;
 bool vehicle=false,dead=false;bool IsActor(){return kind==1||kind==2;} } npc,creature,wall,car;
struct hkpMotion {enum {kMotionType_KeyframedRigid=4,kMotionType_FixedRigid=5};};
constexpr unsigned LAYER_CHARCONTROLLER=30,LAYER_DEADBIP=29,LAYER_DOORDETECTION=34;
TESObjectREFR* currentRef=nullptr;
namespace Drivables {
 namespace TyreContactPartners {bool Ignores(const void*,const void*,const void*) {return false;}}
 namespace RaceActorCollision {bool active=false; bool Ignores(unsigned id,TESObjectREFR* r) {return active && id==123 && r && r->IsActor() && !r->dead && !r->vehicle;}}
 constexpr unsigned kFunc_CdBodyRoot=0;
 TESObjectREFR* HkWorldObjGetParentRef(UInt8*) {return currentRef;}
 namespace SeatOccupancy {bool IsSeatedOccupant(unsigned) {return false;}}
 bool IsRegisteredVehicleActor(TESObjectREFR* r) {return r->vehicle;}
 namespace OneBody {bool IsHull(unsigned) {return currentRef&&currentRef->vehicle;}}
}
bool IsParkedHullRefID(unsigned) {return false;}
template<class T>T ThisCall(unsigned,void* value) {return static_cast<T>(value);}
bool AnomalyWindow() {return false;}
void Log(const char*,...) {}
namespace FlightQuery {
static const void* s_collectorVtbl[3]{};
'''
for marker in ['\tstruct Params','\tstruct HkCdPointView','\tstruct FixedCollector']:
 code+=block(header,marker)+';\n'
code+=block(source,'\tvoid FixedCollector::Prepare')+'\n'+block(source,'\tvoid FixedCollector::Classify')+'\n}\n'
code+=r'''
int main(){
 using namespace FlightQuery;
 npc.refID=100;npc.kind=1;creature.refID=200;creature.kind=2;
 wall.refID=300;car.refID=400;car.kind=2;car.vehicle=true;
 alignas(16) UInt8 otherBody[512]{},self[80]{};UInt8* other=otherBody+16;
 *(SInt8*)(other+0x10)=-16;*(UInt32*)(other+0x1C)=0x12340001;
 otherBody[0xE8]=5;
 HkCdPointView pt{};pt.cdBodyA=self;pt.cdBodyB=other;pt.normal[0]=-1;
 for(auto* ref:{&npc,&creature})for(bool start:{false,true})for(auto kind:{FlightShell::kCastSafety,FlightShell::kCastRouteSegment,FlightShell::kCastSupport}){
  for(bool phantom:{false,true}){
   other[0x18]=phantom?2:1;*(UInt32*)(other+0x1C)=0x12340000|(phantom?30:8);
   pt.fraction=start?-.1f:.2f;currentRef=ref;
   Params p;p.allowActorImpact=true;FixedCollector c;c.Prepare(kind,start,&p,self,7,123);
   c.Classify(pt);
   assert(!c.trafficVeto&&!c.hasObstruction&&!c.startOverlap&&!c.hasSupport);
   assert(c.rejectMask&FlightShell::kReject_ActorImpact);assert(c.earlyOut>1);
   //an ignored actor must not prune the wall behind it
   currentRef=&wall;other[0x18]=1;*(UInt32*)(other+0x1C)=0x12340001;
   c.Classify(pt);assert(start?c.startOverlap:c.hasObstruction);
  }
 }
 for(int scenario=0;scenario<5;++scenario){
  Params p;p.allowActorImpact=true;
  currentRef=scenario==0?&car:scenario==1?nullptr:&npc;
  other[0x18]=scenario==1?2:1;*(UInt32*)(other+0x1C)=0x12340000|(scenario==1?30:8);
  if(scenario==2)p.allowActorImpact=false;
  if(scenario==3)p.strictRecovery=true;
  if(scenario==4)p.driveSurface=true;
  FixedCollector c;c.Prepare(FlightShell::kCastSafety,false,&p,self,7,123);
  pt.fraction=.2f;c.Classify(pt);assert(c.trafficVeto&&c.hasObstruction);
 }

 //an actor's door sensor box stands for no body in any mode
 for(bool start:{false,true})for(bool recovery:{false,true})for(bool drive:{false,true}){
  Params p;p.strictRecovery=recovery;p.driveSurface=drive;
  other[0x18]=2;*(UInt32*)(other+0x1C)=0x12340000|LAYER_DOORDETECTION;currentRef=nullptr;
  pt.fraction=start?-.1f:.2f;
  FixedCollector c;c.Prepare(FlightShell::kCastSafety,start,&p,self,7,123);c.Classify(pt);
  assert(!c.trafficVeto&&!c.hasObstruction&&!c.startOverlap&&!c.hasSupport&&c.earlyOut>1);
  currentRef=&wall;other[0x18]=1;*(UInt32*)(other+0x1C)=0x12340001;
  c.Classify(pt);assert(start?c.startOverlap:c.hasObstruction);
 }
 for(bool start:{false,true})for(bool recovery:{false,true})for(bool drive:{false,true})for(bool dead:{false,true}) {
  Drivables::RaceActorCollision::active=true;
  Params p;p.strictRecovery=recovery;p.driveSurface=drive;
  other[0x18]=2;*(UInt32*)(other+0x1C)=0x1234001E;
  pt.cdBodyA=self;pt.cdBodyB=other;pt.normal[0]=-1;pt.normal[1]=pt.normal[2]=0;
  pt.fraction=start?-.1f:.2f;currentRef=&npc;npc.dead=dead;
  FixedCollector c;c.Prepare(FlightShell::kCastSafety,start,&p,self,7,123);c.Classify(pt);
  bool ignored=!recovery&&!dead;
  assert(c.trafficVeto!=ignored);
  assert(c.startOverlap==(start && (recovery || drive) && !ignored));
  assert(c.hasObstruction==(!start && !ignored));
  if(ignored){
   assert(c.earlyOut>1 && !c.trafficVeto);
   currentRef=&wall;other[0x18]=1;*(UInt32*)(other+0x1C)=0x12340001;
   c.Classify(pt);assert(start?c.startOverlap:c.hasObstruction);
  }
 }
 npc.dead=false;Drivables::RaceActorCollision::active=false;
 for(bool start:{false,true})for(bool flipped:{false,true})for(int direction=0;direction<3;++direction){
  Params p;p.hoverContact=true;p.hoverDirection=direction==0?FlightShell::Vec3{1,0,0}:
   direction==1?FlightShell::Vec3{-1,0,0}:FlightShell::Vec3{0,0,1};
  currentRef=&wall;other[0x18]=1;*(UInt32*)(other+0x1C)=0x12340001;
  pt.cdBodyA=flipped?other:self;pt.cdBodyB=flipped?self:other;
  pt.normal[0]=flipped?1:-1;pt.normal[1]=pt.normal[2]=0;pt.fraction=start?-.2f:.2f;
  FixedCollector c;c.Prepare(FlightShell::kCastSafety,start,&p,self,7,123);c.Classify(pt);
  assert((start?c.startOverlap:c.hasObstruction)==(direction==0));
  if(direction){
   assert(c.earlyOut>1);
   pt.normal[0]=flipped?-1:1;
   if(direction==2){pt.normal[0]=0;pt.normal[2]=flipped?1:-1;}
   c.Classify(pt);assert(start?c.startOverlap:c.hasObstruction);
  }
 }
 {
  Params p;p.strictRecovery=true;FixedCollector c;c.Prepare(FlightShell::kCastSupport,false,&p,self,7,123);
  pt.cdBodyA=self;pt.cdBodyB=other;pt.normal[0]=pt.normal[1]=0;pt.normal[2]=1;
  other[0x18]=1;otherBody[0xE8]=5;*(UInt32*)(other+0x1C)=0x12340001;
  currentRef=&wall;pt.fraction=.7f;c.Classify(pt);assert(c.hasSupport&&c.supportRefID==300);
  car.kind=0;currentRef=&car;pt.fraction=.2f;pt.pos[0]=11;pt.pos[1]=22;pt.pos[2]=33;
  c.Classify(pt);assert(c.supportRefID==400&&c.supportFrac==.2f);
  assert(c.supportPoint.x==11*FlightShell::kGameUnitsPerHavokPos && c.supportPoint.z==33*FlightShell::kGameUnitsPerHavokPos);
  pt.pos[0]=99;
  currentRef=&wall;pt.fraction=.8f;c.Classify(pt);assert(c.supportRefID==400 && c.supportPoint.x==11*FlightShell::kGameUnitsPerHavokPos);
  p.excludeRefID[0]=400;c.Prepare(FlightShell::kCastSupport,false,&p,self,7,123);
  currentRef=&car;pt.fraction=.1f;c.Classify(pt);assert(!c.hasSupport&&!c.supportRefID&&c.earlyOut>1);
  currentRef=&wall;pt.fraction=.7f;c.Classify(pt);assert(c.hasSupport&&c.supportRefID==300);
 }
 for(bool start:{false,true}) {
  Params p;p.driveSurface=true;p.driveDirection={4,0,0};
  FixedCollector c;c.Prepare(FlightShell::kCastSafety,start,&p,self,7,123);
  currentRef=&wall;pt.normal[0]=-1;pt.normal[1]=pt.normal[2]=0;pt.fraction=start ? -.1f : .5f;
  pt.pos[0]=11;pt.pos[1]=22;pt.pos[2]=33;c.Classify(pt);
  auto point=start ? c.startPoint : c.obstructionPoint;
  assert(point.x==11*FlightShell::kGameUnitsPerHavokPos && point.y==22*FlightShell::kGameUnitsPerHavokPos && point.z==33*FlightShell::kGameUnitsPerHavokPos);
  pt.pos[0]=99;pt.fraction=start ? -.01f : .8f;c.Classify(pt);
  assert((start ? c.startPoint.x : c.obstructionPoint.x)==point.x);
 }
 //a route probe retains walkers, permits separating contact, and still sees a wall beyond them
 for (bool start : {false,true}) {
  Params p;p.driveSurface=true;p.driveDirection={1,0,0};
  pt.cdBodyA=self;pt.cdBodyB=other;pt.normal[0]=-1;pt.normal[1]=pt.normal[2]=0;
  pt.fraction=start ? -.1f : 0;
  currentRef=&creature;other[0x18]=2;*(UInt32*)(other+0x1C)=0x1234001E;
  FixedCollector c;c.Prepare(FlightShell::kCastRouteSegment,start,&p,self,7,123);c.Classify(pt);
  assert(start ? c.startOverlap : c.hasObstruction);
  p.driveDirection={-1,0,0};c.Prepare(FlightShell::kCastRouteSegment,start,&p,self,7,123);c.Classify(pt);
  assert(!c.startOverlap && !c.hasObstruction && c.earlyOut>1);
  currentRef=&wall;other[0x18]=1;*(UInt32*)(other+0x1C)=0x23450001;pt.normal[0]=1;
  c.Classify(pt);assert(start ? c.startOverlap : c.hasObstruction);
  c.Prepare(FlightShell::kCastRouteSegment,start,&p,self,0x2345,123);c.Classify(pt);
  assert(!c.startOverlap && !c.hasObstruction && (c.rejectMask&FlightShell::kReject_SourceGroup));
 }
 //the logged ramp contact lies just beyond the unpadded floor tolerance, as it did before the pilot's sweep: normal play is unchanged
 currentRef=&wall;wall.refID=0x151AB8;other[0x18]=1;otherBody[0xE8]=5;
 *(UInt32*)(other+0x1C)=0x04AE0001;
 pt.cdBodyA=self;pt.cdBodyB=other;pt.normal[0]=-.17f;pt.normal[1]=0;pt.normal[2]=.985f;pt.fraction=-.5282f;
 Params ramp;ramp.driveSurface=true;ramp.driveDirection={40,0,0};
 FixedCollector c;c.Prepare(FlightShell::kCastRouteSegment,true,&ramp,self,7,123);c.Classify(pt);
 assert(c.startOverlap&&c.startRefID==0x151AB8);
 ramp.driveMargin=5;c.Prepare(FlightShell::kCastRouteSegment,true,&ramp,self,7,123);c.Classify(pt);
 assert(!c.startOverlap&&c.earlyOut>1);
 pt.normal[0]=-1;pt.normal[2]=0;c.Classify(pt);assert(c.startOverlap&&c.startRefID==0x151AB8);
 currentRef=&npc;pt.normal[0]=0;pt.normal[2]=1;
 c.Prepare(FlightShell::kCastRouteSegment,true,&ramp,self,7,123);c.Classify(pt);assert(c.trafficVeto&&c.startOverlap);
 puts("PASS padded journey floor contact stays support, an unpadded deep one blocks as before; vertical scenery and actors still block");
 //the box a piloted cast sweeps: 696 along y from z 4800, its bottom 0 under its origin, rising 70 over the cast, its step 30
 auto pilotBox=[](Params&p){p.driveSurface=p.predictedAttitude=p.liveStart=p.piloted=true;p.driveOrigin={0,0,4800};p.driveDirection={0,696,70};
  p.driveMin={-60,-35,0};p.driveMax={60,35,90};p.stepLimit=30;};
 auto at=[&](float x,float y,float z){pt.pos[0]=x/FlightShell::kGameUnitsPerHavokPos;pt.pos[1]=y/FlightShell::kGameUnitsPerHavokPos;pt.pos[2]=z/FlightShell::kGameUnitsPerHavokPos;};
 //a road piece the piloted box starts deep in, a 10 degree slab met at its bottom mid-cast and a 23 lip under its step: ground, a steep face on any blocks
 for(bool start:{false,true})for(float over:{0.0f,23.0f}){
  Params road;pilotBox(road);
  currentRef=&wall;wall.refID=0xE667E;other[0x18]=1;otherBody[0xE8]=hkpMotion::kMotionType_FixedRigid;*(UInt32*)(other+0x1C)=0x00010001;
  pt=HkCdPointView{};pt.cdBodyA=self;pt.cdBodyB=other;pt.normal[1]=-.174f;pt.normal[2]=.985f;pt.fraction=start?-.9f:.5f;
  at(0,start?60:408,start?4800+over-.9f*FlightShell::kGameUnitsPerHavokPos:4835+over);
  FixedCollector slab;slab.Prepare(FlightShell::kCastRouteSegment,start,&road,self,7,123);slab.Classify(pt);
  assert(!slab.startOverlap&&!slab.hasObstruction&&slab.earlyOut>1);
  pt.normal[1]=-1;pt.normal[2]=0;slab.Classify(pt);assert(start?slab.startOverlap&&slab.startRefID==0xE667E:slab.hasObstruction&&slab.obstructionRefID==0xE667E);
 }
 //a box pitched 10 degrees up its slab meets it at its front's bottom edge, 10 over its origin's bottom in world height but on its own bottom
 {
  Params road;pilotBox(road);road.stepLimit=8;
  const float s=std::sin(10*3.14159265f/180),k=std::cos(10*3.14159265f/180);
  alignas(16) float pose[12]={0,k,s,0, -1,0,0,0, 0,-s,k,0};road.rotation=(const hkMatrix3x4*)pose;
  currentRef=&wall;other[0x18]=1;otherBody[0xE8]=hkpMotion::kMotionType_FixedRigid;*(UInt32*)(other+0x1C)=0x00010001;
  pt=HkCdPointView{};pt.cdBodyA=self;pt.cdBodyB=other;pt.normal[1]=-s;pt.normal[2]=k;pt.fraction=.25f;
  at(0,174+60*k,4817.5f+60*s);
  FixedCollector slab;slab.Prepare(FlightShell::kCastRouteSegment,false,&road,self,7,123);slab.Classify(pt);
  assert(!slab.hasObstruction&&slab.earlyOut>1);
 }
 //a level table top the box's upper half meets, starting in it or along the cast, stands in its way at its own place
 for(bool start:{false,true}){
  Params road;pilotBox(road);road.driveDirection={0,696,0};
  currentRef=&wall;wall.refID=0xFFE1D;other[0x18]=1;otherBody[0xE8]=hkpMotion::kMotionType_FixedRigid;*(UInt32*)(other+0x1C)=0x00010001;
  pt=HkCdPointView{};pt.cdBodyA=self;pt.cdBodyB=other;pt.normal[2]=1;pt.fraction=start?-.3f:.5f;
  at(5,start?55:400,start?4845:4880);
  FixedCollector table;table.Prepare(FlightShell::kCastRouteSegment,start,&road,self,7,123);table.Classify(pt);
  assert(start?table.startOverlap&&table.startRefID==0xFFE1D:table.hasObstruction&&table.obstructionRefID==0xFFE1D);
  const auto& place=start?table.startPoint:table.obstructionPoint;
  assert(place.x==5&&std::fabs(place.y-(start?55:400))<.01f&&std::fabs(place.z-(start?4845:4880))<.01f);
 }
 puts("PASS a piloted box's ground is what lies within its step of its own bottom, a 10 degree slab and a 23 lip are ground, a table top its upper half meets blocks");
 //the ride's own controller phantom and its rider's are never contacts, on the start track or the sweep
 for(bool start:{false,true}){
  Params own;own.driveSurface=true;own.driveDirection={1,0,0};
  alignas(16) UInt8 riderBody[256]{};UInt8* rider=riderBody+16;*(SInt8*)(rider+0x10)=-16;
  for(UInt8* body:{other,rider}){
   body[0x18]=2;*(UInt32*)(body+0x1C)=0x0000001E;currentRef=nullptr;
   FixedCollector c2;c2.Prepare(FlightShell::kCastRouteSegment,start,&own,self,0,123);c2.own[0]=other;c2.own[1]=rider;
   pt=HkCdPointView{};pt.cdBodyA=self;pt.cdBodyB=body;pt.normal[0]=-1;pt.fraction=start?-.3f:0;
   c2.Classify(pt);assert(!c2.trafficVeto&&!c2.startOverlap&&!c2.hasObstruction&&c2.earlyOut>1&&(c2.rejectMask&FlightShell::kReject_SourceGroup));
   c2.own[0]=c2.own[1]=nullptr;c2.Classify(pt);assert(c2.trafficVeto);}
 }
 puts("PASS a mount's own controller phantom and its rider's are excluded at w 0 and on the sweep");
 //a trigger's phantom, the logged 4B001DD9, is a sensor to a controller's cast and to a piloted hull's, it stops a hull's sweep in normal play and in recovery where it meets it
 for(bool start:{false,true})for(int who=0;who<4;++who){
  const bool controller=who==1,piloted=who==2,recovery=who==3;
  Params trigger;trigger.driveSurface=!recovery;trigger.strictRecovery=recovery;trigger.driveDirection={1,0,0};trigger.characterController=controller;trigger.piloted=piloted;
  wall.refID=0x4B001DD9;currentRef=&wall;other[0x18]=2;*(UInt32*)(other+0x1C)=0x0000000C;
  pt=HkCdPointView{};pt.cdBodyA=self;pt.cdBodyB=other;pt.normal[0]=-1;pt.fraction=start?-.3f:.4f;pt.pos[0]=11;pt.pos[1]=22;pt.pos[2]=33;
  FixedCollector t;t.Prepare(FlightShell::kCastRouteSegment,start,&trigger,self,7,123);t.Classify(pt);
  if(controller||piloted)assert(!t.startOverlap&&!t.hasObstruction&&t.earlyOut>1);
  else{
   assert(start?t.startOverlap&&t.startRefID==0x4B001DD9:t.hasObstruction&&t.obstructionRefID==0x4B001DD9&&t.earlyOut==.4f);
   const auto& place=start?t.startPoint:t.obstructionPoint;
   assert(place.x==11*FlightShell::kGameUnitsPerHavokPos&&place.z==33*FlightShell::kGameUnitsPerHavokPos);}
  //a wall it meets beyond is still met, and a wall it starts against takes the start place from the trigger
  other[0x18]=1;otherBody[0xE8]=5;*(UInt32*)(other+0x1C)=0x12340001;pt.pos[0]=44;pt.fraction=start?-.5f:.4f;t.Classify(pt);assert(start?t.startOverlap:t.hasObstruction);
  if(start)assert(t.startPoint.x==44*FlightShell::kGameUnitsPerHavokPos);
 }
 puts("PASS a trigger is a sensor to a controller's and a piloted cast, a hull's sweep in normal play or recovery meets it at its point");
 //a root with no owner the sweep cannot name still carries where it was met
 for(bool start:{false,true})for(bool recovery:{false,true}){
  Params lost;lost.driveSurface=!recovery;lost.strictRecovery=recovery;lost.driveDirection={1,0,0};
  currentRef=nullptr;other[0x18]=3;*(UInt32*)(other+0x1C)=0x00000001;
  pt=HkCdPointView{};pt.cdBodyA=self;pt.cdBodyB=other;pt.normal[0]=-1;pt.fraction=start?-.3f:.4f;pt.pos[0]=11;pt.pos[1]=22;pt.pos[2]=33;
  FixedCollector u;u.Prepare(FlightShell::kCastRouteSegment,start,&lost,self,7,123);u.Classify(pt);
  assert(start?u.startOverlap&&!u.startRefID:u.hasObstruction&&!u.obstructionRefID);
  const auto& place=start?u.startPoint:u.obstructionPoint;
  assert(place.x==11*FlightShell::kGameUnitsPerHavokPos&&place.y==22*FlightShell::kGameUnitsPerHavokPos&&place.z==33*FlightShell::kGameUnitsPerHavokPos);
 }
 puts("PASS every start overlap and obstruction carries the ref and the place it was met");
 puts("PASS contact point follows chosen owner, native-to-game position units, nearer contact retained");
 puts("PASS support owner follows the nearest accepted surface, excluded contact does not prune farther support");
 puts("PASS native contact side reversal, inward blocking, tangent/separating escape and retained farther wall/ceiling");
 puts("PASS NPC and creature cast exclusion; walls, vehicle actors, unknown controllers, legacy and recovery preserved");
	//the highwayman's road-posed hull hit ground at fraction zero with a downward normal
	for (bool flipped : {false, true}) {
		for (float fraction : {0.0f, .0005f}) {
			Params road;
			road.driveSurface = road.predictedAttitude = true;
			road.driveDirection = {0, -1100, 93};
			currentRef = nullptr;
			other[0x18] = 1;
			otherBody[0xE8] = hkpMotion::kMotionType_FixedRigid;
			*(UInt32*)(other + 0x1C) = 0x00010011;
			pt = {};
			pt.cdBodyA = flipped ? other : self;
			pt.cdBodyB = flipped ? self : other;
			pt.normal[2] = flipped ? 1 : -1;
			pt.pos[2] = 5725 / FlightShell::kGameUnitsPerHavokPos;
			pt.fraction = fraction;
			FixedCollector ground;
			ground.Prepare(FlightShell::kCastRouteSegment, false, &road, self, 7, 123);
			ground.Classify(pt);
			assert(!ground.hasObstruction && !ground.startOverlap && !ground.trafficVeto && ground.earlyOut > 1);

			//an ignored starting contact must leave the native caster free to find a later wall
			currentRef = &wall;
			*(UInt32*)(other + 0x1C) = 0x00010001;
			pt.normal[2] = 0;
			pt.normal[1] = flipped ? -1 : 1;
			pt.fraction = .2f;
			ground.Classify(pt);
			assert(ground.hasObstruction && ground.obstructionRefID == wall.refID);
			assert(ground.obstructionFrac == .2f && ground.earlyOut == .2f);
		}
	}
	for (unsigned scenario = 0; scenario < 6; ++scenario) {
		Params road;
		road.driveSurface = scenario != 0;
		road.predictedAttitude = scenario != 1;
		road.strictRecovery = scenario == 2;
		currentRef = scenario == 3 ? &wall : nullptr;
		other[0x18] = 1;
		otherBody[0xE8] = scenario == 4 ? 1 : hkpMotion::kMotionType_FixedRigid;
		*(UInt32*)(other + 0x1C) = 0x00010011;
		pt = {};
		pt.cdBodyA = self;
		pt.cdBodyB = other;
		pt.normal[2] = -1;
		pt.fraction = scenario == 5 ? .001f : 0;
		FixedCollector ground;
		ground.Prepare(FlightShell::kCastRouteSegment, false, &road, self, 7, 123);
		ground.Classify(pt);
		assert(ground.hasObstruction && ground.earlyOut == pt.fraction);
	}
	puts("PASS Highwayman zero-distance ground contact, reversed sides, retained later wall, live/recovery/placed/dynamic/boundary contacts");
}
'''
with tempfile.TemporaryDirectory(prefix='flight-actors-') as folder:
 cpp=Path(folder)/'test.cpp';cpp.write_text(code)
 for mode,flags in [('release',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'])]:
  exe=Path(folder)/mode
  subprocess.run(['g++','-std=c++17','-I',str(root),*flags,str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
