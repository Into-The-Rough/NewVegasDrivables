"""Replay paired bumper acquisition, destruction identity and deferred clutter taps."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import re
root=Path(__file__).resolve().parents[1]
old=subprocess.check_output(['git','show','5f7ebb83:Drivables.cpp'],cwd=root,text=True)
a=old.index('\t\t\tbool forwardProbe =',old.index('static void ResolveVehicleStepCollisions'))
b=old.index('\t\t\tif (destructionWorkKJ > 0',a)
c=old.index('\t\t\tif (hoverGlideGate.currentBlock)',b)
d=old.index('\t\t\tbool wallC = wall.center;',c)
body=old[a:b]+'trace.push_back(-777);\n'+old[c:d]
bind={'s_fPitchApply':'frame.pitch','s_planePitchPrev':'frame.planePitch','s_aiDriving':'frame.ai','s_dbgWallActorReject':'actorRejects','s_hoverGlide':'glide','dir':'frame.direction','sinA':'frame.sinHeading','cosA':'frame.cosHeading','velAbs':'frame.absoluteSpeed','velX':'frame.forwardSpeed','throttle':'frame.throttle','dt':'frame.dt'}
for x,y in sorted(bind.items(),key=lambda x:-len(x[0])):body=re.sub(r'(?<![\w.])'+re.escape(x)+r'\b',y,body)
#the extracted origin predates the bumper riding the tilted body
origin='float ox = veh->position.x + bx * pfx, oy = veh->position.y + by * pfx;\n\t\t\tfloat oz = veh->position.z + pfz + bz * pfx;'
assert origin in body
body=body.replace(origin,'float bodyPitch = frame.pitch * 0.01745329f;float cpO = cosf(bodyPitch), spO = sinf(bodyPitch);float along = frame.direction * pfx;\n'
 'float ox = veh->position.x + frame.sinHeading * (cpO * along - spO * pfz), oy = veh->position.y + frame.cosHeading * (cpO * along - spO * pfz);\n'
 'float oz = veh->position.z + spO * along + cpO * pfz;')
header=(root/'drivables/BumperProbe.h').read_text().split('struct Sweep')[1].split('struct Frame')[0]
scalar=re.findall(r'^\s*(?:float|int|UInt32) (\w+) =',header,re.M)+['wall']
arrays=re.findall(r'^\s*(?:float|int|UInt32|bool|VehicleImpact::Contact) (\w+)\[5\]',header,re.M)
body+='Sweep out;\n'+''.join(f'out.{v}={v};\n' for v in scalar)
#the extracted sweep predates face classification, every high face reads as an obstacle
body+='for(int w=0;w<5;++w){'+''.join(f'out.{v}[w]={v}[w];' for v in arrays if v!='highSupport')+'}return out;\n'
prod='\n'.join(l for l in (root/'drivables/BumperProbe.cpp').read_text().splitlines() if not l.startswith('#include'))
prefix=r'''
#include <cmath>
#include <cassert>
#include <cstdio>
#include <vector>
struct NiVector3{float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct TESForm{unsigned long refID=9;const char* GetEditorID(){return "fixture";}};
struct TESObjectREFR{unsigned long refID=7;NiVector3 position;TESForm* baseForm=nullptr;};
struct hkVector4{float x=0,y=0,z=0,w=0;};struct hkpMotion{hkVector4 linVelocity;};struct hkpRigidBody{hkpMotion motion;};
#include "drivables/BumperProbe.h"
#include "drivables/RoadsideDestruction.h"
using namespace Drivables;using namespace BumperProbe;
void Log(const char*,...){}
static hkpRigidBody bodyStub;static unsigned char& bodyToken=*(unsigned char*)&bodyStub;
static TESForm base;static TESObjectREFR owner;
static std::vector<double> trace;static unsigned calls;static int scenario;
static bool crushResponse=false,preparingSign=false;
static NiVector3 mockNormal;static bool mockSupport=false;
//road profile in the driving plane (y forward, z up), extruded across x
struct Point{float y,z;};
static const std::vector<Point>* profile=nullptr;
static std::vector<VehicleImpact::Contact> submitted;
static bool ProfileHit(const NiVector3& a,const NiVector3& b,float& t,NiVector3& n){
 bool hit=false;t=2;
 for(size_t i=0;i+1<profile->size();++i){
  Point p=(*profile)[i],q=(*profile)[i+1];
  float ry=b.y-a.y,rz=b.z-a.z,sy=q.y-p.y,sz=q.z-p.z,den=ry*sz-rz*sy;
  if(fabsf(den)<1e-9f)continue;
  float u=((p.y-a.y)*sz-(p.z-a.z)*sy)/den,v=((p.y-a.y)*rz-(p.z-a.z)*ry)/den;
  if(u<0||u>1||v<0||v>1||u>=t)continue;
  float len=sqrtf(sy*sy+sz*sz);t=u;n={0,-sz/len,sy/len};hit=true;
 }
 return hit;
}
namespace Drivables::CarCrushClimb { bool OwnsResponse(UInt32,UInt32,const NiVector3&){return crushResponse;} }
namespace VehicleImpact{void SubmitContact(const Contact& c){submitted.push_back(c);trace.insert(trace.end(),{-100,double(c.refID),double(c.baseFormID),double(c.rawMaterial),double(c.broke),c.inwardSpeed,c.energyKJ,c.distance,c.x,c.y,c.z});}}
namespace Drivables{
 bool RoadsideProbeDue(float){return false;}
 void TraceRoadsideProbe(UInt32,int,bool,UInt32,TESObjectREFR*,int,float,float,float){}
 PropImpactResult DestroyRoadsideProp(TESObjectREFR* ref,float energy,const RoadsideFx::Impact* fx){
  assert(ref==&owner&&fx);trace.insert(trace.end(),{-200,energy,fx->point.z,fx->speed});
  static DestructibleSpec spec;PropImpactResult r;
  if(scenario==3||scenario==4){r.spec=&spec;r.accepted=r.broke=scenario==3;r.workKJ=r.broke?3:0;}
  if(preparingSign){r.spec=&spec;r.accepted=true;r.workKJ=3;}
  if(r.broke)owner.baseForm=nullptr;return r;
 }
}
namespace Drivables::SceneQueries{
 bool ProbeRay(const Context& q,const RayRequest& r,const RayOutputs& o){
  assert(q.driveBody==&bodyToken&&q.frame==0&&r.filterInfo==37&&r.skipDriveBody);
  trace.insert(trace.end(),{r.from.x,r.from.y,r.from.z,r.to.x,r.to.y,r.to.z});++calls;
  if(profile){
   //the production support answer: the struck face, turned toward the ray, is a static face the suspension stands on
   float t;NiVector3 n;
   if(!ProfileHit(r.from,r.to,t,n))return false;
   *o.fraction=t;
   if(o.actorRefID)*o.actorRefID=0;if(o.owner)*o.owner=&owner;
   if(o.material)*o.material=5;if(o.body)*o.body=&bodyToken;if(o.normal)*o.normal=n;
   float facing=(r.to.y-r.from.y)*n.y+(r.to.z-r.from.z)*n.z>0?-n.z:n.z;
   if(o.support)*o.support=facing>=.5f;
   return true;
  }
  *o.fraction=scenario==6?.8f:.4f;
  if(o.actorRefID)*o.actorRefID=scenario==2?42:0;
  if(o.owner)*o.owner=scenario==7?nullptr:&owner;
  if(o.material)*o.material=5;if(o.body)*o.body=&bodyToken;
  if(o.normal)*o.normal=mockNormal;if(o.support)*o.support=mockSupport;
  return scenario!=0&&(scenario!=1||o.body);
 }
}
bool ProbeRay(float x,float y,float z,float x1,float y1,float z1,UInt32 f,float* fraction,
 UInt32* actor=nullptr,TESObjectREFR** hit=nullptr,int* material=nullptr,UInt8** body=nullptr){
 return SceneQueries::ProbeRay({&bodyToken,0,nullptr},{{x,y,z},{x1,y1,z1},f},{fraction,actor,hit,material,body});
}
Sweep Before(TESObjectREFR* veh,const Config& c,UInt32 fi,HoverGlide::State& glide,
 const HoverGlideRuntime::Gate& hoverGlideGate,UInt32& actorRejects,Frame frame){
'''
test=r'''
int main(){
 Config c;c.mass=1200;c.probeFwdX=100;c.probeRearX=-90;c.probeFwdZ=30;c.probeRearZ=32;
 TESObjectREFR veh;veh.position={17,29,0};
 for(unsigned i=0;i<320;++i){
  scenario=i%8;c.probeHalfWidth=float(int(i%9)*40-20);c.probeHeight=float(i%110);c.probeDepthTolerance=float(i%90);
  HoverGlide::State a,b;HoverGlideRuntime::Gate gate;
  if(i%13==0){gate.sweep.decision=HoverGlide::kGlide;gate.sweep.distance=64;}
  if(i%17==0){gate.currentBlock=true;gate.distance=45;gate.column=i%3;gate.refID=31;}
  Frame f{.3f,.953939f,i%2?1.0f:-1.0f,float(i%10),.03f,15,15,.6f,.016f,i%3==0};
  //a head-on obstacle face against the body's own travel scores exactly the extracted full speed
  bodyStub.motion.linVelocity={0,f.direction*5,0,0};mockNormal={0,-f.direction,0};mockSupport=false;
  owner.baseForm=&base;calls=0;trace.clear();UInt32 rejectsA=0;
  auto x=Before(&veh,c,37,a,gate,rejectsA,f);auto expected=trace;auto count=calls;
  owner.baseForm=&base;calls=0;trace.clear();UInt32 rejectsB=0;Sweep y;
  Scan(y,&veh,c,{&bodyToken,0,nullptr},37,b,gate,rejectsB,f);trace.push_back(-777);Finish(y,gate);
  assert(trace==expected&&calls==count&&calls<=10&&rejectsA==rejectsB);
  assert(a.wallCorridorLogged==b.wallCorridorLogged&&a.wallTraversalLogged==b.wallTraversalLogged);
  CHECKS
 }
 scenario=5;crushResponse=true;owner.baseForm=&base;calls=0;trace.clear();
 HoverGlide::State glide;HoverGlideRuntime::Gate gate;UInt32 rejects=0;Sweep owned;
 Frame frame{0,1,1,0,0,0,0,1,.016f,false};
 Scan(owned,&veh,c,{&bodyToken,0,nullptr},37,glide,gate,rejects,frame);Finish(owned,gate);
 assert(!owned.wall.blocked && trace.size()==calls*6);
 crushResponse=false;Sweep blocked;calls=0;trace.clear();
 Scan(blocked,&veh,c,{&bodyToken,0,nullptr},37,glide,gate,rejects,frame);Finish(blocked,gate);
 assert(blocked.wall.blocked);
 //a listed prop left standing is a wall, a sign accepted while its replacement loads is not and takes its work
 scenario=4;owner.baseForm=&base;Sweep standing;calls=0;trace.clear();
 Scan(standing,&veh,c,{&bodyToken,0,nullptr},37,glide,gate,rejects,frame);Finish(standing,gate);
 assert(standing.wall.blocked && !standing.destroyedCount && !standing.destructionWorkKJ);
 preparingSign=true;Sweep prepared;calls=0;trace.clear();
 Scan(prepared,&veh,c,{&bodyToken,0,nullptr},37,glide,gate,rejects,frame);Finish(prepared,gate);
 assert(!prepared.wall.blocked && prepared.destroyedCount==1 && prepared.destructionWorkKJ==3);
 preparingSign=false;
 const float deg=0.01745329f,t25=tanf(25*deg),t40=tanf(40*deg);
 auto drive=[&](const std::vector<Point>& road,float pitchDeg,float planePitch,NiVector3 velocity,Sweep& s,float carZ=40){
  profile=&road;scenario=5;crushResponse=false;owner.baseForm=&base;submitted.clear();trace.clear();calls=0;
  bodyStub.motion.linVelocity={velocity.x,velocity.y,velocity.z,0};
  TESObjectREFR car;car.position={0,0,carZ};
  Config g;g.mass=1200;g.probeFwdX=100;g.probeFwdZ=30;g.probeHalfWidth=60;g.probeHeight=45;g.probeDepthTolerance=42;
  HoverGlide::State glide;HoverGlideRuntime::Gate gate;UInt32 rejects=0;
  Frame f{0,1,1,pitchDeg,planePitch,20,20,1,.016f,false};
  Scan(s,&car,g,{&bodyToken,0,nullptr},37,glide,gate,rejects,f);Finish(s,gate);
  profile=nullptr;
 };
 auto clear=[](const Sweep& s){for(int w=0;w<s.wallColumns;++w)if(s.dLow[w]<s.reach)return false;return true;};
 {
  //steady 25 degree climb: level rays meet the deck, ground never walls or taps
  std::vector<Point> road{{-2000,-2000*t25},{4000,4000*t25}};Sweep s;
  drive(road,25,25*deg,{0,20*cosf(25*deg),20*sinf(25*deg)},s,5);
  assert(s.dLow[2]<s.reach&&!s.wall.blocked&&submitted.empty());
 }
 {
  //28 degree lip on a closed ramp: a level offset would start the rays inside the deck, where the
  //back cap reads as a vertical wall, the bumper on the tilted body stays above the deck
  const float t28=tanf(28*deg);
  std::vector<Point> road{{-2000,-2000*t28},{200,200*t28},{200,-400},{4000,-400}};Sweep s;
  assert(5+30<100*t28);
  drive(road,28,28*deg,{0,20*cosf(28*deg),20*sinf(28*deg)},s,5);
  assert(s.oz>(s.oy*t28)&&s.dLow[2]<s.reach&&!s.wall.blocked&&submitted.empty());
 }
 {
  //rays dipped 25 degrees into a 40 degree deck: a coherent pair the old envelope called a wall
  std::vector<Point> road{{-2000,0},{120,0},{4000,3880*t40}};Sweep s;
  drive(road,0,25*deg,{0,20,0},s);
  assert(DrivingDynamics::IsCoherentWallPair(s.dLow[2],s.dHigh[2],s.reach,s.highReach,s.depthTolerance));
  assert(s.highSupport[2]&&!s.wall.blocked&&s.wall.stacked&&submitted.empty());
 }
 {
  //crest at the lip: level rays pass over the edge into open air
  std::vector<Point> road{{-2000,-2000*t25},{130,130*t25},{130,-3000},{4000,-3000}};Sweep s;
  drive(road,25,25*deg,{0,20*cosf(25*deg),20*sinf(25*deg)},s);
  assert(clear(s)&&!s.wall.blocked&&submitted.empty());
 }
 {
  //concave run-in, flat into an arc into the 25 degree line
  std::vector<Point> road{{-2000,0},{0,0}};
  for(int k=1;k<=17;++k){float a=k*1.5f*deg;road.push_back({150*sinf(a),150*(1-cosf(a))});}
  road.push_back({road.back().y+4000,road.back().z+4000*t25});Sweep s;
  drive(road,0,0,{0,20,0},s);
  assert(s.dLow[2]<s.reach&&!s.wall.blocked&&submitted.empty());
 }
 {
  //steady descent: the road falls away under level rays
  std::vector<Point> road{{-2000,2000*t25},{4000,-4000*t25}};Sweep s;
  drive(road,-25,-25*deg,{0,20*cosf(25*deg),-20*sinf(25*deg)},s);
  assert(clear(s)&&!s.wall.blocked&&submitted.empty());
  //a nose dipped well past the slope points the low ray into the road, still ground
  Sweep dive;drive(road,-45,0,{0,20*cosf(25*deg),-20*sinf(25*deg)},dive);
  assert(dive.dLow[2]<dive.reach&&!dive.wall.blocked&&submitted.empty());
 }
 {
  //a genuine wall forms the envelope and holds its taps for the wall response
  std::vector<Point> road{{-2000,0},{170,0},{170,400},{4000,400}};Sweep s;
  drive(road,0,0,{0,20,0},s);
  assert(s.wall.blocked&&s.wall.center&&!s.highSupport[2]&&submitted.empty());
 }
 {
  //a kerb face under the high ray taps at the full head-on closing speed
  std::vector<Point> road{{-2000,0},{170,0},{170,90},{230,90},{230,0},{4000,0}};Sweep s;
  drive(road,0,0,{0,20,0},s);
  assert(!s.wall.blocked&&submitted.size()==size_t(s.wallColumns));
  for(const auto& tap:submitted)assert(fabsf(tap.inwardSpeed-20)<1e-4f&&fabsf(tap.energyKJ-240)<1e-2f);
  //the same face met while the body travels 30 degrees upward closes at the travel's share into it
  Sweep rising;drive(road,0,0,{0,20*cosf(30*deg),20*sinf(30*deg)},rising);
  float expected=20*cosf(30*deg);
  assert(submitted.size()==size_t(rising.wallColumns));
  for(const auto& tap:submitted)assert(fabsf(tap.inwardSpeed-expected)<1e-3f
   &&fabsf(tap.energyKJ-0.5f*1200*expected*expected*0.001f)<1e-2f);
 }
 {
  //a curved deck rising 4 degrees past the body's travel closes under the 1.5 m/s tap floor,
  //while the dipped probe direction alone would have scored it as a crash
  NiVector3 travel{0,cosf(20*deg),sinf(20*deg)},face{0,-sinf(24*deg),cosf(24*deg)},dipped{0,cosf(25*deg),-sinf(25*deg)};
  float closing=ClosingSpeed(20,travel,dipped,face);
  assert(closing>0&&closing<1.5f&&20*fabsf(dipped.y*face.y+dipped.z*face.z)>10);
  //an obstacle face struck from either side scores the travel into it
  assert(fabsf(ClosingSpeed(20,{0,1,0},{0,1,0},{0,1,0})-20)<1e-4f&&ClosingSpeed(20,{0,-1,0},{0,1,0},{0,-1,0})==0);
  Frame reverse{.6f,.8f,-1,0,0,0,0,0,.016f,false};NiVector3 heading=Travel({nullptr,0,nullptr},reverse);
  assert(heading.x==-.6f&&heading.y==-.8f&&heading.z==0);
 }
 puts("bumper probe: 320 sweeps, ordered ray/impact calls, identity capture, 3/5 columns, actor/glide rejection PASS");
 puts("bumper probe: up-slope, dipped deck, crest, concave run-in, descent, wall, kerb, closing speed PASS");
}
'''
checks=[f'assert(x.{v}==y.{v});' for v in scalar if v!='wall']
for f in ['center','left','right','blocked','stacked','leftDistance','centerDistance','rightDistance']:checks.append(f'assert(x.wall.{f}==y.wall.{f});')
checks.append('for(int w=0;w<5;++w){'+''.join(f'assert(x.{v}[w]==y.{v}[w]);' for v in arrays if v!='colTap')+'}')
test=test.replace('CHECKS','\n'.join(checks))
with TemporaryDirectory() as folder:
 cpp=Path(folder)/'bumper.cpp';cpp.write_text(prefix+body+'}\n'+prod+test)
 for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']]:
  exe=Path(folder)/'bumper'
  subprocess.run(['g++','-std=c++17',*flags,'-I',str(root),str(cpp),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True)
