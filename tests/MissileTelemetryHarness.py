#!/usr/bin/env python3
"""exercise guidance guards and copied telemetry using the production function bodies."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/ShipWeapons.cpp').read_text()

def section(first, last):
    start = source.index(first)
    return source[start:source.index(last, start)]

flight = section('\tstruct Flight\n', '\n\tstruct Capture\n')
space = section('\tstatic bool SameFlightSpace(', '\n\tbool TargetPoint(')
guide = section('\tstatic void Guide(', '\n\tstatic UInt32 __fastcall BeginCheckExplosion(')
telemetry = section('\tbool Telemetry(', '\n\tbool TakeImpactCue(')
selection = section('\tstatic Flight* SelectSlot(', '\n\tShot Fire(')
fixture = r'''
#include <cstdint>
#include <cstdio>
#include <limits>
#include "dynamics/MissilePrediction.h"
using UInt32 = uint32_t;
#include "drivables/ShipWeapons.h"
namespace ShipWeapons {
constexpr float kTurnRate = MissilePrediction::kTurnRate;
struct NiVector3 { float x=0,y=0,z=0; };
struct Actor { NiVector3 position; bool available=true; };
struct Projectile { NiVector3 position,rotation; void* parentCell=(void*)1; bool sameWorld=true; };
UInt32 s_thread=1, thread=1;
UInt32 GetCurrentThreadId() { return thread; }
int writes=0, refreshes=0, logs=0;
void Log(const char*,...) { ++logs; }
void ThisCall(UInt32 address, Projectile* p, float pitch, float roll, float yaw) {
 if (address!=0x575700 || roll!=0) std::abort();
 p->rotation={pitch,roll,yaw}; ++writes;
}
void ThisCall(UInt32 address, Projectile*, bool orient, bool gravity) {
 if (address!=0x9BF470 || !orient || gravity) std::abort();
 ++refreshes;
}
template<class T> T ThisCall(UInt32 address, Projectile* p, Actor*, bool allowDisabled, bool ignoreCell) {
 if (address!=0x5723B0 || allowDisabled || ignoreCell) std::abort();
 return p->sameWorld ? T(123) : std::numeric_limits<T>::max();
}
'''
helpers = r'''
Flight s_flights[kFlightCount];
Actor actor;
Actor* Target(const Flight&) { return &actor; }
bool AimPoint(Actor* a, NiVector3& point) { point=a->position; return a->available; }
bool Finite(NiVector3 v) { return MissilePrediction::Finite({v.x,v.y,v.z}); }
'''
tests = r'''
int failures=0;
void Check(bool good,const char* name) { printf("%s %s\n",good?"PASS":"FAIL",name); failures+=!good; }
int Run() {
 FlightTelemetry result;
 auto reset=[] {
  for(auto& f:s_flights) f=Flight{};
  thread=s_thread; actor=Actor{}; writes=refreshes=logs=0;
 };
 auto seed=[](int slot, UInt32 source, UInt32 serial,float age) -> Flight& {
  auto& f=s_flights[slot]; f.shot={serial+100,serial}; f.hullID=source; f.age=age;
  f.targetID=20; f.speed=20650; f.guidance=f.estimateValid=true; f.estimatedSeconds=.7f;
  f.targetPosition={0,18000,0};
  MissilePrediction::Begin(f.prediction,{}, {0,18000,0},f.speed);
  return f;
 };
 reset();
 for(unsigned i=0;i<kFlightCount;++i)seed(i,10,i+1,float(i));
 Check(!SelectSlot(false),"plasma cannot evict a full payload tracking pool");
 s_flights[1].payload=false;
 Check(SelectSlot(false)==&s_flights[1]&&SelectSlot(true)==&s_flights[1],"tracking replaces plasma before a guided missile");
 Check(!Telemetry(10,result,s_flights[1].shot),"plasma is ineligible for camera telemetry");
 s_flights[1].age=100;
 Check(Telemetry(10,result)&&result.shot.serial==16,"an older plasma shot cannot steal the missile HUD selection");
 reset();
 Check(!Telemetry(10,result),"empty tracking publishes no stale shot");
 Flight& first=seed(0,10,1,.5f); Flight& second=seed(1,10,2,.2f); seed(2,11,3,.9f);
 Check(Telemetry(10,result) && result.shot.serial==1 && result.active && result.estimateValid,
  "first rocket remains the HUD selection through a salvo");
 Check(Telemetry(10,result,second.shot) && result.shot.serial==2,"camera selection stays pinned to exact shot");
 Check(!Telemetry(11,result,first.shot),"another hull cannot acquire this shot");
 Check(!Telemetry(10,result,{first.shot.refID,99}),"serial mismatch cannot inherit telemetry after ref reuse");
 Check(!Telemetry(10,result,{first.shot.refID,0}),"partial shot tokens are rejected");
 first.terminal=first.impacted=true;
 Check(Telemetry(10,result,first.shot) && !result.active && result.impacted && !result.estimateValid,
  "pinned camera can observe impact without switching to second rocket");
 Check(Telemetry(10,result) && result.shot.serial==2,"HUD advances only after first rocket terminates");
 second.guidance=false;
 Check(Telemetry(10,result) && result.active && !result.guided && !result.estimateValid,
  "target loss keeps physical missile available but removes promised time");
 first=Flight{};
 Check(!Telemetry(10,result,{101,1}),"retirement or world reset ends exact shot availability");
 thread=2;
 Check(!Telemetry(10,result) && !result.active,"worker callers cannot access main-thread flight state");
 reset(); Flight& f=seed(0,10,1,.1f); Projectile p;
 actor.position={40,18000,0};
 Guide(f,&p,.1f);
 Check(writes==1 && refreshes==1 && f.estimateValid && f.steeringSteps==1 && p.rotation.x<0,
  "loft applies native orientation and model refresh once without moving the projectile");
 actor.available=false; Guide(f,&p,.1f);
 Check(!f.guidance && !f.estimateValid && writes==1,"dead disabled or unloaded actor stops steering and estimate");
 f=Flight{}; seed(0,10,1,.1f); actor.available=true; actor.position={40,18000,0}; p.sameWorld=false;
 Guide(f,&p,.1f);
 Check(!f.guidance && !f.estimateValid && writes==1,"target in another cell or world cannot pull the missile across a transition");
 f=Flight{}; seed(0,10,1,.1f); p.sameWorld=true; actor.position={5000,18000,0};
 Guide(f,&p,.016f);
 Check(!f.guidance && !f.estimateValid && writes==1,"teleported actor loses lock before a steering write");
 f=Flight{}; seed(0,10,1,.1f); actor.position={0,18000,0}; f.speed=std::numeric_limits<float>::quiet_NaN();
 Guide(f,&p,.016f);
 Check(!f.estimateValid && writes==1,"invalid native speed never enters steering or HUD countdown");
 return failures?1:0;
}
}
int main() { return ShipWeapons::Run(); }
'''
with TemporaryDirectory(prefix='drivables-missile-telemetry-') as directory:
    path = Path(directory)
    cpp = path / 'fixture.cpp'
    cpp.write_text(fixture + flight + helpers + selection + space + guide + telemetry + tests)
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-I', str(root),
                    str(cpp), '-o', str(path / 'fixture')], check=True)
    subprocess.run([str(path / 'fixture')], check=True)
