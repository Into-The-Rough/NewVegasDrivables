"""Slice production statics against a scene of boxes: a row of Jersey barricades sunk into the road, the rays striking them or
passing over them, reads as blocking and shuts the road where it spans it, the rays reading the ground beneath them. Kerbs, low
rubble and a road piece the road is laid on block nothing."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/LaneSlices.cpp").read_text(encoding="utf-8")
source = "\n".join(s for s in source.splitlines() if not s.startswith("#include"))
fixture = r'''
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
using UInt32=unsigned;using UInt8=unsigned char;using SInt32=int;
struct NiVector3{float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESObjectCELL{};
struct NiNode{};
struct TESForm{unsigned refID=0;const char*editorID="";bool reference=false;bool GetIsReference(){return reference;}const char*GetEditorID(){return editorID;}};
struct TESObjectREFR:TESForm{TESForm*baseForm=nullptr;NiNode node;bool IsDeleted(){return false;}bool GetDisabled(){return false;}NiNode*GetRefNiNode(){return &node;}};
constexpr UInt8 LAYER_LINEOFSIGHT=6;
#include "src/LaneRoad.h"
#include "drivables/SceneQueries.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/JourneyNavigation.h"
#include "drivables/LaneSlices.h"
//the model's own warnings are its harness's business
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#include "dynamics/DriverModel.h"
#pragma GCC diagnostic pop
std::vector<std::string> logs;
void Log(const char*format,...){char line[1024];va_list args;va_start(args,format);vsnprintf(line,sizeof line,format,args);va_end(args);logs.push_back(line);}
//boxes standing in the world by reference over a ground the road is laid on
struct Solid{float x0,y0,z0,x1,y1,z1;unsigned ref;};
std::vector<Solid> solids;
std::function<float(float,float)> groundAt=[](float,float){return 0.0f;};
std::vector<TESObjectREFR*> refs;
TESForm*LookupForm(unsigned id){for(auto*r:refs)if(r->refID==id)return r;return nullptr;}
namespace Drivables{
 UInt32 VehicleFilterInfo(TESObjectREFR*,UInt8 layer){return layer;}
 namespace PatrolRoads{const char*RoadName(UInt32){return "test road";}}
 namespace RideNavigationAccess{SceneQueries::Context RayContext(){return {};}SceneQueries::Context GroundContext(){return {};}}
 namespace SceneQueries{
  bool ProbeRay(const Context&,const RayRequest&r,const RayOutputs&out){
   const float a[3]={r.from.x,r.from.y,r.from.z},d[3]={r.to.x-r.from.x,r.to.y-r.from.y,r.to.z-r.from.z};
   float best=2;unsigned owner=0;
   for(const Solid&s:solids){const float lo[3]={s.x0,s.y0,s.z0},hi[3]={s.x1,s.y1,s.z1};float t0=0,t1=1;bool through=true;
    for(int k=0;k<3&&through;++k){if(std::fabs(d[k])<1e-6f){through=a[k]>=lo[k]&&a[k]<=hi[k];continue;}
     float u=(lo[k]-a[k])/d[k],v=(hi[k]-a[k])/d[k];if(u>v)std::swap(u,v);t0=std::max(t0,u);t1=std::min(t1,v);through=t0<=t1;}
    if(through&&t0<best){best=t0;owner=s.ref;}}
   *out.fraction=best<=1?best:1;if(out.complete)*out.complete=true;if(out.ownerRefID)*out.ownerRefID=best<=1?owner:0;return best<=1;}
  //the highest surface under the point between its window's ends, a box's top or the ground
  bool ProbeGroundSelected(const Context&,const GroundRequest&r,const GroundOutputs&out){
   const float x=r.position.x,y=r.position.y,top=r.position.z+r.policy->above,bottom=r.position.z-r.policy->below;
   float best=groundAt(x,y);bool found=best<=top&&best>=bottom;
   for(const Solid&s:solids)if(x>=s.x0&&x<=s.x1&&y>=s.y0&&y<=s.y1&&s.z1<=top&&s.z1>=bottom&&(!found||s.z1>best)){best=s.z1;found=true;}
   *out.height=best;return found;}
 }
}
'''
checks = r'''
using namespace Drivables;
static TESForm base;
static Lanes::Footprint Place(TESObjectREFR&ref,unsigned id,float x0,float y0,float z0,float x1,float y1,float z1){
 ref.refID=id;ref.reference=true;ref.baseForm=&base;refs.push_back(&ref);solids.push_back({x0,y0,z0,x1,y1,z1,id});
 Lanes::Footprint f;f.x=(x0+x1)*.5f;f.y=(y0+y1)*.5f;f.z=z0;f.minX=-(x1-x0)*.5f;f.maxX=-f.minX;f.minY=-(y1-y0)*.5f;f.maxY=-f.minY;f.minZ=0;f.maxZ=z1-z0;f.ref=id;return f;}
static Lanes::Road Road(std::function<float(float)> rise){
 Lanes::Road road;for(float y=0;y<=3000.5f;y+=100){Lanes::Node n;n.point={0,y,rise(y)};n.left=n.right=200;road.nodes.push_back(n);}
 assert(!Lanes::Prepare(road));return road;}
static void Reset(){solids.clear();refs.clear();logs.clear();groundAt=[](float,float){return 0.0f;};}
static bool Said(const char*text){return !logs.empty()&&logs.back().find(text)!=std::string::npos;}
//a car comes up the road to what the slices left on it: the road reads shut over the first row it meets
static bool Shut(const Lanes::Road&road,const std::vector<Lanes::Footprint>&prints,float from,float to){
 std::vector<Lanes::Blocker> blockers;Lanes::Project(road,prints.data(),uint32_t(prints.size()),blockers);
 Lanes::State state;std::vector<Lanes::Plan> plans;Lanes::Ride ride;ride.id=1;ride.along=200;ride.speed=8;ride.cruise=8;
 ride.across=Lanes::Lane(road,ride.along,0,ride.halfWidth);ride.kind=Lanes::KindOf(ride.halfWidth,false);
 for(int frame=0;frame<30*90;++frame){Lanes::Input in;in.roads=&road;in.roadCount=1;in.blockers=&blockers;in.rides=&ride;in.rideCount=1;in.dt=1.0f/30;
  Lanes::Step(state,in,plans);const Lanes::Plan&p=*Lanes::Find(plans,1);
  if(p.shut)return p.shutBegin<=from&&p.shutEnd>=to;
  ride.speed+=std::max(-ride.braking*in.dt,std::min(ride.accel*in.dt,p.speed-ride.speed));ride.along+=ride.speed*in.dt*Lanes::kUnitsPerMetre;
  ride.across=p.lateral[0]+(p.lateral[1]-p.lateral[0])*std::min(1.0f,std::fabs(ride.speed)*in.dt*Lanes::kUnitsPerMetre/std::max(1.0f,p.profileStep));
  assert(ride.along+ride.front<from+1);}
 return false;}
int main(){
 base.refID=0x1234;base.editorID="JerseyBarricade04";
 Lanes::Road flat=Road([](float){return 0.0f;});
 //a double row of barricades 58 tall across the road and its verge, sunk so their tops stand tops over the road: struck by the
 //lowest ray, or standing under it where its box stands. both rows read as blocking and the road shuts over them
 for(float tops:{37.0f,31.0f}){Reset();
  static TESObjectREFR barricades[12];std::vector<Lanes::Footprint> prints,sliced;
  for(int k=0;k<12;++k){const float x0=-390+130.0f*(k%6),y0=k<6?1000.0f:1040.0f;
   prints.push_back(Place(barricades[k],0x5000+k,x0,y0,tops-58,x0+130,y0+40,tops));}
  for(const auto&print:prints){std::vector<Lanes::Footprint> out;
   assert(LaneSlices::Slice(0,flat,print,out));
   if(out.empty())std::fprintf(stderr,"%s\n",logs.back().c_str());
   assert(!out.empty()&&Said(tops>LaneSlices::kLowest?" across ":"its box stands"));
   sliced.insert(sliced.end(),out.begin(),out.end());}
  assert(Shut(flat,sliced,1000,1040));
  std::printf("barricades %.0f over the road: every one blocks, the road shuts over the row\n",tops);}
 //the rays run over the ground beneath them: on a road falling away to its right edge a barricade there whose top stands under
 //the road's centre plus the old lowest ray is struck where it stands
 {Reset();groundAt=[](float x,float){return -.06f*std::max(x,0.0f);};
  static TESObjectREFR edge;const float top=-.06f*265+45;
  auto print=Place(edge,0x5100,200,1000,top-58,330,1040,top);
  std::vector<Lanes::Footprint> out;assert(top<40&&top>Lanes::kStep&&LaneSlices::Slice(0,flat,print,out)&&!out.empty()&&Said(" across "));}
 //a kerb, low rubble and a decal are driven over: they never reach the road's own blockers to be sliced
 for(float tall:{24.0f,20.0f,2.0f}){Reset();static TESObjectREFR low;auto print=Place(low,0x5200,-100,1000,0,100,1040,tall);
  std::vector<Lanes::Footprint> out;assert(LaneSlices::Slice(0,flat,print,out)&&out.empty());}
 //a road piece the road is laid on, long enough on a climb that its box top stands a step over the road's middle: the ground the
 //rays run over is its own surface, they pass over it and it blocks nothing
 {Reset();Lanes::Road climb=Road([](float y){return .1f*y;});groundAt=[](float,float y){return .1f*y;};
  static TESObjectREFR piece;piece.refID=0x5300;piece.reference=true;piece.baseForm=&base;refs.push_back(&piece);
  for(float y=1500;y<2100;y+=10)solids.push_back({-220,y,.1f*(y+10)-4,220,y+10,.1f*(y+10)+1,0x5300});
  Lanes::Footprint print;print.x=0;print.y=1800;print.z=.1f*1510-4;print.minX=-220;print.maxX=220;print.minY=-300;print.maxY=300;print.minZ=0;print.maxZ=.1f*2100+1-print.z;print.ref=0x5300;
  std::vector<Lanes::Blocker> boxes;Lanes::Project(climb,&print,1,boxes);assert(!boxes.empty());
  std::vector<Lanes::Footprint> out;assert(LaneSlices::Slice(0,climb,print,out)&&out.empty()&&Said("it blocks nothing"));}
 std::puts("lane slices: sunk barricades block and shut the road, the rays read the ground, kerbs and road pieces block nothing");
}
'''
if __name__ == "__main__":
    with TemporaryDirectory() as tmp:
        cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
        cpp.write_text(fixture + source + checks, encoding="utf-8")
        for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
            subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wno-multichar", *flags, "-I", str(root), str(cpp),
                            str(root / "src/LaneRoad.cpp"), str(root / "src/LaneDrive.cpp"), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)
