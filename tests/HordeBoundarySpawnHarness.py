"""Run both actual spawn selectors; points must remain behind-camera and inside the arena."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
root=Path(__file__).resolve().parents[1]
def function(file,start,end):
 s=(root/file).read_text();return s[s.index(start):s.index(end,s.index(start))]
real=function('drivables/Horde.cpp','\tstatic bool PickPoint(','\n\tstatic Actor* ResolveGhoul')
imp=function('drivables/HordeImpostors.cpp','\tbool PickSpawnPoint(','\n\t//each body gets')
fixture=r'''
#include <cassert>
#include <cmath>
#include <random>
#include <cstdio>
#include "drivables/HordeBoundaryPolicy.h"
#include "drivables/HordeWorkBudget.h"
namespace HordeWorkBudget=Drivables::HordeWorkBudget;
struct NiVector3 {float x,y,z;};
struct PlayerCharacter {NiVector3 position;static PlayerCharacter* GetSingleton();} pc;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &pc;}
using namespace Drivables::HordeBoundaryPolicy;
namespace HordeBoundary{bool active=true;bool AllowsSpawn(float x,float y){return !active||Inside(x,y,kSpawnInset);}}
namespace Traffic{unsigned probes=0;bool ground=true;bool GroundSnap(NiVector3& p,float){++probes;assert(HordeBoundary::AllowsSpawn(p.x,p.y));return ground;}}
float yaw=0;
float CameraYaw(PlayerCharacter*){return yaw;}
float Value(float value,float){return value;}
struct {float spawnNear=500,spawnFar=900;} s_globals;
unsigned s_placeFailures=0;
constexpr unsigned kPointAttempts=8;
constexpr float kBehindSpread=1.4f,kCameraExclusion=1.75f;
std::mt19937 s_rng{12};
'''
tests=r'''
void Check(const NiVector3& p,float near,float far){
 assert(HordeBoundary::AllowsSpawn(p.x,p.y));
 float dx=p.x-pc.position.x,dy=p.y-pc.position.y,d=std::hypot(dx,dy);
 assert(d>=near-.1f&&d<=far+.1f);
 float angle=std::remainder(std::atan2(dy,dx)-yaw,6.2831853f);
 assert(std::abs(angle)>=kCameraExclusion-.001f);
}
int main(){
 unsigned real=0,impostors=0,refused=0;
 for(float distance:{0.f,6000.f,7900.f,8500.f,8700.f})for(int b=0;b<24;++b)for(int i=0;i<40;++i){
  HordeWorkBudget::Begin(1.f/60);
  pc.position={kCentreX+distance,kCentreY,6872};yaw=b*6.2831853f/24;
  NiVector3 p;float heading=0;
  if(PickPoint(&pc,p)){Check(p,500,900);++real;}else ++refused;
  if(PickSpawnPoint(2600,3800,p,&heading)){Check(p,2600,3800);++impostors;}
 }
 assert(real>1000&&impostors>1000&&refused>0);
 //other arena modes retain their unrestricted selector.
 HordeBoundary::active=false;pc.position={kCentreX+kRadius*2,kCentreY,6872};NiVector3 p;
 HordeWorkBudget::Begin(1.f/60);
 assert(PickPoint(&pc,p)&&!Inside(p.x,p.y));
 HordeWorkBudget::Reset();unsigned probes=Traffic::probes;
 assert(!PickPoint(&pc,p)&&!PickSpawnPoint(2600,3800,p,nullptr));assert(Traffic::probes==probes);
 HordeWorkBudget::Begin(1.f/60);Traffic::ground=false;
 for(unsigned i=0;i<HordeWorkBudget::kProbesPerFrame;++i){assert(!PickPoint(&pc,p));assert(!PickSpawnPoint(2600,3800,p,nullptr));}
 assert(Traffic::probes-probes==HordeWorkBudget::kProbesPerFrame);
 Traffic::ground=true;probes=Traffic::probes;
 assert(!PickPoint(&pc,p)&&!PickSpawnPoint(2600,3800,p,nullptr));assert(Traffic::probes==probes);
 HordeWorkBudget::Begin(1.f/60);assert(PickPoint(&pc,p)&&PickSpawnPoint(2600,3800,p,nullptr));
 printf("horde spawn boundary: %u real and %u impostor accepted positions checked; behind-camera bearings retained, unsafe points deferred\n",real,impostors);
}
'''
with TemporaryDirectory() as tmp:
 p=Path(tmp)/'spawn.cpp';p.write_text(fixture+real+imp+tests);exe=Path(tmp)/'spawn'
 subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-no-pie','-I',str(root),str(p),str(root/'drivables/HordeWorkBudget.cpp'),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
