"""Compile the production mounting policy and check physical allocation bounds."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
fixture = r'''
#include "dynamics/CarCrushMount.h"
#include "dynamics/DynamicsCore.h"
#include <cassert>
#include <cstdio>
#include <random>
using namespace CarCrushMount;

static Frame Ready()
{
 Frame frame;
 frame.mass=42000;frame.dt=1.f/60;frame.throttle=1;
 frame.powered=frame.freshContact=frame.supported=frame.rearSupport=true;
 frame.entry[0]=frame.entry[1]={true,1,0,21000};
 return frame;
}
static bool Close(double a,double b,double epsilon=.02)
{
 return std::fabs(a-b)<=epsilon;
}
static void Bound(const Frame& frame,const Command& command)
{
 double lift=double(command.lift[0])+command.lift[1];
 double used=lift+std::fabs(command.forward)+command.driveCredit;
 double epsilon=(std::max)(.001,double(command.budget)*.000001);
 assert(std::isfinite(used) && used<=command.budget+epsilon);
 assert(command.lift[0]>=0 && command.lift[1]>=0 && command.driveCredit>=0);
 assert(std::hypot(lift,double(command.forward))+command.driveCredit<=command.budget+epsilon);
 for(float value:command.lift) assert(value<=command.budget*.5+epsilon);
 if(command.forward) {
  assert(command.forward*frame.throttle>0);
  double direction=frame.throttle>0 ? 1 : -1;
  assert(frame.forwardSpeed*direction+std::fabs(command.forward)/frame.mass<=3.000001);
 }
}
int main()
{
 DrivingDynamics::Parameters p;
 DrivingDynamics::FrameInput input;input.engineOn=true;
 DrivingDynamics::State spun;spun.engineOmega=DrivingDynamics::RPMToOmega(4000);spun.clutch=1;spun.forward=3;
 DrivingDynamics::PrepareDrivetrain(spun,p,input,1.f/60);
 assert(spun.axleTorque>0);
 p.clutchCapacity=0;
 DrivingDynamics::PrepareDrivetrain(spun,p,input,1.f/60);
 assert(spun.axleTorque==0 && spun.driveTorque[2]==0 && spun.driveTorque[3]==0);
 std::puts("PASS: clutch limit cuts stored engine torque with throttle released");
 Frame frame=Ready();
 auto two=Allocate(frame);Bound(frame,two);
 assert(two.lift[0]>0 && two.lift[0]==two.lift[1] && two.forward==0);
 assert(Close(two.lift[0]+two.lift[1],two.budget));
 frame.entry[1].valid=false;
 auto one=Allocate(frame);Bound(frame,one);
 assert(one.lift[0]==two.lift[0] && one.lift[1]==0);
 frame.forwardBlend=1;
 auto combined=Allocate(frame);Bound(frame,combined);
 assert(combined.forward>0 && Close(combined.forward+combined.lift[0],combined.budget));
 frame.driveImpulse=combined.budget*.6f;
 auto credit=Allocate(frame);Bound(frame,credit);
 assert(Close(credit.driveCredit,frame.driveImpulse));
 assert(credit.lift[0]+credit.forward+credit.driveCredit<=credit.budget);
 frame.driveImpulse=combined.budget*2;
 auto exhausted=Allocate(frame);Bound(frame,exhausted);
 assert(exhausted.forward==0 && exhausted.lift[0]==0 && exhausted.driveCredit==exhausted.budget);
 frame.driveImpulse=-combined.budget;
 auto opposing=Allocate(frame);assert(opposing.driveCredit==0);

 double reference=0;
 for(unsigned fps:{30u,60u,120u}) {
  frame=Ready();frame.dt=1.f/fps;
  auto result=Allocate(frame);Bound(frame,result);
  double accumulated=(result.lift[0]+result.lift[1])*fps;
  if(reference)assert(Close(accumulated,reference,.1));
  reference=accumulated;
 }
 frame=Ready();frame.dt=1000;
 auto delayed=Allocate(frame);
 frame.dt=.05f;auto bounded=Allocate(frame);
 assert(delayed.budget==bounded.budget && delayed.lift[0]==bounded.lift[0]);
 frame.paused=true;assert(Allocate(frame).budget==0);
 frame.paused=false;frame.dt=1.f/60;
 assert(Allocate(frame).lift[0]==two.lift[0]);

 for(unsigned failure=0;failure<10;++failure) {
  frame=Ready();frame.forwardBlend=1;
  switch(failure) {
   case 0:frame.paused=true;break;
   case 1:frame.powered=false;break;
   case 2:frame.freshContact=false;break;
   case 3:frame.supported=false;break;
   case 4:frame.throttle=0;break;
   case 5:frame.brake=.001f;break;
   case 6:frame.dt=0;break;
   case 7:frame.mass=0;break;
   case 8:frame.forwardSpeed=-.11f;break;
   case 9:frame.lift=0;break;
  }
  auto result=Allocate(frame);assert(result.budget==0 && result.forward==0 && result.lift[0]==0);
 }
 for(unsigned gate=0;gate<6;++gate) {
  frame=Ready();frame.forwardBlend=1;
  switch(gate) {
   case 0:frame.rearSupport=false;break;
   case 1:frame.pitch=Limits{}.pitch;break;
   case 2:frame.roll=-Limits{}.roll;break;
   case 3:frame.angularSpeed=Limits{}.angularRate;break;
   case 4:frame.entry[0].verticalSpeed=frame.entry[1].verticalSpeed=1;break;
   case 5:frame.entry[0].valid=frame.entry[1].valid=false;break;
  }
  auto result=Allocate(frame);Bound(frame,result);
  assert(result.lift[0]==0 && result.lift[1]==0);
  assert(gate>=1 && gate<=3 ? result.forward==0 : result.forward>0);
 }
 for(float direction:{-1.f,1.f}) {
  frame=Ready();frame.throttle=direction;frame.forwardBlend=1;
  frame.pitch=-26.9f*kRadians;frame.roll=-14.4f*kRadians;frame.angularSpeed=.43f;
  auto unsafe=Allocate(frame);assert(!unsafe.forward && !unsafe.lift[0] && !unsafe.lift[1]);
  frame=Ready();frame.forwardBlend=1;frame.up=-1;
  assert(!Allocate(frame).forward && !Allocate(frame).lift[0]);
  frame=Ready();frame.forwardBlend=1;frame.pitch=23*kRadians;frame.pitchRate=10*kRadians;
  assert(!Allocate(frame).forward && !Allocate(frame).lift[0]);
  frame=Ready();frame.forwardBlend=1;frame.pitch=20*kRadians;
  auto faded=Allocate(frame);assert(faded.lift[0]>0 && faded.lift[0]<two.lift[0]);
 }
 for(float direction:{-1.f,1.f}) {
  frame=Ready();frame.throttle=direction;frame.forwardBlend=1;
  frame.entry[0].rise=frame.entry[1].rise=0;
  auto result=Allocate(frame);assert(result.forward*direction>0 && result.lift[0]==0);
  frame.forwardSpeed=2.99f*direction;
  result=Allocate(frame);Bound(frame,result);
  assert(result.forward*direction>0);
  frame.forwardSpeed=3*direction;assert(Allocate(frame).forward==0);
  frame.forwardSpeed=4*direction;assert(Allocate(frame).forward==0);
  frame.forwardSpeed=-1*direction;assert(Allocate(frame).budget==0);
  frame.forwardSpeed=0;frame.driveImpulse=100*direction;
  assert(Allocate(frame).driveCredit==100);
 }
 assert(EntryForwardBlend(.5f)==0 && EntryForwardBlend(.25f)==0 && EntryForwardBlend(0)==1);
 assert(EntryForwardBlend(.125f)==.5f && EntryForwardBlend(-1)==1);
 frame=Ready();frame.entry[0].rise=frame.entry[1].rise=.001f;
 auto near=Allocate(frame);assert(Close(near.goal[0],.004f,.000001));
 assert(near.lift[0]<two.lift[0]);
 frame.entry[0].verticalSpeed=.01f;assert(Allocate(frame).lift[0]==0);

 float nan=std::numeric_limits<float>::quiet_NaN(),inf=std::numeric_limits<float>::infinity();
 for(float invalid:{nan,inf,-inf}) {
  for(unsigned field=0;field<13;++field) {
   frame=Ready();
   float* fields[]={&frame.mass,&frame.dt,&frame.throttle,&frame.brake,&frame.lift,&frame.forwardSpeed,
    &frame.driveImpulse,&frame.pitch,&frame.roll,&frame.angularSpeed,&frame.forwardBlend,
    &frame.entry[0].rise,&frame.entry[0].effectiveMass};
   *fields[field]=invalid;
   auto result=Allocate(frame);Bound(frame,result);
   if(field<11)assert(result.budget==0);else assert(result.lift[0]==0);
  }
  assert(ScaleCorrection({invalid,0,0},{1,0,0},1)==0);
  assert(ScalePointVelocity(invalid,1,1)==0);
  assert(EntryForwardBlend(invalid)==0);
 }
 assert(ScalePointVelocity(0,2,1)==.5f);
 assert(ScalePointVelocity(1,1,1)==0 && ScalePointVelocity(2,-1,1)==0);
 assert(ScalePointVelocity(0,-1,1)==1);
 assert(ScaleCorrection({},{2,0,0},1)==.5f);
 assert(ScaleCorrection({.5f,0,0},{1,0,0},1)==.5f);
 assert(ScaleCorrection({1,0,0},{0,1,0},1)==0);
 assert(ScaleCorrection({},{},1)==1);

 std::mt19937 rng(1400525);
 std::uniform_real_distribution<float> unit(0,1),signedUnit(-1,1);
 for(unsigned iteration=0;iteration<30000;++iteration) {
  frame=Ready();frame.mass=1000+unit(rng)*100000;frame.dt=unit(rng)*.2f;
  frame.throttle=signedUnit(rng);frame.forwardSpeed=signedUnit(rng)*5;
  frame.forwardBlend=unit(rng);frame.driveImpulse=signedUnit(rng)*frame.mass;
  for(auto& point:frame.entry) {
   point.valid=unit(rng)>.25f;point.rise=unit(rng);
   point.effectiveMass=frame.mass*unit(rng);point.verticalSpeed=signedUnit(rng)*2;
  }
  Bound(frame,Allocate(frame));
  Vector current{signedUnit(rng)*.1f,signedUnit(rng)*.1f,signedUnit(rng)*.1f};
  Vector delta{signedUnit(rng)*2,signedUnit(rng)*2,signedUnit(rng)*2};
  float scale=ScaleCorrection(current,delta,Limits{}.angularRate);
  assert(scale>=0 && scale<=1);
  double x=current.x+double(scale)*delta.x,y=current.y+double(scale)*delta.y,z=current.z+double(scale)*delta.z;
  assert(std::sqrt(x*x+y*y+z*z)<=Limits{}.angularRate+.000001);
 }
 std::puts("PASS: shared lift/drive budget, one-track cap, FPS/pause, reverse, entry/attitude/support gates, aggregate angular/point limits");
 frame=Ready();frame.entry[1]={};
 frame.entry[0]={true,.5f,0,5500};frame.entry[0].anchored=true;frame.entry[0].grip=450;
 auto tyre=AllocateTyres(frame);assert(tyre.lift[0]==0 && Close(tyre.accept[0],450,.01));
 frame.entry[0].drive=300;tyre=AllocateTyres(frame);assert(tyre.lift[0]==300 && Close(tyre.budget,300,.01));
 frame.entry[0].grip=10000;assert(Close(AllocateTyres(frame).accept[0],5500,.1));
 frame.entry[0].grip=450;frame.roll=Limits{}.roll*.8f;assert(Close(AllocateTyres(frame).accept[0],360,.1));
 frame.roll=Limits{}.roll;tyre=AllocateTyres(frame);assert(tyre.accept[0]==0 && tyre.lift[0]==300);
 frame.roll=-Limits{}.roll*2;frame.entry[0].rollTurn=1;assert(Close(AllocateTyres(frame).accept[0],450,.01));
 frame.entry[0].rollTurn=-1;assert(AllocateTyres(frame).accept[0]==0);
 frame.pitch=Limits{}.pitch*2;frame.entry[0].rollTurn=1;frame.entry[0].pitchTurn=-1;assert(Close(AllocateTyres(frame).accept[0],450,.01));
 frame.entry[0].pitchTurn=1;assert(AllocateTyres(frame).accept[0]==0);
 frame.pitch=0;frame.entry[0].pitchTurn=frame.entry[0].rollTurn=0;
 assert(ScaleLevelling(2,-1,1)==1 && ScaleLevelling(2,1,1)==0 && Close(ScaleLevelling(.5f,1,1),.5f,.0001));
 assert(ScaleLevelling(nan,-1,1)==0 && ScaleLevelling(0,-1,0)==0);
 frame.roll=0;frame.entry[0].verticalSpeed=Limits{}.verticalSpeed;tyre=AllocateTyres(frame);assert(!tyre.accept[0] && !tyre.lift[0] && tyre.budget==300);
 frame.entry[0].verticalSpeed=0;frame.entry[0].anchored=false;tyre=AllocateTyres(frame);assert(!tyre.accept[0] && !tyre.lift[0]);
 frame.entry[0].anchored=true;frame.entry[0].grip=0;assert(!AllocateTyres(frame).accept[0]);
 frame.entry[0].grip=nan;frame.entry[0].drive=nan;tyre=AllocateTyres(frame);assert(!tyre.accept[0] && !tyre.lift[0] && !tyre.budget);
 std::puts("PASS: a climbing tyre's face reacts only the lift the body takes, faded by attitude it worsens, none at the speed cap or unanchored");
}
'''

with TemporaryDirectory(prefix="car-crush-mount-") as directory:
    path = Path(directory)
    source = path / "test.cpp"
    source.write_text(fixture)
    executable = path / "test"
    subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                    "-I", str(root), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
