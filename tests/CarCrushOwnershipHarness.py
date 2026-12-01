"""Exercise production ownership entry point independently of pressure generation."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/CarCrush.cpp').read_text()

def function(signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
using UInt32=unsigned;
struct NiNode {};
struct NiTransform {};
struct Geometry {};
struct Shape {
 Geometry* geometryData=nullptr;
 void SetGeometryData(Geometry* p) { geometryData=p; }
};
struct Reference { NiNode* root=nullptr; NiNode* GetRefNiNode(){return root;} };
struct Part { unsigned assetIndex=0; Shape* shape=nullptr; Geometry* original=nullptr; Geometry* current=nullptr; };
struct Asset { unsigned shapes[1]{}; };
namespace CarCrushCollision {
 struct State { bool prepared=false,committed=false,healthy=true,available=true; };
 std::function<void()> callback;
 bool CanPrepare(State& state,NiNode*) {return state.available;}
 bool Prepare(State& state,NiNode*,NiTransform&) { state.prepared=true;if(callback)callback();return state.healthy; }
 bool Healthy(const State& state,NiNode*) { return state.prepared && state.healthy; }
 void Commit(State& state) { state.committed=true; }
}
struct State {
 unsigned id=0; std::uintptr_t identity=0; NiNode* root=nullptr;
 unsigned count=0; bool retiring=false,pressed=false,drivable=false;
 NiTransform frame; Asset* asset=nullptr; Part parts[1]; CarCrushCollision::State* collision=nullptr;
 unsigned generation=0;
};
struct Config { bool carCrush=true,carCrushCollision=true; } s_cfgGlobal;
State s_states[2]; bool s_ready=true,s_busy=false,s_reset=false;unsigned s_claiming=0;
Reference* live=nullptr; Shape* liveShape=nullptr; bool occupied=false,bumped=false,crushOK=true;
bool fieldOK=true;
unsigned resets=0,releases=0,handoffs=0,shatters=0;
std::function<void()> glassCallback;
void ShatterGlass(Reference* ref,const char*) { assert(ref==live && s_states[0].pressed);++shatters;if(glassCallback)glassCallback(); }
Reference* Resolve(unsigned) { return occupied ? nullptr : live; }
Shape* FindShape(NiNode*,unsigned){return liveShape;}
bool FieldIntact(const State&){return fieldOK;}
bool InitialiseField(State&){return true;}
void SkipRef(unsigned){}
void Log(const char*,...){}
void Release(State& state){++releases;state={};}
void Reset(){if(s_busy){s_reset=true;return;}++resets;s_reset=false;for(auto& state:s_states)if(state.id)Release(state);}
struct BusyGuard { ~BusyGuard(){s_busy=false;if(s_reset)Reset();s_claiming=0;} };
namespace OneBody {
 bool IsHull(unsigned){return true;}
 bool IsBumped(unsigned){return bumped;}
 bool CrushHull(unsigned){++handoffs;return crushOK;}
}
namespace BodyDeformation { void Relinquish(unsigned){} }
bool TryClaim(unsigned);
struct Fixture {
 NiNode root,replacement; Reference ref{&root}; Asset asset; Shape shape;
 Geometry old,next; CarCrushCollision::State collision;
 Fixture(){
  s_states[0]={};s_states[1]={};s_claiming=0;s_ready=true;s_busy=s_reset=false;s_cfgGlobal={};
  occupied=bumped=false;crushOK=fieldOK=true;resets=releases=handoffs=shatters=0;CarCrushCollision::callback={};glassCallback={};
  live=&ref;liveShape=&shape;shape.geometryData=&old;
  auto& state=s_states[0];state.id=7;state.identity=(std::uintptr_t)&ref;state.root=&root;
  state.count=1;state.drivable=true;state.asset=&asset;state.parts[0]={0,&shape,&old,&next};state.collision=&collision;
 }
};
'''
checks = r'''
int main(){
 { Fixture f;assert(TryClaim(7));assert(s_states[0].pressed && s_states[0].generation==0);
  assert(f.collision.prepared && f.collision.committed && handoffs==1 && f.shape.geometryData==&f.next);
  assert(TryClaim(7) && handoffs==1 && shatters==1);
 }
 { Fixture f;CarCrushCollision::callback=[&]{assert(s_busy && IsClaiming(7));assert(!TryClaim(7));Reset();assert(s_reset && resets==0 && IsClaiming(7));};
  assert(!TryClaim(7));assert(!s_busy && !s_reset && !IsClaiming(7) && resets==1 && handoffs==0 && !f.collision.committed && shatters==0);
 }
 { Fixture f;glassCallback=[&]{assert(s_busy && IsClaiming(7));assert(!TryClaim(7));Reset();assert(s_reset && resets==0);};
  assert(!TryClaim(7));assert(!s_busy && !s_reset && resets==1 && shatters==1 && f.collision.committed);
 }
 { Fixture f;glassCallback=[&]{f.ref.root=&f.replacement;};
  assert(!TryClaim(7));assert(shatters==1 && releases==1 && f.collision.committed);
 }
 { Fixture f;s_states[0].drivable=false;f.shape.geometryData=&f.next;
  assert(TryClaim(7));assert(shatters==1 && handoffs==0 && f.collision.committed);
 }
 { Fixture f;CarCrushCollision::callback=[&]{f.ref.root=&f.replacement;};
  assert(!TryClaim(7));assert(handoffs==0 && releases==1 && !f.collision.committed && f.shape.geometryData==&f.old);
 }
 { Fixture f;CarCrushCollision::callback=[&]{fieldOK=false;};
  assert(!TryClaim(7));assert(handoffs==0 && releases==1 && !f.collision.committed && shatters==0);
 }
 { Fixture f;occupied=true;assert(!TryClaim(7));assert(!f.collision.prepared && handoffs==0 && shatters==0); }
 { Fixture f;bumped=true;assert(TryClaim(7));assert(f.collision.prepared && f.collision.committed && handoffs==1); }
 { Fixture f;f.collision.healthy=false;assert(!TryClaim(7));assert(handoffs==0 && releases==1); }
 { Fixture f;crushOK=false;assert(!TryClaim(7));assert(!f.collision.committed && releases==1 && shatters==0); }
 { Fixture f;s_states[0].collision=nullptr;assert(!TryClaim(7));assert(handoffs==0); }
 { Fixture f;s_cfgGlobal.carCrushCollision=false;assert(!TryClaim(7));assert(handoffs==0); }
 { Fixture f;assert(TryClaim(7));f.collision.healthy=false;assert(!TryClaim(7));assert(handoffs==1); }
 { Fixture f;f.collision.available=false;assert(!TryClaim(7));
  assert(!releases && !f.collision.prepared && s_states[0].id==7);
  f.collision.available=true;assert(TryClaim(7));assert(handoffs==1);
 }
 std::puts("PASS: zero generation claim, glass shatters once on committed hull/wreck, recursive/reset callback, replaced root, occupied/unsupported refusal, quiet bumped handover, health check");
}
'''
with TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'ownership.cpp'
    cpp.write_text(fixture + function('static bool Intact(') + function('static bool Claim(')
                   + function('bool TryClaim(') + function('bool IsClaiming(') + checks)
    exe = Path(tmp) / 'ownership'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
