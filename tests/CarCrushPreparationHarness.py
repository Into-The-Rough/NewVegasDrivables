"""Execute demand policy and the production preparation/retirement update."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/CarCrush.cpp').read_text()


def function(signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include "drivables/CarCrushPreparation.h"
#include "src/BuildMode.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <functional>
#include <limits>
#include <string>
#define _countof(x) (sizeof(x)/sizeof((x)[0]))
using UInt32=unsigned;
struct NiVector3 { float x=0,y=0,z=0; };
namespace BodyDent { bool Finite(const NiVector3& p){return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);} }
NiVector3 Read(const NiVector3& p){return p;}
struct NiGeometryData { void* bufferData=nullptr;unsigned dirtyFlags=0;NiVector3* vertices=nullptr; };
struct Shape {
 unsigned m_flags=0;Shape* m_parent=nullptr;NiGeometryData* geometryData=nullptr;
 void SetGeometryData(NiGeometryData* data){geometryData=data;}
 void UpdateWorldBound(){}
};
struct NiNode { struct {NiVector3 translate;} m_transformWorld;unsigned m_flags=0;Shape* shape=nullptr;void UpdateUpwardPass(){} };
struct TESForm {unsigned refID=20;};
struct Ref {unsigned refID=0;NiVector3 position;TESForm* baseForm=nullptr;NiNode* root=nullptr;NiNode* GetRefNiNode(){return root;} };
struct PlayerCharacter {NiVector3 position;TESForm* parentCell=nullptr;static PlayerCharacter* GetSingleton();};
PlayerCharacter player;PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
struct TimeGlobal {float secondsPassed=.1f;static TimeGlobal* Get();};
TimeGlobal timer;TimeGlobal* TimeGlobal::Get(){return &timer;}
bool paused=false;
struct InterfaceManager {
 unsigned currentMode=1;
 static InterfaceManager* GetSingleton(){static InterfaceManager ui;ui.currentMode=paused?2:1;return &ui;}
};
template<class T> void NiReplaceObject(T** out,T* value){*out=value;}
template<class T> void NiReplaceObject(T** out,std::nullptr_t){*out=nullptr;}
namespace Drivables {
struct Config {bool carCrush=true,carCrushCollision=true;float carCrushDebugNudge=0;} s_cfgGlobal;
namespace CarCrushField {struct Belt{};constexpr unsigned kMaxBelts=8;}
namespace CarCrushContact {unsigned Take(CarCrushField::Belt*,unsigned){return 0;}void Reset(){} }
namespace CarCrushCollision {
 struct State{};
 bool writable=true;unsigned releases=0,updates=0;
 bool Release(State*& state){if(!state)return true;++releases;if(!writable)return false;state=nullptr;return true;}
 bool Update(State&,NiNode*,int&,int&,float,bool){++updates;return true;}
}
namespace CarCrush {
constexpr unsigned kCapacity=16;constexpr float kDiscoveryRange=1400;
struct Asset {struct View {NiVector3 positions[1];} shapes[1];std::string model="fixture.nif";};
struct Part {unsigned assetIndex=0,moved=0,sampleVertex=0;Shape* shape=nullptr;NiGeometryData* original=nullptr;NiGeometryData* current=nullptr;};
struct State {
 unsigned id=0,count=0,reports=0;std::uintptr_t identity=0;NiNode* root=nullptr;Asset* asset=nullptr;
 bool pressed=false,drivable=false,retiring=false,dirty=false;
 float nudge=0,age=0,redrawWait=0,contactLogWait=0,missLogWait=0;
 int frame=0,field=0;Part parts[1];CarCrushCollision::State* collision=nullptr;
};
State s_states[kCapacity];CarCrushPreparation::Demand s_preparation;
unsigned s_count=0,s_nextCandidate=0,s_bound=0,s_rejected=0,s_full=0,s_failureLogs=0,s_successLogs=0,s_lossLogs=0,s_scans=0,s_attempts=0,s_claiming=0;
unsigned s_candidates[256]{};
float s_scanWait=0,s_logWait=0,s_clock=0;NiVector3 s_scanOrigin;
bool s_ready=true,s_busy=false,s_reset=false;
struct {unsigned interior=0,gridSize=0,cells=0,attached=0,refs=0,models=0,matches=0,disabledAssets=0,outside=0,samples=0;
 struct {unsigned id=0,base=0,type=0;float distance=0;bool matched=false;char path[1]{};}model[1];} s_scanReport;
Asset asset;TESForm base;NiGeometryData originals[4],current[4];Shape shapes[4];NiNode roots[4];Ref refs[4];CarCrushCollision::State collisions[4];
unsigned scanned=0,bindings=0,lookups=0,shapeWalks=0,presses=0,deforms=0,available=1;
std::function<void()> bindCallback;
void Reset();void BeginFrame();void RequirePreparation(UInt32,const NiVector3&);void Update();
struct BusyGuard {~BusyGuard(){s_busy=false;if(s_reset)Reset();s_claiming=0;}};
Ref* Resolve(unsigned id){++lookups;return id>=1&&id<=4&&refs[id-1].root?&refs[id-1]:nullptr;}
Shape* FindShape(NiNode* root,const Asset::View&){++shapeWalks;return root->shape;}
Asset* AssetFor(TESForm*){return &asset;}
void Log(const char*,...){}
void Scan(const NiVector3& observer){++scanned;++s_scans;s_count=available;for(unsigned i=0;i<s_count;++i)s_candidates[i]=i+1;s_scanOrigin=observer;s_scanWait=.25f;}
bool Skipped(unsigned){return false;}void SkipRef(unsigned){}
bool Bind(State& state,Ref* ref,Asset& a){
 ++bindings;unsigned i=ref->refID-1;state.id=ref->refID;state.identity=(std::uintptr_t)ref;state.root=ref->root;state.asset=&a;state.count=1;
 state.parts[0]={0,0,0,ref->root->shape,&originals[i],&current[i]};state.parts[0].shape->geometryData=&current[i];
 state.collision=&collisions[i];state.nudge=s_cfgGlobal.carCrushDebugNudge;
 if(bindCallback)bindCallback();return true;
}
bool FieldIntact(const State&){return true;}
void Press(State&,const CarCrushField::Belt*,unsigned){++presses;}
bool Deform(State& state){++deforms;state.dirty=false;return true;}
'''

checks = r'''
void Clear()
{
 CarCrushCollision::writable=true;s_busy=false;Reset();
 s_cfgGlobal={};player.position={};timer.secondsPassed=.1f;paused=false;s_clock=0;s_ready=true;
 scanned=bindings=lookups=shapeWalks=presses=deforms=0;available=1;bindCallback={};
 CarCrushCollision::releases=CarCrushCollision::updates=0;
 for(unsigned i=0;i<4;++i){shapes[i]={};shapes[i].geometryData=&originals[i];roots[i]={};roots[i].shape=&shapes[i];refs[i]={i+1,{},&base,&roots[i]};}
}
void Tick(bool crusher=false)
{
 BeginFrame();if(crusher)RequirePreparation(100,{});Update();
}
}
}
int main()
{
 using namespace Drivables;
 {
  CarCrushPreparation::Demand d;
  auto advance=[&](float dt=.1f,bool pause=false,bool force=false){return d.Advance(0,0,0,1400,dt,pause,force);};
  assert(!advance());d.Observe(0,0,0,0);d.Observe(1,NAN,0,0);assert(!advance());
  d.Observe(10,1401,0,0);assert(!advance());d.Observe(10,1400,0,0);assert(advance()&&d.nearby==1&&d.first==10);
  d.Observe(11,0,0,0);assert(advance()&&d.nearby==2);
  d.BeginFrame();assert(advance(100,true)&&d.nearby==0);assert(advance(0));assert(advance(NAN));
  assert(advance(.5f));assert(!advance(.5f));assert(advance(.1f,false,true));
  d.Reset();assert(!advance());
  for(unsigned i=1;i<=kMaxAiSessions+1;++i)d.Observe(i,10000,0,0);
  assert(!advance()&&!d.overflow);d.Observe(1000,10000,0,0);assert(advance()&&d.overflow);
  d.Reset();assert(!d.overflow&&!d.Active());
 }
 using namespace CarCrush;
 Clear();for(unsigned i=0;i<600;++i)Tick();
 assert(!scanned&&!bindings&&!lookups&&!shapeWalks&&!CarCrushCollision::updates);
 RequirePreparation(100,{});BeginFrame();Update();assert(!scanned);
 RequirePreparation(100,{10000,0,0});Update();assert(!scanned);
 Tick(true);assert(scanned==1&&bindings==1&&s_states[0].id==1);
 assert(shapes[0].geometryData==&current[0]);
 for(unsigned i=0;i<4;++i)Tick();assert(s_states[0].id==1);
 paused=true;for(unsigned i=0;i<100;++i)Tick();assert(s_states[0].id==1);
 paused=false;for(unsigned i=0;i<11;++i)Tick();
 assert(!s_states[0].id&&shapes[0].geometryData==&originals[0]);
 unsigned oldScans=scanned,oldBindings=bindings,oldWalks=shapeWalks;
 for(unsigned i=0;i<100;++i)Tick();assert(scanned==oldScans&&bindings==oldBindings&&shapeWalks==oldWalks);
 Tick(true);assert(scanned==oldScans+1&&bindings==oldBindings+1);

 Clear();available=4;Tick(true);assert(bindings==2);Tick(true);assert(bindings==4);
 Clear();Tick(true);CarCrushCollision::writable=false;
 for(unsigned i=0;i<11;++i)Tick();assert(s_states[0].id&&s_states[0].retiring);
 unsigned oldReleases=CarCrushCollision::releases;Tick();assert(CarCrushCollision::releases==oldReleases+1);
 CarCrushCollision::writable=true;Tick();assert(!s_states[0].id);

 Clear();Tick(true);s_states[0].pressed=true;s_states[0].dirty=true;
 for(unsigned i=0;i<20;++i)Tick();
 assert(s_states[0].id==1&&s_states[0].pressed&&deforms==1&&presses==1&&CarCrushCollision::updates>0);
 assert(!CarCrushCollision::releases&&shapes[0].geometryData==&current[0]);

 Clear();s_cfgGlobal.carCrushDebugNudge=1;Tick();assert(bindings==1);
 Clear();RequirePreparation(100,{});Reset();Tick();assert(!bindings);
 Clear();Tick(true);s_cfgGlobal.carCrush=false;Tick();assert(!s_states[0].id&&!s_preparation.Active());
 Clear();bindCallback=[] {Reset();};Tick(true);assert(!s_busy&&!s_reset&&!s_states[0].id&&!s_preparation.Active());
 Clear();Tick(true);RequirePreparation(100,{});s_busy=true;Reset();assert(s_reset&&!s_preparation.Active());s_busy=false;Update();assert(!s_reset&&!s_states[0].id);
 Clear();timer.secondsPassed=0;Tick(true);assert(!bindings);timer.secondsPassed=.1f;Tick();assert(!bindings);
 Clear();player.position.x=NAN;Tick(true);assert(!bindings);
 std::puts("idle, activation, budgets, grace, pause, overflow, deferred release, retained crush and reset contracts passed");
}
'''

main = (ROOT / 'main.cpp').read_text()
loop = main[main.index('else if (msg->type == NVSEMessagingInterface::kMessage_MainGameLoop)'):]
assert loop.index('Drivables::CarCrush::BeginFrame();') < loop.index('Drivables::Update();') < loop.index('Drivables::CarCrush::Update();')

production = '\n'.join(function(s) for s in [
    'static void Release(State& state)', 'void BeginFrame()',
    'void RequirePreparation(', 'void Update()', 'void Reset()'
])
with TemporaryDirectory() as temp:
    cpp = Path(temp) / 'fixture.cpp'
    cpp.write_text(fixture + production + checks)
    for label, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = Path(temp) / label
        subprocess.run(['g++', '-std=c++20', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
