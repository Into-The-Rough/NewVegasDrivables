//offline bicycle steering and effort on the installed compact circuit
#define main FleetCalibrationMain
#include "tests/FleetCalibration.cpp"
#undef main
#ifndef RACE_HEADER
#define RACE_HEADER "dynamics/RaceCore.h"
#define PLANNED_LINE
#endif
#include RACE_HEADER
#include "dynamics/RaceCycle.h"
#include "tests/CycleTrafficAssertions.h"
#include <cassert>
#include <cstdio>
#include <cstring>
namespace R = RaceCore;
static R::Track route;
static void Pack(const Parameters& p,const Profile& profile,float dt,bool sprints=false,float catchup=0)
{
 R::Car cars[8];R::Driver drivers[8];R::Progress progress[8];State states[8];unsigned gates[8]{};
 RaceCycle::Energy energy[8];
 uint32_t rng=879321;float maxError=0,time=0;unsigned finished=0;
 for(unsigned i=0;i<8;++i){auto& c=cars[i];c.id=i+1;c.present=true;c.cycle=true;c.allowContact=false;c.topSpeed=R::Clamp(Number(profile,"fTopSpeed")/70,.5f,48);
  c.wheelbase=(p.frontDistance+p.rearDistance)*70;c.halfWidth=35;c.halfLength=std::max(50.f,c.wheelbase*.65f);c.braking=3;
  c.distance=-500.f-350.f*(i/2);auto at=R::At(route,c.distance);c.lateral=i%2 ? 110 : -110;
  c.p=at.p+R::Point{at.forward.y,-at.forward.x,0}*c.lateral;c.heading=atan2(at.forward.x,at.forward.y);
  auto& state=states[i];Reset(state,p);state.heading=R::kPi/2-c.heading;state.positionX=c.p.x/70;state.positionY=c.p.y/70;
  progress[i].distance=c.distance;drivers[i].personality=R::Roll(rng);drivers[i].lane=drivers[i].laneTarget=c.lateral;drivers[i].catchup=catchup;
 }
 while(finished<8&&time<1000){R::Car snapshot[8];std::copy(cars,cars+8,snapshot);
  for(unsigned i=0;i<8;++i){if(progress[i].finished)continue;auto& c=cars[i];auto& state=states[i];R::Car traffic[7];unsigned count=0;
   for(unsigned j=0;j<8;++j)if(i!=j&&!progress[j].finished)traffic[count++]=snapshot[j];
   auto envelope=ResolveSteeringEnvelope(hypot(state.forward,state.left),.45f,.45f,8,25,1);
   c.steerLock=SpeedSensitiveSteeringLimit(hypot(state.forward,state.left),p.frontDistance+p.rearDistance,envelope.lateralG,24,1.5f)*R::kPi/180;
   bool sprintRequest=sprints && time>3 && RaceCycle::CanSprint(energy[i],drivers[i].personality,false);
   auto paceCar=c;if(sprintRequest)paceCar.topSpeed*=RaceCycle::kSprintCadence;
   auto command=R::Drive(route,drivers[i],paceCar,traffic,dt,count);assert(!command.recover&&drivers[i].hitTime==0);
   auto before=c.p;FrameInput input;input.dt=dt;input.integrate=input.drivetrain=input.engineOn=true;SetSupport(input,p,1.1f);
   auto preset=ResolveMotorcycleControlPreset(kHandlingBalanced);
   float intent=RaceCycle::SteeringIntent(state,p,-command.steer*c.steerLock,envelope.lateralG,true,preset);
   input.steering=MotorcycleLowSpeedSteering(intent,preset);
   input.motorcycleRiderCommand=ShapeMotorcycleRiderIntent(intent,preset);input.motorcycleLateralG=envelope.lateralG;
   input.throttle=command.throttle+command.reverse;input.driveDirection=command.reverse>0?-1:input.throttle>0?1:0;
   input.positivePowerAllowed=input.throttle>0;input.brake=command.brake;input.loadTargetLong=state.contactAccelerationLong;input.loadTargetLat=state.contactAccelerationLat;
   for(float left=dt;left>.00001f;){input.dt=std::min(left,.02f);left-=input.dt;
    input.boost=sprints&&RaceCycle::StepEnergy(energy[i],drivers[i].personality,input.dt,input.throttle>0&&input.brake==0,sprintRequest,false);
    auto effort=p;RaceCycle::ApplyEffort(effort,R::CycleEffort(drivers[i].personality),input.boost,drivers[i].catchup);
    assert(StepFrame(state,effort,input));
   }
   c.p={state.positionX*70,state.positionY*70,0};c.heading=R::Angle(R::kPi/2-state.heading);c.speed=state.forward;
   c.slip=hypot(state.forward,state.left)>2 ? -atan2(state.left,state.forward) : 0;
   auto sample=R::Project(route,c.p,c.distance);c.distance=progress[i].distance=sample.distance;c.lateral=sample.lateral;
   maxError=std::max(maxError,sample.error);if(sample.error>=route.halfWidth-c.halfWidth){fprintf(stderr,"pack exit dt %.2f time %.2f rider %u d %.1f lateral %.1f speed %.2f steer %.2f heading %.2f target %.1f\n",dt,time,i,c.distance,c.lateral,c.speed,command.steer,c.heading,drivers[i].laneTarget);}
   assert(sample.error<route.halfWidth-c.halfWidth);
   float bodyAngle=R::Angle(c.heading-atan2(sample.forward.x,sample.forward.y));
   float bodyWidth=c.halfWidth*std::fabs(std::cos(bodyAngle))+c.halfLength*std::fabs(std::sin(bodyAngle));
   if(std::fabs(sample.lateral)+bodyWidth>=route.halfWidth)fprintf(stderr,"pack body exit sprint %u dt %.2f time %.2f rider %u d %.1f lateral %.1f width %.1f speed %.2f angle %.2f target %.1f room %.0f stop %u backing %u\n",sprints,dt,time,i,c.distance,c.lateral,bodyWidth,c.speed,bodyAngle,drivers[i].laneTarget,drivers[i].pathRoom,(unsigned)drivers[i].pathStop,drivers[i].backing);
   assert(std::fabs(sample.lateral)+bodyWidth<route.halfWidth);
   if(R::Advance(route,progress[i],before,c.p,5,time+dt,dt))++gates[i];
   if(progress[i].finished){++finished;c.present=c.racing=false;assert(gates[i]==41);}
  }
  for(unsigned i=0;i<8;++i)for(unsigned j=i+1;j<8;++j)if(!progress[i].finished && !progress[j].finished){
   if(!CycleTest::CycleBodiesSeparated(cars[i],cars[j]))fprintf(stderr,"pack overlap sprint %u dt %.2f t %.2f pair %u/%u d %.1f/%.1f lat %.1f/%.1f speed %.2f/%.2f target %.1f/%.1f tactic %u/%u\n",sprints,dt,time,i,j,cars[i].distance,cars[j].distance,cars[i].lateral,cars[j].lateral,cars[i].speed,cars[j].speed,drivers[i].laneTarget,drivers[j].laneTarget,(unsigned)drivers[i].tactic,(unsigned)drivers[j].tactic);
   assert(CycleTest::CycleBodiesSeparated(cars[i],cars[j]));
  }
  time+=dt;
 }
 printf("8-rider pack sprint %u catchup %.2f dt %.2f: %.1fs finished %u lateral %.1f\n",sprints,catchup,dt,time,finished,maxError);fflush(stdout);if(finished<8)for(unsigned i=0;i<8;++i)fprintf(stderr,"rider %u d %.1f lateral %.1f speed %.2f gates %u next %u heading %.2f tactic %u target %.1f\n",i,cars[i].distance,cars[i].lateral,cars[i].speed,gates[i],progress[i].next,cars[i].heading,(unsigned)drivers[i].tactic,drivers[i].laneTarget);assert(finished==8);
}
int main(int argc,char** argv) {
 bool sprintPacks=argc==4 && !std::strcmp(argv[3],"sprint-packs");
 bool catchupPacks=argc==4 && !std::strcmp(argv[3],"catchup-packs");
 assert(argc==3 || sprintPacks || catchupPacks);
 FILE* f=fopen(argv[1],"r");assert(f);char line[512];unsigned count;
 while(fgets(line,sizeof line,f)) {
  if(sscanf(line,"track %u %f %f",&count,&route.length,&route.halfWidth)==3)continue;
  if(!strncmp(line,"point ",6)) {auto& p=route.points[route.count++];assert(sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);}
  if(!strncmp(line,"gate ",5)) {auto& g=route.gates[route.gateCount++];assert(sscanf(line+5,"%f %f %f %f %f %f %f",&g.distance,&g.p.x,&g.p.y,&g.p.z,&g.forward.x,&g.forward.y,&g.halfWidth)==7);}
  if(!strncmp(line,"hazard ",7)) {assert(route.hazardCount<R::kMaxHazards);auto& h=route.hazards[route.hazardCount++];assert(sscanf(line+7,"%f %f %f %f",&h.distance,&h.lateral,&h.halfWidth,&h.halfLength)==4);assert(R::ValidHazard(route,h));}
 }
 fclose(f);
#ifdef PLANNED_LINE
 R::BuildLine(route);
#endif
 R::Car probe;probe.cycle=true;probe.halfWidth=35;
 for(unsigned i=0;i<route.count;++i){
  float d=route.length*i/route.count;
  auto a=R::At(route,d-700).forward,b=R::At(route,d+700).forward;
  float turn=a.x*b.y-a.y*b.x,offset=R::CycleLineOffset(route,d,probe);
  assert(offset*turn<=0 && std::fabs(offset)<=route.halfWidth-probe.halfWidth-R::kCycleRoadMargin);
 }
 assert(R::CycleEffort({0,0,0,0})==.96f && R::CycleEffort({1,1,1,1})==1.04f);
 auto carParams=DrivingDynamics::Parameters{};auto normalTorque=carParams.engineTorque;
 RaceCycle::ApplyEffort(carParams,1.5f);assert(carParams.engineTorque==normalTorque);
 carParams.bicycle=carParams.motorcycle=true;RaceCycle::ApplyEffort(carParams,1.5f);assert(carParams.engineTorque==normalTorque);
 unsigned runs=0;
 for(const auto& profile:ReadProfiles(argv[2])) {
  if(profile.section!="Vehicle3")continue;
  Parameters p=BuildParameters(profile);
  p.frontDistance=p.rearDistance=Number(profile,"fProbeFrontPosX")/70;
  p.wheelRadiusF=p.wheelRadiusR=Number(profile,"wheelRadiusUnitF")/70;
  assert(p.bicycle&&!p.motorcycle&&p.frontDistance>0);
  if(sprintPacks){Pack(p,profile,.02f,true);Pack(p,profile,.1f,true);return 0;}
  if(catchupPacks){for(float dt:{.02f,.1f})for(bool sprint:{false,true})Pack(p,profile,dt,sprint,R::kCatchupMax);return 0;}
  auto ordinary=RunDrive(p,1.1f,false,0,60);
  auto mild=p,strong=p;RaceCycle::ApplyEffort(mild,R::CycleEffort({0,0,0,0}));RaceCycle::ApplyEffort(strong,R::CycleEffort({1,1,1,1}));
  auto mildRun=RunDrive(mild,1.1f,false,0,60),strongRun=RunDrive(strong,1.1f,false,0,60);
  printf("straight normal %.2f mild %.2f strong %.2f m/s\n",ordinary.speed,mildRun.speed,strongRun.speed);
  auto sprint=p;RaceCycle::ApplyEffort(sprint,1,true);auto sprintRun=RunDrive(sprint,1.1f,true,0,60);
  printf("player sprint %.2f m/s\n",sprintRun.speed);
  assert(sprintRun.speed>strongRun.speed && mildRun.speed<ordinary.speed && strongRun.speed>ordinary.speed && !ordinary.bad && !mildRun.bad && !strongRun.bad);
  Pack(p,profile,.02f);Pack(p,profile,.1f);Pack(p,profile,.02f,true);Pack(p,profile,.1f,true);
  for(unsigned seed=1;seed<=8;++seed) for(float dt:{.02f,.1f}) {
   R::Driver driver;uint32_t rng=seed*104729;driver.personality=R::Roll(rng);
   if(seed<=4) driver.personality={.5f,(float)((seed-1)%2),(float)((seed-1)/2),.5f};
   R::Car car;car.distance=-500;car.cycle=true;car.allowContact=false;car.braking=3;car.topSpeed=R::Clamp(Number(profile,"fTopSpeed")/70,.5f,48);
   car.wheelbase=(p.frontDistance+p.rearDistance)*70;car.halfWidth=35;
   car.halfLength=std::max(50.0f,car.wheelbase*.65f);
   auto grid=R::At(route,car.distance);car.p=grid.p;car.heading=atan2(grid.forward.x,grid.forward.y);
   State state;Reset(state,p);state.heading=R::kPi/2-car.heading;state.positionX=car.p.x/70;state.positionY=car.p.y/70;
   FrameInput input;input.dt=dt;input.integrate=true;input.drivetrain=true;input.engineOn=true;
   SetSupport(input,p,Number(profile,"fGripHard",1.1f));
   R::Progress progress;progress.distance=car.distance;float time=0,maxError=0,rack=0;unsigned gates=0,recovery=0;
   while(!progress.finished && time<1000) {
    auto before=car.p;
    auto envelope=ResolveSteeringEnvelope(hypot(state.forward,state.left),Number(profile,"fSteerLateralG",.5),Number(profile,"fSteerHighSpeedG",.7),8,25,Number(profile,"fSteerHighSpeedRate",.2));
    car.steerLock=SpeedSensitiveSteeringLimit(hypot(state.forward,state.left),p.frontDistance+p.rearDistance,envelope.lateralG,Number(profile,"SteerMax",24),Number(profile,"SteerMin",1.5))*R::kPi/180;
    auto cmd=R::Drive(route,driver,car,nullptr,input.dt);recovery+=cmd.recover;
    rack+=(-cmd.steer*car.steerLock-rack)*std::min(1.f,12*input.dt);
    input.steering=rack;
    if(BalanceSteeringEnabled(p)){auto preset=ResolveMotorcycleControlPreset(Integer(profile,"iHandlingPreset",kHandlingBalanced));
     float intent=RaceCycle::SteeringIntent(state,p,-cmd.steer*car.steerLock,envelope.lateralG,true,preset);
     input.steering=MotorcycleLowSpeedSteering(intent,preset);
     input.motorcycleRiderCommand=ShapeMotorcycleRiderIntent(intent,preset);
     input.motorcycleLateralG=envelope.lateralG;}input.throttle=cmd.throttle+cmd.reverse;input.driveDirection=cmd.reverse>0?-1:cmd.throttle>0?1:0;
    input.positivePowerAllowed=input.throttle>0;input.brake=cmd.brake;
    input.loadTargetLong=state.contactAccelerationLong;input.loadTargetLat=state.contactAccelerationLat;
    auto effort=p;RaceCycle::ApplyEffort(effort,R::CycleEffort(driver.personality));
    for(float left=dt;left>.00001f;){input.dt=std::min(left,.02f);left-=input.dt;assert(StepFrame(state,effort,input));}
    input.dt=dt;
    car.p={state.positionX*70,state.positionY*70,0};car.heading=R::Angle(R::kPi/2-state.heading);car.speed=state.forward;car.slip=hypot(state.forward,state.left)>2 ? -atan2(state.left,state.forward) : 0;
    auto sample=R::Project(route,car.p,car.distance);car.distance=progress.distance=sample.distance;car.lateral=sample.lateral;
    float error=R::Angle(car.heading-std::atan2(sample.forward.x,sample.forward.y));
    float hullWidth=car.halfWidth*std::fabs(std::cos(error))+car.halfLength*std::fabs(std::sin(error));
    float hullLength=car.halfLength*std::fabs(std::cos(error))+car.halfWidth*std::fabs(std::sin(error));
    assert(std::fabs(sample.lateral)+hullWidth<route.halfWidth);
    for(unsigned h=0;h<route.hazardCount;++h) {
     const auto& hazard=route.hazards[h];
     float along=R::Wrap(hazard.distance-car.distance+route.length*.5f,route.length)-route.length*.5f;
     if(std::fabs(along)>hazard.halfLength+hullLength+50)continue;
     if(std::fabs(car.lateral-hazard.lateral)<=hazard.halfWidth+hullWidth)std::fprintf(stderr,"hazard contact %s seed %u dt %.2f distance %.1f lateral %.1f hull %.1f hazard %.1f/%.1f\n",profile.section.c_str(),seed,dt,car.distance,car.lateral,hullWidth,hazard.distance,hazard.lateral);
     assert(std::fabs(car.lateral-hazard.lateral)>hazard.halfWidth+hullWidth);
    }
    time+=input.dt;maxError=std::max(maxError,sample.error);
    if(R::Advance(route,progress,before,car.p,5,time,input.dt))++gates;
   }
   ++runs;printf("%s seed %u dt %.2f: %.1fs %u gates lateral %.1f recovery %u finished %u\n",profile.section.c_str(),seed,dt,time,gates,maxError,recovery,progress.finished);
   fflush(stdout);
   assert(progress.finished && gates==route.gateCount*5+1 && !recovery && maxError<route.halfWidth-50);
  }
 }
 assert(runs==16);
}
