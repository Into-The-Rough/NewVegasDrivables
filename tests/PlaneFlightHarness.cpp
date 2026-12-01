#include "PlaneFlightSim.h"
int main() {
 for(float dt:{1.0f/30,1.0f/60,1.0f/120})for(unsigned mask:{1u,2u,3u}) {
  Sim damaged;damaged.position.z=500;damaged.velocity={45,0,0};damaged.s.grounded=false;
  damaged.s.spool=1;damaged.s.throttle=1;damaged.s.gear=0;damaged.s.gearDown=false;
  for(unsigned side=0;side<2;++side)if(mask&(1u<<side))damaged.wings[side]=.28f;
  for(int i=0;i<int(6/dt);++i) {
   damaged.Step(dt,i*dt,0,0,true);
   if(i==int(.5f/dt)&&mask!=3)assert(damaged.l.z*(mask==1?-1:1)>.1f);
  }
  std::printf("wing loss dt %.4f mask %u altitude %.1f sink %.1f\n",dt,mask,damaged.position.z,damaged.velocity.z);
  assert(damaged.position.z<480&&damaged.velocity.z< -5);
 }
 float prior=0;
 for(float dt:{1.0f/30,1.0f/60,1.0f/120}) {
  Sim sim;Pilot pilot;
  int strokeStart=int(9/dt),strokeEnd=int(9.25f/dt);
  for(int i=0;i<int(35/dt);i++) {
   float up=i>=strokeStart&&i<strokeEnd?.15f/(strokeEnd-strokeStart):0;
   Mouse(pilot,0,up,false,dt);
   sim.Step(dt,i*dt,pilot.pitch,pilot.turn,true);
  }
  std::printf("dt %.4f takeoff %.2fs x %.0fm altitude %.1fm speed %.1f\n",dt,sim.takeoff,sim.position.x,sim.position.z,sim.s.airspeed);
  assert(sim.takeoff>5&&sim.takeoff<25);assert(sim.position.z>100&&sim.s.airspeed>25&&sim.velocity.z>5);
  if(prior)assert(std::fabs(prior-sim.position.z)<4);prior=sim.position.z;
  float climbNose=std::asin(sim.f.z);
  for(int i=0;i<int(2/dt);i++) {
   Mouse(pilot,.5f,-.5f,true,dt);
   sim.Step(dt,35+i*dt,pilot.pitch,pilot.turn,true);
  }
  assert(sim.velocity.z>5&&std::asin(sim.f.z)>climbNose-.02f);
  int lowerFrames=int(.25f/dt);
  for(int i=0;i<int(10/dt);i++) {
   Mouse(pilot,0,i<lowerFrames?-.25f/lowerFrames:0,false,dt);
   sim.Step(dt,37+i*dt,pilot.pitch,pilot.turn,true);
  }
  assert(std::asin(sim.f.z)<climbNose-.2f&&sim.velocity.z<0);
  std::printf("mouse hold/free-look/down dt %.4f final nose %.1f climb %.1f\n",dt,std::asin(sim.f.z)*180/kPi,sim.velocity.z);
 }
 for(float dt:{1.0f/30,1.0f/60,1.0f/120})for(bool running:{false,true}) {
  Sim taxi;
  for(int i=0;i<int(5/dt);i++)taxi.Step(dt,i*dt,-.15f,0,true);
  assert(taxi.velocity.x>5);
  float start=taxi.position.x,reverseStart=0;bool stopped=false;
  for(int i=0;i<int(15/dt);i++) {
   float speed=taxi.Local(taxi.velocity).x;
   taxi.Step(dt,5+i*dt,-.15f,0,running,1,0);
   if(!stopped&&taxi.s.pushback) {assert(std::fabs(speed)<.15f);stopped=true;reverseStart=taxi.position.x;}
  }
  std::printf("pushback dt %.4f engine %u travel %.2fm speed %.3f\n",dt,running,taxi.position.x-start,taxi.velocity.x);
  assert(stopped&&taxi.s.throttle==0&&taxi.s.grounded&&taxi.s.pushback);
  assert(taxi.velocity.x< -1&&taxi.velocity.x> -1.6f&&taxi.position.x<reverseStart-10);
  taxi.Step(dt,20,-.15f,0,running,0,0);assert(!taxi.s.pushback);
  for(int i=0;i<int(5/dt);i++)taxi.Step(dt,20+i*dt,-.15f,0,true);
  assert(!taxi.s.pushback&&taxi.velocity.x>0);
 }
 for(float rudder:{-1.0f,1.0f}) {
  Sim reverse;
  for(int i=0;i<600;i++)reverse.Step(1.0f/60,i/60.0f,0,0,false,1,0,rudder);
  assert(reverse.s.pushback&&reverse.f.y*rudder>.1f);
 }
 Sim turn;turn.position.z=150;turn.velocity={50,0,0};turn.s.grounded=false;turn.s.spool=1;turn.s.gearDown=false;
 for(int i=0;i<600;i++)turn.Step(1.0f/60,i/60.0f,.15f,.7f,true);
 assert(turn.position.y< -30&&turn.l.z>.25f);
 for(int i=0;i<600;i++)turn.Step(1.0f/60,10+i/60.0f,0,0,false,1);
 assert(std::fabs(turn.l.z)<.1f&&turn.velocity.z<0&&turn.s.airspeed>20);
 Sim land;land.position.z=60;land.velocity={30,0,-1};land.s.grounded=false;land.takeoff=.01f;land.s.flaps=1;
 bool stopped=false;
 for(int i=0;i<3600;i++) {
  if(land.s.grounded&&std::fabs(land.Local(land.velocity).x)<.2f)stopped=true;
  land.Step(1.0f/60,i/60.0f,.2f,0,false,land.s.grounded&&!stopped?1:0);
 }
 std::printf("landing %.2fs height %.3f speed %.3f\n",land.landing,land.position.z,land.velocity.x);
 assert(land.landing>5&&land.landing<50&&land.s.grounded&&std::fabs(land.velocity.x)<.2f);
 std::puts("takeoff, S braking/pushback, reverse steering, forward restart, banked turn, glide and landing passed");
 return 0;
}
