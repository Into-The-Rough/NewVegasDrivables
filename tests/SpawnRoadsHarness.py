"""Riders with no hunt appear on the world's catalogued roads: the band round the origin, the spacing along a
road, the trips read, other worlds, a world with no road and the cap."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]


def body(name):
    source = (root / name).read_text()
    return '\n'.join(line for line in source.splitlines() if not line.startswith(('#include', '#pragma')))


fixture = r"""
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESWorldSpace {unsigned refID=0;};
struct TESObjectCELL {TESWorldSpace* worldSpace=nullptr;};
struct PlayerCharacter {TESObjectCELL* parentCell=nullptr;static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}};
namespace Drivables {
 namespace JourneyContent {
  struct Point {float x=0,y=0,z=0;};
  struct Node {Point point;};
  struct Route {std::vector<Node> nodes;std::vector<float> distance;};
  struct Stop {float parkingAt[3]={};};
  struct Trip {unsigned world=0;Stop stops[2];Route roads[2];bool valid=false;};
  std::vector<Trip> trips;unsigned loads=0,read=0;
  void Load(unsigned){++loads;}
  unsigned Count(){return unsigned(trips.size());}
  const Trip& At(unsigned i){return trips[i];}
  const Trip& Roads(unsigned i){++read;return trips[i];}
 }
 namespace PatrolRoads {
  std::vector<NiVector3> lanes;bool any=false;
  unsigned Points(const NiVector3& origin,float lo,float hi,NiVector3* out,unsigned max,bool* known){
   *known=any;unsigned n=0;
   for(auto&p:lanes){float r=std::hypot(p.x-origin.x,p.y-origin.y);if(r>=lo&&r<=hi&&n<max)out[n++]=p;}
   return n;
  }
 }
}
"""

tests = r"""
using namespace Drivables;
static JourneyContent::Trip Line(unsigned world,float x0,float x1,float y,float step)
{
 JourneyContent::Trip t;t.world=world;t.valid=true;
 t.stops[0].parkingAt[0]=x0;t.stops[0].parkingAt[1]=y;t.stops[1].parkingAt[0]=x1;t.stops[1].parkingAt[1]=y;
 for(float x=x0;x<=x1;x+=step){t.roads[0].nodes.push_back({{x,y,5}});t.roads[0].distance.push_back(x-x0);}
 return t;
}
int main()
{
 TESWorldSpace mojave;mojave.refID=0xDA726;TESObjectCELL cell;cell.worldSpace=&mojave;
 NiVector3 origin{0,0,0},out[64];bool known=true;
 //no worldspace, no road
 assert(SpawnRoads::Near(origin,2000,2857,out,64,&known)==0&&!known);
 PlayerCharacter::GetSingleton()->parentCell=&cell;
 //a world with no catalogued road is unknown, the caller keeps its own search
 assert(SpawnRoads::Near(origin,2000,2857,out,64,&known)==0&&!known);
 //a trip road through the origin: only the band, 400 apart along the road, never its two end nodes
 JourneyContent::trips.push_back(Line(0xDA726,-6000,6000,0,100));
 unsigned n=SpawnRoads::Near(origin,2000,2857,out,64,&known);
 assert(known&&n==6);
 for(unsigned i=0;i<n;++i){float r=std::fabs(out[i].x);assert(r>=2000&&r<=2857&&out[i].y==0&&out[i].z==5);}
 for(unsigned i=1;i<n;++i)assert(std::fabs(out[i].x-out[i-1].x)>=400);
 //another world's trips are not this world's roads
 JourneyContent::trips[0].world=0x999;
 assert(SpawnRoads::Near(origin,2000,2857,out,64,&known)==0&&!known);
 JourneyContent::trips[0].world=0xDA726;
 //an invalid trip is skipped, a trip whose course passes far off is never read
 JourneyContent::trips[0].valid=false;assert(SpawnRoads::Near(origin,2000,2857,out,64,&known)==0&&!known);
 JourneyContent::trips[0].valid=true;
 JourneyContent::trips.push_back(Line(0xDA726,-6000,6000,30000,100));
 JourneyContent::read=0;n=SpawnRoads::Near(origin,2000,2857,out,64,&known);assert(n==6&&JourneyContent::read==1);
 //a place no road reaches: the world is known and the band is empty
 NiVector3 nellis{0,9000,0};
 assert(SpawnRoads::Near(nellis,2000,2857,out,64,&known)==0&&known);
 //patrol roads count as roads, theirs first, the cap holds
 PatrolRoads::any=true;PatrolRoads::lanes={{2500,0,1},{100,0,1},{0,-2200,1}};
 n=SpawnRoads::Near(origin,2000,2857,out,64,&known);assert(n==8&&out[0].z==1&&out[1].z==1&&out[2].z==5);
 assert(SpawnRoads::Near(origin,2000,2857,out,3,&known)==3);
 JourneyContent::trips.clear();
 assert(SpawnRoads::Near(origin,2000,2857,out,64,&known)==2&&known);
 puts("spawn roads: band, spacing, trips read, other worlds, unknown world, empty reach, patrol roads and cap PASS");
}
"""

code = fixture + body('drivables/SpawnRoads.h') + '\n' + body('drivables/SpawnRoads.cpp') + '\n' + tests
with TemporaryDirectory() as folder:
    cpp = Path(folder) / 'roads.cpp'
    cpp.write_text(code)
    for flags in [['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']]:
        exe = Path(folder) / 'roads'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
