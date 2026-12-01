#define main FleetCalibrationMain
#include "tests/FleetCalibration.cpp"
#undef main
#ifndef RACE_HEADER
#define RACE_HEADER "dynamics/RaceCore.h"
#define PLANNED_LINE
#endif
#include RACE_HEADER
#include <cassert>
#include <cstdio>
#include <cstring>
namespace R = RaceCore;
static R::Track route;
int main(int argc,char** argv) {
 assert(argc==3);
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
 for(const auto& profile:ReadProfiles(argv[2])) {
  if(profile.section!="Vehicle1" && profile.section!="Vehicle2" && profile.section!="Vehicle9" && profile.section!="Vehicle10")continue;
  Parameters p=BuildParameters(profile);
  for(unsigned seed=1;seed<=16;++seed) for(float dt:{.02f,.1f}) {
   R::Driver driver;uint32_t rng=seed*104729;driver.personality=R::Roll(rng);
   if(seed<=4) driver.personality={.5f,(float)((seed-1)%2),(float)((seed-1)/2),.5f};
   R::Car car;car.distance=-1800;car.topSpeed=Number(profile,"fTopSpeed")/70;
   car.wheelbase=(p.frontDistance+p.rearDistance)*70;car.halfWidth=p.halfTrack*70+20;
   car.halfLength=std::max(150.0f,car.wheelbase*.65f);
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
    input.steering=rack;input.throttle=cmd.throttle+cmd.reverse;input.driveDirection=cmd.reverse>0?-1:cmd.throttle>0?1:0;
    input.positivePowerAllowed=input.throttle>0;input.brake=cmd.brake;
    input.loadTargetLong=state.contactAccelerationLong;input.loadTargetLat=state.contactAccelerationLat;
    assert(StepFrame(state,p,input));
    car.p={state.positionX*70,state.positionY*70,0};car.heading=R::Angle(R::kPi/2-state.heading);car.speed=state.forward;car.slip=hypot(state.forward,state.left)>2 ? -atan2(state.left,state.forward) : 0;
    auto sample=R::Project(route,car.p,car.distance);car.distance=progress.distance=sample.distance;car.lateral=sample.lateral;
    float error=R::Angle(car.heading-std::atan2(sample.forward.x,sample.forward.y));
    float hullWidth=car.halfWidth*std::fabs(std::cos(error))+car.halfLength*std::fabs(std::sin(error));
    float hullLength=car.halfLength*std::fabs(std::cos(error))+car.halfWidth*std::fabs(std::sin(error));
    for(unsigned h=0;h<route.hazardCount;++h) {
     const auto& hazard=route.hazards[h];
     float along=R::Wrap(hazard.distance-car.distance+route.length*.5f,route.length)-route.length*.5f;
     if(std::fabs(along)>hazard.halfLength+hullLength+50)continue;
     if(std::fabs(car.lateral-hazard.lateral)<=hazard.halfWidth+hullWidth)std::fprintf(stderr,"hazard contact %s seed %u dt %.2f distance %.1f lateral %.1f hull %.1f hazard %.1f/%.1f\n",profile.section.c_str(),seed,dt,car.distance,car.lateral,hullWidth,hazard.distance,hazard.lateral);
     assert(std::fabs(car.lateral-hazard.lateral)>hazard.halfWidth+hullWidth);
    }
    time+=input.dt;maxError=std::max(maxError,sample.error);
    if(R::Advance(route,progress,before,car.p,2,time,input.dt))++gates;
   }
   printf("%s seed %u dt %.2f: %.1fs %u gates lateral %.1f recovery %u finished %u\n",profile.section.c_str(),seed,dt,time,gates,maxError,recovery,progress.finished);
   fflush(stdout);
   assert(progress.finished && gates==route.gateCount*2+1 && !recovery && maxError<route.halfWidth-100);
  }
 }
}
