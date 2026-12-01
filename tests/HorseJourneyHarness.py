#!/usr/bin/env python3
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
TESTS = r'''
#include "drivables/HorseJourney.h"
#include <cassert>
#include <cstdio>
#include <limits>
using namespace Drivables::HorseJourney;
using HorseAffinityPolicy::kSecond;
unsigned checks = 0;
void Check(bool value) { ++checks; assert(value); }
HorseAffinityTravel::Sample sample;
Arrival mounted{1,true,false,false,false,false,false};
Arrival down{1,false,true,true,true,true,true};
constexpr Clock step = kSecond / 4;
void Fresh() {
 Reset();
 sample = {1,2,3,0,0,100,60,600,true,true,false};
 mounted = {1,true,false,false,false,false,false};
 down = {1,false,true,true,true,true,true};
}
void Tick(Clock dt=step,bool move=true) {
 if(move)sample.x += sample.speed * double(dt) / kSecond;
 Travel(sample,dt);
}
void Ride(Clock duration=30*kSecond) {
 Travel(sample,step);
 while(duration) { auto dt=(std::min)(step,duration); Tick(dt); duration-=dt; }
}
void BeginArrival() { Check(!Observe(down,step)); Check(Get(1).pending); }
bool Wait(Clock duration) {
 bool seen=false;
 while(duration) { auto dt=(std::min)(step,duration); seen=Observe(down,dt)||seen; duration-=dt; }
 return seen;
}
int main() {
 Fresh(); Check(!Pending(1)); Check(!Observe(down,step)); Check(!Pending(1));
 Fresh(); Ride(29*kSecond); Check(!Pending(1)); Check(!Observe(down,step)); Check(!Wait(10*kSecond));
 Fresh(); Ride(30*kSecond-1); Check(!Pending(1)); Tick(1);
 Check(Get(1).travelled==30*kSecond && Pending(1));
 BeginArrival(); Check(!Wait(kSecond)); Check(Wait(kSecond/2)); Check(!Pending(1));
 Check(!Wait(20*kSecond)); Check(Get(1).horse==0);
 Fresh(); Ride(120*kSecond); Check(Get(1).travelled==30*kSecond);
 Check(!Pending(2) && Get(2).horse==0);
 BeginArrival(); Check(Wait(2*kSecond));
 for(unsigned hz : {30u,60u,144u}) {
  Fresh(); Travel(sample,1); Clock previous=0;
  for(unsigned frame=1;frame<=35*hz;++frame) {
   Clock now=Clock(frame)*kSecond/hz;
   Tick(now-previous); previous=now;
   Check(!Observe(mounted,now-Clock(frame-1)*kSecond/hz));
  }
  Check(Get(1).travelled==30*kSecond && Pending(1));
  BeginArrival(); Clock age=0; unsigned count=0;
  for(unsigned frame=1;frame<=10*hz;++frame) {
   Clock now=Clock(frame)*kSecond/hz;
   if(Observe(down,now-age)) { ++count; Check(now>=1500000 && now<=1500000+kSecond/hz+1); }
   age=now;
  }
  Check(count==1);
 }
 for(unsigned fault=0;fault<15;++fault) {
  Fresh();
  if(fault==0)sample.safe=false;
  if(fault==1)sample.intent=false;
  if(fault==2)sample.root=0;
  if(fault==3)sample.cell=0;
  if(fault==4)sample.speed=0;
  if(fault==5)sample.speed=std::numeric_limits<float>::quiet_NaN();
  if(fault==6)sample.speed=std::numeric_limits<float>::infinity();
  if(fault==7)sample.walkCap=0;
  if(fault==8)sample.walkCap=std::numeric_limits<float>::quiet_NaN();
  if(fault==9)sample.topSpeed=0;
  if(fault==10)sample.topSpeed=std::numeric_limits<float>::infinity();
  if(fault==11)sample.x=std::numeric_limits<double>::quiet_NaN();
  if(fault==12)sample.discontinuity=true;
  for(unsigned i=0;i<400;++i) {
   if(fault==14)sample.x+=10000;
   Tick(step,fault!=13);
  }
  Check(Get(1).travelled==0 && !Pending(1));
  Check(!Observe(down,step) && !Wait(10*kSecond));
 }
 Fresh(); Travel(sample,step);
 for(unsigned i=0;i<200;++i) { sample.x+=3.75; Travel(sample,step); }
 Check(Get(1).travelled==25*kSecond && !Pending(1));
 Fresh(); Ride(15*kSecond); auto earned=Get(1).travelled;
 for(unsigned i=0;i<8;++i)Travel({},step);
 Check(!Pending(1) && Get(1).travelled==earned && Get(1).riding);
 sample.x+=10000; Travel(sample,step); Check(Get(1).travelled==earned);
 Ride(16*kSecond); Check(Pending(1));
 for(unsigned i=0;i<40;++i)Travel({},step);
 Check(Pending(1) && !Get(1).pending); BeginArrival(); Check(Wait(2*kSecond));
 Fresh(); Ride(15*kSecond); earned=Get(1).travelled;
 sample.discontinuity=true; Tick(); sample.discontinuity=false; Tick();
 Check(Get(1).travelled==earned); Tick(); Check(Get(1).travelled==earned+step);
 earned=Get(1).travelled; sample.cell=22; Tick(); Check(Get(1).travelled==earned);
 sample.root=23; Tick(); Check(Get(1).travelled==earned);
 Tick(); Check(Get(1).travelled==earned+step);
 for(unsigned fault=0;fault<3;++fault) {
  Fresh(); Ride(15*kSecond); earned=Get(1).travelled;
  if(fault==0)sample.speed=std::numeric_limits<float>::quiet_NaN();
  if(fault==1)sample.walkCap=0;
  if(fault==2)sample.topSpeed=std::numeric_limits<float>::infinity();
  Travel(sample,step); sample.speed=100;sample.walkCap=60;sample.topSpeed=600;
  Tick(); Check(Get(1).travelled==earned); Tick(); Check(Get(1).travelled==earned+step);
 }
 for(unsigned fault=0;fault<3;++fault) {
  Fresh(); Ride();
  if(fault==0)down.safe=false;
  if(fault==1)down.nearby=false;
  if(fault==2)down.eligible=false;
  Check(!Observe(down,step)); down.safe=down.nearby=down.eligible=true;
  Check(!Wait(10*kSecond) && !Pending(1));
 }
 for(unsigned fault=0;fault<4;++fault) {
  Fresh(); Ride(); BeginArrival(); Check(!Wait(kSecond));
  if(fault==0)down.safe=false;
  if(fault==1)down.nearby=false;
  if(fault==2)down.eligible=false;
  if(fault==3)down.dismounted=false;
  Check(!Observe(down,step)); down.safe=down.nearby=down.eligible=down.dismounted=true;
  Check(!Wait(10*kSecond) && !Pending(1));
 }
 Fresh(); Ride(); BeginArrival(); down.settled=false;
 Check(!Wait(7*kSecond)); down.settled=true; Check(!Wait(2*kSecond) && !Pending(1));
 Fresh(); Ride(); BeginArrival(); Check(!Wait(kSecond));
 down.settled=false; Check(!Observe(down,step)); down.settled=true;
 Check(!Wait(kSecond)); Check(Wait(kSecond/2));
 Fresh(); Ride(); Pause(); Pause(); Check(!Pending(1) && Get(1).paused);
 Check(!Observe(down,step)); Check(!Wait(10*kSecond));
 Fresh(); Ride(15*kSecond); Pause(); earned=Get(1).travelled;
 sample.x+=10000; Tick(); Check(Get(1).travelled==earned && Get(1).paused);
 Check(!Observe(mounted,step)); Ride(16*kSecond); Check(Pending(1));
 BeginArrival(); Check(Wait(2*kSecond));
 Fresh(); Ride(); BeginArrival(); Pause(); Check(!Pending(1)); Check(!Wait(10*kSecond));
 for(Clock invalid : {Clock(0), kSecond+1, (std::numeric_limits<Clock>::max)()}) {
  Fresh(); Ride(); Travel(sample,invalid); Check(!Pending(1));
  Check(!Observe(down,step)); Check(!Wait(10*kSecond));
  Fresh(); Ride(); BeginArrival(); Check(!Observe(down,invalid));
  Check(!Wait(10*kSecond));
 }
 Fresh(); Ride(); BeginArrival(); Check(!Wait(kSecond));
 Check(!Observe(mounted,step)); Check(!Pending(1) && Get(1).travelled==0);
 Check(!Observe(down,step)); Check(!Wait(10*kSecond));
 Fresh(); Ride(); BeginArrival(); Travel(sample,step);
 Check(!Pending(1) && Get(1).riding && Get(1).travelled==0);
 Fresh(); Ride(); sample.horse=2; Ride(kSecond); Check(!Pending(1) && !Pending(2));
 Check(Get(2).travelled==kSecond); sample.horse=1; Tick(); Check(Get(1).travelled==0);
 Fresh(); Ride(); Arrival other=down;other.horse=2;
 Check(!Observe(other,step) && !Pending(1)); Check(!Wait(10*kSecond));
 Fresh(); Ride(); Reset(); Check(!Pending(1) && Get(1).horse==0 && !Wait(10*kSecond));
 Fresh(); Ride(); BeginArrival(); Reset(); Check(!Pending(1) && !Wait(10*kSecond));
 Fresh(); Ride(); down.mounted=true; Check(!Observe(down,step)); down.mounted=false;
 Check(!Wait(10*kSecond));
 Fresh(); Ride(); down.horse=0; Check(!Observe(down,step));down.horse=1;
 Check(!Wait(10*kSecond));
 std::printf("horse journey production: %u checks passed\n",checks);
}
'''

with TemporaryDirectory(prefix='horse-journey-') as temp:
    source = Path(temp) / 'test.cpp'
    source.write_text(TESTS)
    for name, flags in [('release', ['-O2']),
                        ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
        output = Path(temp) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-Wall', '-Wextra', '-Werror',
                        '-I', str(ROOT), str(source), str(ROOT / 'drivables/HorseJourney.cpp'),
                        '-o', str(output)], check=True)
        subprocess.run([str(output)], check=True)
