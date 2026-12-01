#include "dynamics/RaceCycle.h"
#include "tests/CycleTrafficAssertions.h"
#include <cassert>
#include <cstdio>
using namespace DrivingDynamics;
int main()
{
 Parameters p;p.bicycle=p.balanceSteering=true;p.frontDistance=p.rearDistance=43.029f/70;
 for(unsigned profile:{kHandlingArcade,kHandlingBalanced,kHandlingSim})for(float speed:{0.f,.5f,1.5f,3.f,5.f,9.f}){
  auto preset=ResolveMotorcycleControlPreset(profile),nominal=preset;nominal.yawFeedback=nominal.sideslipFeedback=0;
  State state;state.forward=speed;state.yawRate=.7f;
  float lock=MotorcycleRiderControl(state,p,MotorcycleLowSpeedSteering(1,preset),1,.45f,true,nominal).steering;
  for(float fraction:{-.8f,-.2f,0.f,.2f,.8f}){
   float target=lock*fraction;
   float intent=RaceCycle::SteeringIntent(state,p,target,.45f,true,preset);
   auto result=MotorcycleRiderControl(state,p,MotorcycleLowSpeedSteering(intent,preset),ShapeMotorcycleRiderIntent(intent,preset),.45f,true,nominal);
   assert(std::fabs(result.steering-target)<.001f);
   state.yawRate+=2;
   assert(RaceCycle::SteeringIntent(state,p,target,.45f,true,preset)==intent);
  }
 }
 State state;state.forward=6;state.yawRate=2;auto preset=ResolveMotorcycleControlPreset(kHandlingBalanced);
 float intent=RaceCycle::SteeringIntent(state,p,.03f,.45f,true,preset);
 auto corrected=MotorcycleRiderControl(state,p,MotorcycleLowSpeedSteering(intent,preset),ShapeMotorcycleRiderIntent(intent,preset),.45f,true,preset);
 assert(corrected.steering<.03f && corrected.yawFeedback<0);
 RaceCore::Car a,b,before;a.p={0,0,0};a.halfWidth=35;a.halfLength=56;b=before=a;
 before.p={-300,0,0};b.p={300,0,0};
 assert(CycleTest::CycleBodiesSeparated(a,before)&&CycleTest::CycleBodiesSeparated(a,b));
 assert(!RaceCore::RouteSweepClear(a,b,a,before,10));
 b.p.y=before.p.y=300;assert(RaceCore::RouteSweepClear(a,b,a,before,10));
 puts("PASS steering angle delivery across crawl/balance/presets, retained yaw correction and traffic crossing between samples");
}
