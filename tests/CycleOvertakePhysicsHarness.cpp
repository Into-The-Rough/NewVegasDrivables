#define main FleetCalibrationMain
#include "tests/FleetCalibration.cpp"
#undef main
#include "dynamics/RaceCycle.h"
#include "tests/CycleTrafficAssertions.h"
#include <cassert>
namespace R=RaceCore;
static R::Track track;
static R::Car Rider(float distance,float lateral,float speed)
{
 R::Car c;c.cycle=c.present=true;c.allowDraft=c.allowContact=false;c.halfWidth=35;c.halfLength=56;
 c.wheelbase=86;c.topSpeed=690.f/70;c.braking=3;c.distance=distance;c.lateral=lateral;c.speed=speed;
 auto at=R::At(track,distance);c.p=at.p+R::Point{at.forward.y,-at.forward.x,0}*lateral;
 c.heading=std::atan2(at.forward.x,at.forward.y);return c;
}
static void Crawl(const Parameters& p,float dt,float aggression,float speed,float lateral,bool gap=false,bool stopped=false)
{
 auto npc=Rider(stopped ? 9827 : 9000,lateral,stopped ? 0 : 6),player=Rider(10000,lateral,speed);npc.id=2;player.id=1;
 R::Driver driver;driver.personality={aggression,.5f,.5f,.5f};driver.lane=driver.laneTarget=lateral;
 State state;Reset(state,p);state.heading=R::kPi/2-npc.heading;
 state.positionX=npc.p.x/70;state.positionY=npc.p.y/70;state.forward=npc.speed;
 state.patch[0].wheelOmega=state.forward/p.wheelRadiusF;state.patch[2].wheelOmega=state.forward/p.wheelRadiusR;
 float time=0;bool passed=false;unsigned backs=0;bool wasBack=false;
 while(time<30){
  auto envelope=ResolveSteeringEnvelope(hypot(state.forward,state.left),.45f,.45f,8,25,1);
  npc.steerLock=SpeedSensitiveSteeringLimit(hypot(state.forward,state.left),p.frontDistance+p.rearDistance,envelope.lateralG,24,1.5f)*R::kPi/180;
  R::Car traffic[3]={player,Rider(player.distance,-100,speed),Rider(player.distance,185,speed)};
  traffic[1].id=3;traffic[2].id=4;
  auto command=R::Drive(track,driver,npc,traffic,dt,gap ? 3 : 1);assert(!command.recover);
  if(driver.backing&&!wasBack)++backs;wasBack=driver.backing;
  FrameInput input;input.dt=dt;input.integrate=input.drivetrain=input.engineOn=true;SetSupport(input,p,1.1f);
  auto preset=ResolveMotorcycleControlPreset(kHandlingBalanced);
  float intent=RaceCycle::SteeringIntent(state,p,-command.steer*npc.steerLock,envelope.lateralG,true,preset);
  input.steering=MotorcycleLowSpeedSteering(intent,preset);
  input.motorcycleRiderCommand=ShapeMotorcycleRiderIntent(intent,preset);input.motorcycleLateralG=envelope.lateralG;
  input.throttle=command.throttle+command.reverse;input.brake=command.brake;input.driveDirection=command.reverse>0?-1:input.throttle>0?1:0;input.positivePowerAllowed=input.throttle>0;
  input.loadTargetLong=state.contactAccelerationLong;input.loadTargetLat=state.contactAccelerationLat;
  auto params=p;RaceCycle::ApplyEffort(params,R::CycleEffort(driver.personality));assert(StepFrame(state,params,input));
  npc.p={state.positionX*70,state.positionY*70,0};npc.heading=R::Angle(R::kPi/2-state.heading);npc.speed=state.forward;
  auto sample=R::Project(track,npc.p,npc.distance);npc.distance=sample.distance;npc.lateral=sample.lateral;
  npc.slip=hypot(state.forward,state.left)>2 ? -atan2(state.left,state.forward) : 0;
  assert(sample.error<track.halfWidth-npc.halfWidth);
  player=Rider(player.distance+speed*70*dt,lateral,speed);player.id=1;
  assert(CycleTest::CycleBodiesSeparated(npc,player));
  float along=std::fabs(npc.distance-player.distance),side=std::fabs(npc.lateral-player.lateral);
  assert(along>npc.halfLength+player.halfLength || side>npc.halfWidth+player.halfWidth);
  if(gap)for(unsigned i=1;i<3;++i){
   if(std::fabs(npc.distance-traffic[i].distance)<=npc.halfLength+traffic[i].halfLength
    && std::fabs(npc.lateral-traffic[i].lateral)<=npc.halfWidth+traffic[i].halfWidth)
    fprintf(stderr,"gap overlap dt %.2f leader %.1f time %.2f npc %.1f lateral %.1f speed %.2f heading %.2f target %.1f other %.1f lateral %.1f tactic %u\n",dt,speed,time,npc.distance,npc.lateral,npc.speed,npc.heading,driver.laneTarget,traffic[i].distance,traffic[i].lateral,(unsigned)driver.tactic);
   assert(std::fabs(npc.distance-traffic[i].distance)>npc.halfLength+traffic[i].halfLength
    || std::fabs(npc.lateral-traffic[i].lateral)>npc.halfWidth+traffic[i].halfWidth);
  }
  time+=dt;
  if(npc.distance>player.distance+npc.halfLength+player.halfLength+180){passed=true;break;}
 }
 printf("crawl dt %.2f aggression %.1f leader %.1f line %.0f gap %u stopped %u: pass %.2fs speed %.2f backs %u\n",dt,aggression,speed,lateral,gap,stopped,time,npc.speed,backs);fflush(stdout);if(!passed)fprintf(stderr,"stalled distance %.1f/%.1f lateral %.1f/%.1f target %.1f steer %.2f heading %.2f tactic %u\n",npc.distance,player.distance,npc.lateral,player.lateral,driver.laneTarget,driver.lastSteer,npc.heading,(unsigned)driver.tactic);assert(passed);assert(stopped ? backs==1 : backs==0);
}
int main(int argc,char** argv)
{
 assert(argc==2);track.count=400;track.length=400000;track.halfWidth=420;
 for(unsigned i=0;i<track.count;++i){unsigned side=i/100;float along=(i%100)*1000.f;
  track.points[i]=side==0 ? R::Point{along,0,0} : side==1 ? R::Point{100000,along,0}
   : side==2 ? R::Point{100000-along,100000,0} : R::Point{0,100000-along,0};
 }
 bool found=false;
 for(const auto& profile:ReadProfiles(argv[1]))if(profile.section=="Vehicle3"){
  found=true;auto p=BuildParameters(profile);p.frontDistance=p.rearDistance=Number(profile,"fProbeFrontPosX")/70;
  p.wheelRadiusF=p.wheelRadiusR=Number(profile,"wheelRadiusUnitF")/70;
  for(float dt:{.02f,.1f})Crawl(p,dt,1,0,0,false,true);
  for(float dt:{.02f,.1f})for(float aggression:{0.f,.5f,1.f})for(float speed:{0.f,.3f,1.f})for(float lateral:{-121.f,0.f,121.f})Crawl(p,dt,aggression,speed,lateral);
  track.halfWidth=366;
  for(float dt:{.02f,.1f})for(float speed:{0.f,.3f,1.f})Crawl(p,dt,1,speed,0,true);
  track.halfWidth=420;
 }
 assert(found);puts("PASS 2 stopped, 54 open and 6 tight-gap production bicycle physics overtakes without sprint/catch-up, overlap, road exit or recovery");
}
