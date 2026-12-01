"""Exercise the production loop camera against scene and ride boundaries."""
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/LoopCamera.cpp').read_text()
source = re.sub(r'^#include "[^"\n]+"\n', '', source, flags=re.M)
stubs = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
using UInt32=uint32_t; using UInt8=uint8_t; using SInt32=int32_t;
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default; NiVector3(float a,float b,float c):x(a),y(b),z(c){} };
struct TESForm { UInt32 refID=0; };
struct TESObjectREFR : TESForm { TESForm* baseForm=nullptr; NiVector3 position; } vehicle, track;
struct NiAVObject { struct { struct { float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}}; } rotate; } m_transformWorld; } root;
#include "drivables/SceneQueries.h"
#include "drivables/LoopCamera.h"
namespace Drivables {
 UInt32 frame=100,epoch=0;
 UInt32 DrivablesFrame(){return frame;}
 UInt8 body=0,*s_hkBody=&body;
 NiAVObject* s_hkRoot=&root;
 struct { bool driving=true; UInt32 vehRefID=42; struct { unsigned phase=0; } transition; } s_playerSession;
 unsigned s_mountPhase=0;
 template<class... T> void Log(const char*,T...){}
 namespace SupportRide { bool engaged=true; float surfaceUp=.3f; bool SurfaceUp(float& out){out=surfaceUp;return engaged;} }
 namespace Racing { unsigned resolves=0; UInt32 ResolveForm(const char* name,unsigned low){assert(!std::strcmp(name,"New Vegas Drivables.esm"));++resolves;return 0x29000000|low;} }
 namespace RideContinuation { unsigned CapturePlayer(TESObjectREFR*){return epoch;} bool CurrentPlayer(unsigned token){return token==epoch;} }
 constexpr UInt8 LAYER_CAMERAPICK=37;
 UInt32 VehicleFilterInfo(TESObjectREFR* ref,UInt8 layer){assert(ref==&vehicle && layer==37);return 37;}
 namespace SceneQueries {
  unsigned calls=0; bool hit=true,complete=true,reset=false,reenter=false,handoff=false;
  bool ProbeRay(const Context& context,const RayRequest& request,const RayOutputs& out){
   ++calls; assert(context.driveBody==s_hkBody && context.frame==frame);
   assert(request.ignoreA==vehicle.refID && request.skipDriveBody && request.filterInfo==37);
   if(reenter){reenter=false;LoopCamera::Update(&vehicle,1.f/60);}
   if(reset){reset=false;LoopCamera::Reset();}
   if(handoff){handoff=false;++epoch;}
   *out.fraction=.333f;*out.complete=complete;*out.owner=hit?&track:nullptr;return hit;
  }
 }
}
'''
checks = r'''
int main(){
 using namespace Drivables;
 TESForm building{0x00138E10},small{0x29011C5D},big{0x29011C60},foreign{0x28011C5D};
 vehicle.refID=42;track.baseForm=&building;
 auto step=[&](float speed,float dt){++frame;vehicle.position.x+=speed*dt;LoopCamera::Update(&vehicle,dt);};
 auto view=[&](){NiVector3 at,target;float weight=0;return LoopCamera::View(at,target,weight);};
 for(float dt:{1.f/30,1.f/60,1.f/144}){
  LoopCamera::Reset();LoopCamera::Update(&vehicle,dt);
  for(unsigned i=0;i<300;++i){step(i<200?700:0,dt);assert(!view());}
  track.baseForm=&foreign;step(700,dt);assert(!view());track.baseForm=&building;
 }
 for(TESForm* base:{&small,&big}){
  track.baseForm=base;
  for(float dt:{1.f/30,1.f/60,1.f/144}){
   LoopCamera::Reset();LoopCamera::Update(&vehicle,dt);
   for(unsigned i=0;i<300;++i)step(700,dt);
   assert(view() && LoopCamera::s_state.active);
   float weight=LoopCamera::s_state.weight;
   unsigned casts=SceneQueries::calls;
   LoopCamera::Update(&vehicle,dt);
   assert(LoopCamera::s_state.weight==weight && SceneQueries::calls==casts);
   for(float t=0;t<.3f;t+=dt)step(0,dt);
   assert(!LoopCamera::s_state.active);
   for(float t=0;t<2.f;t+=dt)step(0,dt);
   assert(!view());
   step(700,dt);assert(view());
   SupportRide::surfaceUp=.95f;step(700,dt);assert(!LoopCamera::s_state.active);
   SupportRide::surfaceUp=.3f;
  }
 }
 assert(Racing::resolves==2);
 LoopCamera::Reset();LoopCamera::Update(&vehicle,.02f);
 ++frame;vehicle.position.z+=10;LoopCamera::Update(&vehicle,.02f);
 assert(view()); //vertical motion still counts on the loop's side
 track.baseForm=&building;step(700,.02f);assert(!LoopCamera::s_state.active);
 track.baseForm=&small;step(700,.02f);assert(view());
 SceneQueries::complete=false;step(700,.02f);assert(!LoopCamera::s_state.active);SceneQueries::complete=true;
 SceneQueries::reenter=true;step(700,.02f);assert(view() && !LoopCamera::s_busy);
 SceneQueries::reset=true;step(700,.02f);assert(!view() && !LoopCamera::s_busy);
 step(700,.02f);SceneQueries::handoff=true;step(700,.02f);assert(!view());
 step(700,.02f);step(700,.02f);assert(view());
 s_playerSession.vehRefID=43;assert(!view());LoopCamera::Update(&vehicle,.02f);assert(!view());s_playerSession.vehRefID=42;
 step(700,.02f);step(700,.02f);assert(view());
 s_playerSession.driving=false;assert(!view());s_playerSession.driving=true;
 s_playerSession.transition.phase=1;assert(!view());s_playerSession.transition.phase=0;
 s_mountPhase=1;assert(!view());s_mountPhase=0;
 frame+=3;assert(!view());LoopCamera::Update(&vehicle,.02f);assert(!view());
 step(700,.02f);assert(view());step(100000,.02f);assert(!view());
 step(700,.02f);step(700,.02f);assert(view());
 vehicle.position.z=std::numeric_limits<float>::quiet_NaN();step(700,.02f);assert(!view());
 puts("PASS loop camera: building wedge excluded, both authored loops, stall release, rates, duplicate frames, owner changes, stale poses and query reentry/reset");
}
'''
with tempfile.TemporaryDirectory(prefix='buggy-loop-camera-') as directory:
    cpp = Path(directory) / 'loop.cpp'
    cpp.write_text('#include <initializer_list>\n' + stubs + source + checks)
    for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-pie', '-no-pie'])]:
        exe = Path(directory) / name
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
