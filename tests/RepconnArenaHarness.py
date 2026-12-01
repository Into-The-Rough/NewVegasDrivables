"""Run the actual race route and menu/default contracts without launching the game."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[1]


def function(source, signature):
    start=source.index(signature); brace=source.index('{',start); depth=1
    for end in range(brace+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth: return source[start:end+1]
    raise AssertionError(signature)


menu=function((ROOT/'drivables/ConfigMenu.cpp').read_text(),'void ApplyRaceCourse()')
fixture=r'''
#include "drivables/Racing.h"
#include "drivables/RepconnArenaRace.h"
#include "dynamics/CarRaceNavigation.h"
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace Drivables;
using namespace RaceCore;
unsigned missing=0;
unsigned resolve(const char* mod,unsigned low){assert(!strcmp(mod,"New Vegas Drivables.esm"));return low==missing ? 0 : 0x2B000000|low;}
namespace Drivables::Racing { VehicleKind VehicleForBase(unsigned){return Cars;} }
namespace RaceTravel { bool CourseDefaults(unsigned,Racing::StartRequest& r){return RepconnArenaRace::Defaults(r,resolve);} }
unsigned s_raceCourse=5,s_raceRoster[7]{},s_raceMode=0;
Racing::VehicleKind s_raceKind=Racing::InvalidVehicle;
Racing::StartRequest s_raceSetup;
const char* RaceVehicleName(unsigned){return "Kart";}
unsigned NextRaceVehicle(unsigned,int){assert(false);return 0;}
MENU
int main(int argc,char**argv){
 for(unsigned player=0;player<8;++player){
  Racing::StartRequest r; r.playerBase=resolve("New Vegas Drivables.esm",0xD00+player);
  assert(RepconnArenaRace::Defaults(r,resolve));
  assert(r.laps==3&&r.opponents==7&&r.count==7&&!r.obstacles&&!r.raiders);
  unsigned seen=1u<<player;
  for(unsigned i=0;i<7;++i){unsigned bit=1u<<((r.vehicles[i]&0xFFFFFF)-0xD00);assert(!(seen&bit));seen|=bit;}
  assert(seen==255);
 }
 Racing::StartRequest foreign;foreign.playerBase=0x2C000D02;
 assert(RepconnArenaRace::Defaults(foreign,resolve)&&foreign.playerBase==0x2B000D00);
 for(missing=0xD00;missing<0xD08;++missing){Racing::StartRequest r;assert(!RepconnArenaRace::Defaults(r,resolve));assert(!r.count&&!r.playerBase);}
 missing=0;ApplyRaceCourse();assert(s_raceMode==2&&s_raceSetup.playerBase==0x2B000D00);
 for(unsigned i=0;i<7;++i)assert(s_raceRoster[i]==0x2B000D01+i);
 FILE* file=fopen(argv[1],"r");assert(file);Track track;char line[512];unsigned expected=0;
 while(fgets(line,sizeof line,file)){
  if(sscanf(line,"track %u %f %f",&expected,&track.length,&track.halfWidth)==3)continue;
  Point p;Gate g;
  if(sscanf(line,"point %f %f %f",&p.x,&p.y,&p.z)==3)track.points[track.count++]=p;
  if(sscanf(line,"gate %f %f %f %f %f %f %f",&g.distance,&g.p.x,&g.p.y,&g.p.z,&g.forward.x,&g.forward.y,&g.halfWidth)==7)track.gates[track.gateCount++]=g;
 }
 fclose(file);assert(expected==track.count&&track.gateCount==16);
 for(unsigned i=0;i<track.count;++i){
  float s=i*track.length/track.count;auto point=At(track,s);auto projected=Project(track,point.p,s);
  assert(fabs(projected.distance-s)<.1f);
  assert(abs(int(floor(point.p.x/4096))-3)<=2&&abs(int(floor(point.p.y/4096))-3)<=2);
 }
 for(unsigned i=0;i<track.gateCount;++i){
  auto g=track.gates[i];float f=0;
  assert(Crossed(g,g.p-g.forward*50,g.p+g.forward*50,f));
  auto lower=g;lower.p.z-=1300;
  assert(!Crossed(g,lower.p-g.forward*50,lower.p+g.forward*50,f));
  lower.p.z+=2600;
  assert(!Crossed(g,lower.p-g.forward*50,lower.p+g.forward*50,f));
 }
 for(unsigned i=0;i<8;++i){
  float s=-RepconnArenaRace::kGridBack-RepconnArenaRace::kGridRow*(i/2);
  auto p=At(track,s);assert(fabs(p.p.z-At(track,s+100).p.z)<35);
  assert(RepconnArenaRace::kGridLane+70<track.halfWidth);
 }
 CarRaceNavigation::Path path;path.count=1;path.length=200;path.distances[1]=200;
 for(unsigned i=0;i<2;++i){
  auto sample=At(track,i?0:-200);auto& car=path.poses[i];
  car.p=sample.p;car.distance=i?0:-200;car.heading=atan2(sample.forward.x,sample.forward.y);
  car.halfWidth=50;car.halfLength=60;car.present=true;car.speed=10;car.id=1;
 }
 auto crossing=path.poses[1];crossing.id=2;crossing.speed=0;crossing.p.z-=1300;
 auto clear=CarRaceNavigation::TrafficRoom(track,path,&crossing,1);
 assert(clear.stop==PathStop::Clear&&clear.room==200);
 crossing.p.z+=1300;
 auto blocked=CarRaceNavigation::TrafficRoom(track,path,&crossing,1);
 assert(blocked.stop==PathStop::Vehicle&&blocked.id==2);
 puts("repconn: eight colours, missing forms, menu roster, full-lap projection, bridge gate separation and grid passed");
}
'''.replace('MENU',menu)
with tempfile.TemporaryDirectory() as directory:
    source=Path(directory)/'arena.cpp';source.write_text(fixture)
    for label,flags in [('release',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'])]:
        exe=Path(directory)/label
        subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(source),'-o',str(exe)],check=True)
        subprocess.run([str(exe),str(ROOT/'mod/config/drivables/races/repconn_arena.txt')],check=True)
