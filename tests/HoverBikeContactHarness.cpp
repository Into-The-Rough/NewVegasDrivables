#include "../dynamics/HoverBikeContact.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <limits>

using namespace FlightPlanner;
namespace Ride = HoverBikeContact;
struct Plane { Vec3 normal; float offset; unsigned ref; };
struct Box { Vec3 lo,hi; unsigned ref; };
struct World {
 std::vector<Plane> planes;
 std::vector<Box> boxes;
 float yaw=0;
 unsigned calls=0;
 Vec3 lo={-100.8f,-49.1f,23.3f},hi={100.7f,49.2f,133.8f};
 float Minimum(Vec3 n) const {
  float x=n.x*std::cos(yaw)+n.y*std::sin(yaw);
  float y=-n.x*std::sin(yaw)+n.y*std::cos(yaw);
  return x*(x<0?hi.x:lo.x)+y*(y<0?hi.y:lo.y)+n.z*(n.z<0?hi.z:lo.z);
 }
 void operator()(const CastRequest& q,CastResult& r) {
  ++calls;assert(q.shape==kShapeExactLive&&q.useLiveOrientation);
  r={};r.valid=true;
  Vec3 delta={q.endPos.x-q.startPos.x,q.endPos.y-q.startPos.y,q.endPos.z-q.startPos.z};
  auto hit=[&](float fraction,Vec3 n,unsigned ref,bool start){
   //native contact contract: normals point at the shell, tangent/separating safety hits do not block
   if(q.kind==kCastSafety&&Dot(delta,n)>=-.0001f*Length(delta)&&Length(delta)>.00001f)return;
   if(start){r.startOverlap=true;r.startNormal=n;r.startRefID=ref;return;}
   if(fraction<0||fraction>1)return;
   if(!r.hasObstruction||fraction<r.obstructionFraction){r.hasObstruction=true;r.obstructionFraction=fraction;r.obstructionNormal=n;r.obstructionRefID=ref;}
   if(n.z>=Ride::kSlopeNormal&&(!r.hasSupport||fraction<r.supportFraction)){r.hasSupport=true;r.supportFraction=fraction;r.supportNormal=n;}
  };
  for(auto p:planes){
   float distance=Dot(q.startPos,p.normal)+Minimum(p.normal)-p.offset;
   float approach=Dot(delta,p.normal);
   if(distance<-.001f)hit(0,p.normal,p.ref,true);
   if(approach<-.000001f)hit((std::max)(0.f,-distance/approach),p.normal,p.ref,false);
  }
  for(auto b:boxes){
   assert(yaw==0);
   float near=0,far=1;Vec3 normal{};bool intersects=true,inside=true;
   for(int axis=0;axis<3;++axis){
    float low=(&b.lo.x)[axis]-(&hi.x)[axis],high=(&b.hi.x)[axis]-(&lo.x)[axis];
    float from=(&q.startPos.x)[axis],step=(&delta.x)[axis];
    inside=inside&&from>low+.001f&&from<high-.001f;
    if(std::fabs(step)<.000001f){if(from<=low||from>=high)intersects=false;continue;}
    float a=(low-from)/step,z=(high-from)/step;float sign=-1;
    if(a>z){std::swap(a,z);sign=1;}
    if(a>=near){near=a;normal={};(&normal.x)[axis]=sign;}
    far=(std::min)(far,z);if(near>far)intersects=false;
   }
   if(intersects&&Length(normal)>.5f)hit(near,normal,b.ref,inside);
  }
 }
};

static Params Settings(){Params p;p.hoverbikeFlow=p.hoverbikeContact=true;p.maxPlanarSpeed=24;p.planarAccel=13;return p;}
static Snapshot Body(){Snapshot s;s.hasBody=true;s.powered=true;s.proxyRefID=123;s.tokens={1,1,1,1,1};s.position={0,0,8.7f};return s;}
static Ride::Report Resolve(World& world,Snapshot& snap,Command& cmd,CastResult ahead={},Ride::State* existing=nullptr){
 Ride::State local;auto& state=existing?*existing:local;
 unsigned before=world.calls;
 auto report=Ride::Resolve(state,snap,ahead,Settings(),cmd,1.f/75,std::ref(world));
 assert(report.casts<=Ride::kCastReserve&&world.calls-before==report.casts);
 return report;
}
static void Contacts(){
 Snapshot s=Body();s.requestedYawRate=.8f;
 World wall;wall.planes.push_back({{-1,0,0},-101,11});
 Command c;c.mode=kCruise;c.linearVelocity={8,12,2};c.yawRate=.8f;
 auto report=Resolve(wall,s,c);assert(report.slide&&!report.blocked);
 assert(c.linearVelocity.x==0&&c.linearVelocity.y==12&&c.linearVelocity.z==2&&c.yawRate==.8f);
 s.position.x=2;c.linearVelocity={-6,3,2};report=Resolve(wall,s,c);
 assert(!report.blocked&&c.linearVelocity.x==-6&&c.yawRate==.8f);
 World corner=wall;corner.planes.push_back({{0,-1,0},-49.3f,12});s.position.x=0;
 c.linearVelocity={8,12,4};report=Resolve(corner,s,c);
 assert(!report.blocked&&c.linearVelocity.x==0&&c.linearVelocity.y==0&&c.linearVelocity.z==4);
 corner.planes.push_back({{0,0,-1},-142.6f,13});c.linearVelocity={8,12,4};
 report=Resolve(corner,s,c);assert(report.blocked&&c.linearVelocity.x==0&&c.linearVelocity.y==0
  &&std::fabs(c.linearVelocity.z-Settings().gravityComp/75)<.00001f&&c.yawRate==.8f);
 World diagonal;diagonal.yaw=.785398163f;
 Vec3 side={-.70710678f,.70710678f,0};
 diagonal.planes={ {side,-50,1}, {{-side.x,-side.y,0},-50,2} };
 c.linearVelocity={14,14,0};report=Resolve(diagonal,s,c);
 assert(!report.blocked&&c.linearVelocity.x==14&&c.linearVelocity.y==14);
 puts("PASS tight diagonal corridor, wall glide, reverse out of overlap, corner lift escape and genuine ceiling block preserve steering");
}
static void Slopes(){
 for(float hz:{30.f,60.f,75.f,144.f})for(float degrees:{20.f,33.f,45.f,60.f})for(float launch:{0.f,12.f}){
  World w;float angle=degrees*.0174532925f;
  Vec3 n={-std::sin(angle),0,std::cos(angle)};w.planes.push_back({n,0,1});
  Snapshot s=Body();s.position.z=(32-w.Minimum(n))/n.z;
  s.velocity={launch,0,launch*std::tan(angle)};s.requestedVelocity={12,0,0};
  Ride::State ride;FlightPlanner::State flight;Params p=Settings();float dt=1/hz;
  float start=s.position.x;unsigned blocked=0;
  for(unsigned f=0;f<unsigned(hz*3);++f){
   BeginFrame(flight,p,s,2);
   for(unsigned i=0;i<flight.requestCount;++i){CastResult r;w(flight.requests[i],r);ConsumeResult(flight,p,i,r);}
   auto cmd=Ride::Prepare(ride,flight,p,dt);
   auto result=Ride::Resolve(ride,s,flight.safetyHit,p,cmd,dt,std::ref(w));blocked+=result.blocked;
   assert(result.casts<=Ride::kCastReserve&&cmd.yawRate==0);
   s.velocity=cmd.linearVelocity;s.velocity.z-=p.gravityComp*dt;
   s.position.x+=s.velocity.x*dt*70;s.position.z+=s.velocity.z*dt*70;
   if(Dot(s.position,n)+w.Minimum(n)<=-1.f)fprintf(stderr,"slope failed hz %.0f angle %.0f launch %.0f frame %u distance %.3f pos %.2f/%.2f vel %.3f/%.3f gap %.2f casts %u block %d slide %d\n",hz,degrees,launch,f,Dot(s.position,n)+w.Minimum(n),s.position.x,s.position.z,s.velocity.x,s.velocity.z,flight.supportGap,result.casts,result.blocked,result.slide);
   assert(Dot(s.position,n)+w.Minimum(n)>-1.f);
  }
  assert(blocked==0&&s.position.x-start>(launch>0?2200:1400)&&s.position.z>100);
 }
 puts("PASS 20/33/45/60 degree slopes retain progress and hull clearance at 30/60/75/144 Hz");
}
static void Steps(){
 for(float hz:{30.f,60.f,75.f,144.f}){
  World w;w.planes.push_back({{0,0,1},0,1});
  w.boxes.push_back({{350,-500,0},{550,500,32},2});
  w.boxes.push_back({{550,-500,0},{750,500,64},3});
  w.boxes.push_back({{750,-500,0},{1050,500,96},4});
  Snapshot s=Body();s.velocity={8,0,0};s.requestedVelocity={8,0,0};
  Ride::State ride;FlightPlanner::State flight;auto p=Settings();float dt=1/hz;
  unsigned steps=0,blocked=0;
  for(unsigned frame=0;frame<unsigned(hz*4);++frame){
   BeginFrame(flight,p,s,2);
   for(unsigned i=0;i<flight.requestCount;++i){CastResult r;w(flight.requests[i],r);ConsumeResult(flight,p,i,r);}
   auto cmd=Ride::Prepare(ride,flight,p,dt);
   auto report=Ride::Resolve(ride,s,flight.safetyHit,p,cmd,dt,std::ref(w));steps+=report.step;blocked+=report.blocked;
   s.velocity=cmd.linearVelocity;s.velocity.z-=p.gravityComp*dt;
   s.position.x+=s.velocity.x*dt*70;s.position.z+=s.velocity.z*dt*70;
   for(auto box:w.boxes)if(s.position.x+w.hi.x>box.lo.x&&s.position.x+w.lo.x<box.hi.x)
    assert(s.position.z+w.lo.z>=box.hi.z-1);
  }
  printf("steps %.0fHz progress %.1f assists %u blocks %u\n",hz,s.position.x,steps,blocked);
  assert(s.position.x>1300&&steps>0&&blocked==0);
 }
 puts("PASS successive 32-unit kerbs climb without input tricks or hull penetration");
}
static void Guards(){
 auto s=Body();auto p=Settings();FlightPlanner::State flight;Ride::State ride;
 s.requestedVelocity={12,0,0};BeginFrame(flight,p,s,2);
 flight.plan.valid=true;flight.plan.speedCap=0;flight.ladderExhausted=true;
 auto c=Ride::Prepare(ride,flight,p,.016f);assert(c.linearVelocity.x>0&&c.speedCap==24&&!flight.plan.valid);
 ride.stepZ=300;ride.stepTime=.5f;s.tokens.world++;
 BeginFrame(flight,p,s,2);Ride::Prepare(ride,flight,p,.016f);assert(ride.stepTime==0);
 ride.stepTime=.5f;s.verticalCommand=-5;
 BeginFrame(flight,p,s,2);Ride::Prepare(ride,flight,p,.016f);assert(ride.stepTime==0);
 for(int failure=0;failure<3;++failure){
  c.linearVelocity={5,7,2};c.yawRate=.8f;
  auto report=Ride::Resolve(ride,s,{},p,c,.016f,[&](const CastRequest&,CastResult& r){
   r.valid=failure!=0;
   if(failure==1){r.hasObstruction=true;r.obstructionNormal.x=std::numeric_limits<float>::quiet_NaN();}
   if(failure==2)r.rejectMask=FlightShell::kReject_NonFinite;
  });
  assert(report.invalid&&report.blocked&&c.linearVelocity.x==0&&c.linearVelocity.y==0
   &&std::fabs(c.linearVelocity.z-p.gravityComp*.016f)<.00001f&&c.yawRate==.8f);
 }
 for(unsigned count:{1u,2u,9u})for(unsigned landing:{0u,4u}){
  FlightScheduler sched;SessionNeed needs[kMaxSessions];SessionGrant grants[kMaxSessions];
  for(unsigned i=0;i<count;++i){needs[i].key=i+1;needs[i].supportDue=true;needs[i].candidateReserve=i?4:0;}
  unsigned supports[kMaxSessions]{};
  for(unsigned frame=0;frame<100;++frame){
   unsigned reserve=Ride::CastBudget(count,landing);
   assert(reserve>=2);
   SchedulerPlan(sched,needs,count,grants,reserve+landing);
   unsigned total=reserve+landing;
   for(unsigned i=0;i<count;++i){assert(grants[i].admitted);total+=grants[i].tokens;supports[i]+=grants[i].tokens>=2;}
   assert(total<=kFrameCastCeiling);
  }
  for(unsigned i=0;i<count;++i)assert(supports[i]>0);
 }
 puts("PASS stale route cannot cap speed, world/manual-descent reset, malformed query fail-safe, all nine safety grants and rotating support");
}
static void Adversarial(){
 auto s=Body();auto p=Settings();
 for(int scenario=0;scenario<4;++scenario){
  World w;w.planes.push_back({{0,0,1},0,1});
  w.boxes.push_back({{101,-500,0},{300,500,scenario==0?300.f:32.f},2});
  if(scenario==1)w.planes.push_back({{0,0,-1},-190,3});
  s.powered=scenario!=2;s.parking=scenario==3;
  auto q=Ride::Request(s.position,{s.position.x+100,s.position.y,s.position.z});
  CastResult ahead;w(q,ahead);
  Ride::State ride;Command c;c.mode=kCruise;c.yawRate=.5f;c.linearVelocity={8,0,.2f};
  auto result=Resolve(w,s,c,ahead,&ride);
  assert(!result.step&&ride.stepTime==0&&c.yawRate==.5f);
 }
 s.powered=true;s.parking=false;
 for(unsigned budget=1;budget<=Ride::kCastReserve;++budget){
  Ride::State ride;Command c;c.mode=kCruise;c.yawRate=.5f;c.linearVelocity={8,12,2};
  unsigned calls=0;
  auto result=Ride::Resolve(ride,s,{},p,c,.016f,[&](const CastRequest&,CastResult& r){
   ++calls;r.valid=true;r.hasObstruction=true;r.obstructionNormal={-1,0,0};
  },budget);
  assert(result.casts==calls&&calls<=budget&&result.blocked&&c.linearVelocity.x==0&&c.linearVelocity.y==0
   &&std::fabs(c.linearVelocity.z-p.gravityComp*.016f)<.00001f&&c.yawRate==.5f);
 }
 {
  Ride::State ride;Command c;c.mode=kCruise;c.yawRate=.5f;c.linearVelocity={8,0,2};
  CastResult traffic;traffic.valid=true;traffic.hasObstruction=traffic.trafficVeto=true;traffic.obstructionNormal={-1,0,0};
  unsigned calls=0;
  auto result=Ride::Resolve(ride,s,traffic,p,c,.016f,[&](const CastRequest& q,CastResult& r){
   ++calls;assert(q.startPos.z==s.position.z);r=traffic;
   if(q.endPos.x==q.startPos.x){r.hasObstruction=r.trafficVeto=false;}
  });
  assert(!result.step&&!result.blocked&&calls==2&&c.linearVelocity.x==0&&c.linearVelocity.z==2);
 }
 for(float dt:{.016f,.1f,.2f}){
  FlightPlanner::State flight;Ride::State ride;auto idle=Body();
  BeginFrame(flight,p,idle,2);flight.supportEverSeen=true;flight.supportAge=0;flight.supportGap=32;
  auto c=Ride::Prepare(ride,flight,p,dt);
  assert(std::fabs(c.linearVelocity.z-p.gravityComp*dt)<.0001f);
 }
 puts("PASS tall walls, low ceilings, engine-off/parking, traffic, exhausted cast budgets and long-frame gravity compensation");
}
int main(){Contacts();Slopes();Steps();Guards();Adversarial();}
