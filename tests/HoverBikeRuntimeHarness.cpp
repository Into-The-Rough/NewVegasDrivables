#include "../drivables/PlanarMotionRuntime.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

namespace Drivables
{
 bool HkActive() { return false; }
 void HkApplyDriveDeltas(float,float,float,float,float,float,float) { assert(false); }
}

int main()
{
 using namespace Drivables;
 for (float hz : {30.f,60.f,75.f,144.f}) {
  Config config;
  config.hoverBike = config.motorcycle = config.hoverRigidFlight = 1;
  config.topSpeed = 1680; config.reverseMax = 350; config.maxForceX = 7.5f;
  config.power = .19f; config.boostPower = .23f;
  PlanarMotionRuntime::State state;
  DrivingDynamics::State dynamics;
  HopperDynamics::State hopper;
  HoverDynamics::State hover;
  PlanarMotionRuntime::Motion motion{};
  bool flight = true, airborne = true, rollover = false;
  PlanarMotionRuntime::Command input{1/hz,1,0,0,0,2,false,true,flight,airborne,rollover};
  for (int i=0;i<int(hz);++i)
   motion = PlanarMotionRuntime::Advance(state,dynamics,hopper,hover,config,motion,motion,input);
  assert(std::fabs(motion.forward - 12.86803f) < .0001f);
  input.brake = 1;
  float before = motion.forward;
  motion = PlanarMotionRuntime::Advance(state,dynamics,hopper,hover,config,motion,motion,input);
  assert(std::fabs(before-motion.forward-7.5f*3.5f/hz)<.0001f);
  input.brake=0;input.boost=true;
  motion={};
  motion=PlanarMotionRuntime::Advance(state,dynamics,hopper,hover,config,motion,motion,input);
  assert(std::fabs(motion.forward-13*(1+3*(.23f/.19f-1))/hz)<.0001f);
 }
 puts("PASS production runtime launch, brake priority and single boost gain at 30/60/75/144 Hz");
}
