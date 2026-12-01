"""An AI racer whose engine an impact cut keeps its navigation and asks for throttle, which is the AI key;
a racer that cannot start keeps the waiting brake. Production readiness and start rules; never launches FNV."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
race = (root/'drivables/Racing.cpp').read_text()
engine = (root/'drivables/EngineDemand.cpp').read_text()
header = (root/'drivables/EngineDemand.h').read_text()


def extract(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 1
    for end in range(brace+1, len(source)):
        depth += (source[end] == '{')-(source[end] == '}')
        if not depth:
            return source[start:end+1]
    raise AssertionError(signature)


rules = engine[engine.index('\tenum class Refusal'):engine.index('\tvoid Ignite(')]
state = header[header.index('\tstruct State\n'):header.index('\n\tstruct Outputs')]
fixture = r'''
#include "drivables/Config.h"
#include "drivables/RecoveryPolicy.h"
#include "dynamics/CarRaceNavigation.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace RaceCore;
namespace Drivables {
bool failedEngines=false;float fuel=20;
namespace Plane {bool EnginesFailed(UInt32 id){assert(id==1);return failedEngines;}}
namespace DashboardAccess {float Fuel(UInt32 id,const Config&){assert(id==1);return fuel;}}
namespace EngineDemand {
'''+state+'\n'+rules+r'''
}
}
using namespace Drivables;
struct VehicleSessionState {
 bool driving=true,airborne=false;Config cfg;UInt32 vehRefID=1;
 struct {unsigned phase=0;} transition;struct {bool rollover=false;} rolloverPose;
 EngineDemand::State engineDemand;struct {float upDot=1;} hkFrame;
} bank;
'''+extract(race, 'static bool NavigationReady(')+r'''
static Track track;
static CarRaceNavigation::Hit Clear(void*,const CarRaceNavigation::Path& path,unsigned){return {path.length,0,PathStop::Clear,true};}
static Car Place(float distance){
 Car car;auto at=At(track,distance);car.p=at.p;car.distance=distance;car.heading=std::atan2(at.forward.x,at.forward.y);
 car.present=true;car.id=1;car.halfWidth=93;car.halfLength=190;car.wheelbase=208;car.topSpeed=30;car.cornerAcceleration=4.85f;
 return car;
}
//the ai key: any throttle starts a cut engine, it catches after the ignition delay, throttle is shut until then
struct Engine {float timer=0;
 float Demand(float throttle,float dt){
  auto& e=bank.engineDemand;
  if(!e.running&&timer<=0&&throttle!=0&&EngineDemand::CanStart(bank.cfg,bank.vehRefID))timer=1.05f;
  if(timer>0&&(timer-=dt)<=0)e.running=true;
  return e.running?throttle:0;
 }
};
static float Drive(float seconds,Car& car,float& stuck){
 CarRaceNavigation::State nav;Driver driver;Engine engine;float rack=0,dt=.05f,fastest=0;
 for(float t=0;t<seconds;t+=dt){
  CarRaceNavigation::Access access;access.query=Clear;access.ready=NavigationReady(&bank);access.plan=access.priority=true;
  access.mass=1200;access.driveForce=3600;access.time=t;
  Command cmd=CarRaceNavigation::Drive(track,nav,driver,car,nullptr,0,dt,access);
  float throttle=engine.Demand(cmd.throttle-cmd.reverse,dt);
  rack+=Clamp(cmd.steer*car.steerLock-rack,-.75f*dt,.75f*dt);
  car.speed+=throttle*3*dt;car.speed+=(car.speed>0?-1:1)*(std::min)(std::fabs(car.speed),cmd.brake*6*dt+.4f*dt);
  car=ArcStep(car,rack,car.speed*kUnits*dt);car.rack=rack;
  auto p=Project(track,car.p,car.distance);car.distance=p.distance;car.lateral=p.lateral;
  stuck=(std::max)(stuck,nav.stuck);if(t>3)fastest=(std::max)(fastest,car.speed);
 }
 return fastest;
}
int main(){
 track.count=256;track.length=51200;track.halfWidth=550;
 for(unsigned i=0;i<64;++i){
  track.points[i]={0,(float)i*200,0};track.points[i+64]={(float)i*200,12800,0};
  track.points[i+128]={12800,12800-(float)i*200,0};track.points[i+192]={12800-(float)i*200,0,0};
 }
 assert(IsMotorized(bank.cfg));
 bank.engineDemand.running=true;assert(NavigationReady(&bank));
 bank.engineDemand.running=false;assert(NavigationReady(&bank));
 bank.cfg.fuelOn=true;fuel=0;assert(!NavigationReady(&bank));
 fuel=20;assert(NavigationReady(&bank));
 bank.cfg.fixedWing=true;failedEngines=true;assert(!NavigationReady(&bank));
 bank.cfg.fixedWing=false;assert(NavigationReady(&bank));failedEngines=false;
 bank.cfg.livingMount=true;assert(!NavigationReady(&bank));bank.engineDemand.running=true;assert(NavigationReady(&bank));
 bank.cfg.livingMount=false;bank.engineDemand.running=false;
 bank.driving=false;assert(!NavigationReady(&bank));bank.driving=true;
 bank.transition.phase=2;assert(!NavigationReady(&bank));bank.transition.phase=0;
 bank.airborne=true;assert(!NavigationReady(&bank));bank.airborne=false;
 bank.hkFrame.upDot=.3f;assert(!NavigationReady(&bank));bank.hkFrame.upDot=1;
 assert(!NavigationReady(nullptr));
 puts("PASS readiness: a cut engine that throttle would start stays navigable, dry, failed, engineless, unseated, airborne and overturned rides do not");

 //the logged case: cut at 26 m/s on a clear road, the racer asks for throttle at once and is back at pace
 Car uncut=Place(2000);uncut.speed=26;float stuck=0;bank.engineDemand.running=true;Drive(20,uncut,stuck);
 Car car=Place(2000);car.speed=26;stuck=0;bank.engineDemand.running=false;
 float fastest=Drive(20,car,stuck);
 assert(bank.engineDemand.running&&fastest>25&&stuck<1&&car.distance>uncut.distance-2*26*kUnits);
 //cut at a standstill, as after a real head-on, it starts and pulls away
 car=Place(9000);car.speed=0;stuck=0;bank.engineDemand.running=false;
 fastest=Drive(20,car,stuck);
 assert(bank.engineDemand.running&&fastest>10&&car.distance>9000+3000);
 puts("PASS a racer whose engine is cut rolling or stopped asks for throttle, restarts after the ignition delay and drives on");

 //a dry tank keeps the waiting brake and never asks for throttle
 bank.cfg.fuelOn=true;fuel=0;car=Place(2000);car.speed=26;stuck=0;bank.engineDemand.running=false;
 CarRaceNavigation::State nav;Driver driver;
 CarRaceNavigation::Access access;access.query=Clear;access.ready=NavigationReady(&bank);access.plan=access.priority=true;access.time=0;
 Command cmd=CarRaceNavigation::Drive(track,nav,driver,car,nullptr,0,.05f,access);
 assert(cmd.throttle==0&&cmd.reverse==0&&cmd.brake==1&&nav.mode==CarRaceNavigation::Mode::Waiting);
 fastest=Drive(20,car,stuck);assert(!bank.engineDemand.running&&car.speed==0);
 puts("PASS a racer that cannot start keeps the waiting brake and stays off");
}
'''

with TemporaryDirectory(prefix='race-engine-restart-') as tmp:
    cpp, exe = Path(tmp)/'test.cpp', Path(tmp)/'test'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-I'+str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
