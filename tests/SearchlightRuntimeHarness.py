#!/usr/bin/env python3
"""exercise production light ownership, queue grace and mode cleanup."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'drivables/Searchlight.cpp').read_text()
body=source[source.index('namespace Drivables::Searchlight'):source.index('\n\tvoid Update(TESObjectREFR*')]+ '\n}\n'
fixture=r'''
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
using UInt32=uintptr_t;
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default; NiVector3(float X,float Y,float Z):x(X),y(Y),z(Z){} };
struct NiFixedString { const char* value; static NiFixedString Intern(const char* n){return {n};} };
struct NiAVObject { enum {kNiFlag_DisplayObject=2,kNiFlag_IsPointLight=0x20000000,kNiFlag_DoneInitLights=0x40000000}; bool hidden=true; void Hide(){hidden=true;} void Show(){hidden=false;} };
struct NiNode { NiAVObject beam; bool loaded=true; NiAVObject* GetObjectByName(NiFixedString*){return loaded?&beam:nullptr;} };
struct TESForm { UInt32 refID=42; bool GetIsReference(){return true;} };
struct TESObjectREFR:TESForm { NiNode root; NiNode* GetRefNiNode(){return &root;} };
TESObjectREFR hull;
TESForm* LookupForm(UInt32 id){return id==hull.refID?&hull:nullptr;}
unsigned creates=0,queues=0,updates=0,rays=0;
bool queryComplete=true;
constexpr unsigned LAYER_CAMERAPICK=37;
UInt32 VehicleFilterInfo(TESObjectREFR*,unsigned layer){return layer;}
bool ProbeRay(float,float,float,float,float,float,UInt32,float* fraction,void*,void*,void*,void*,NiVector3* normal,bool,bool* complete){++rays;*fraction=.5f;*normal={0,0,1};*complete=queryComplete;return queryComplete;}
struct NiPointLight:NiAVObject {
 long m_uiRefCount=0; UInt32 m_flags=0; NiVector3 ambientColor,diffuseColor,local,world;
 float fadeValue=0,radius=0,radius0E4=0;void* baseLight=nullptr;void* obj0EC=nullptr;bool resetTraits=false;int extraFlags=0;
 static NiPointLight* Create(){++creates;return new NiPointLight;}
 NiVector3& LocalTranslate(){return local;} NiVector3& WorldTranslate(){return world;}
};
long InterlockedIncrement(long* n){return ++*n;}
struct LightingData {NiPointLight* light=nullptr;};
struct ShadowSceneNode {
 LightingData data;NiPointLight* pending=nullptr;bool active=false;
 static ShadowSceneNode* current;
 static ShadowSceneNode* GetSingleton(){return current;}
 LightingData* FindPointLight(NiPointLight* p){return active&&data.light==p?&data:nullptr;}
 LightingData* QueuePointLight(NiPointLight* p,bool dynamic){if(!dynamic||pending)std::abort();++queues;pending=p;data.light=p;return &data;}
 void UpdateQueuedLight(LightingData* d){if(d!=&data||!active)std::abort();++updates;}
 void Flush(){active=pending!=nullptr;pending=nullptr;}
};
ShadowSceneNode scene,scene2;
ShadowSceneNode* ShadowSceneNode::current=&scene;
namespace Drivables {void CornerMessage(const char*){}void Log(const char*,...){} }
#include "drivables/Searchlight.h"
#include "dynamics/Searchlight.h"
'''
tests=r'''
using namespace Drivables::Searchlight;
void Check(bool value,const char* name){if(!value){printf("FAIL %s\n",name);std::exit(1);}printf("PASS %s\n",name);}
int main(){
 Gate(false);Cycle(&hull);Check(s_mode==kOff&&creates==0,"blocked input allocates no light");
 Gate(true);Cycle(&hull);Check(s_mode==kAim,"first press enters aim");
 s_directionValid=true;s_end={1,2,3};s_distance=1000;s_hit=true;Light(.1f);
 Check(creates==1&&queues==1&&!s_pool->hidden,"first surface queues one native point light");
 Light(.1f);Check(queues==1,"pending native queue is not duplicated");
 scene.Flush();Light(.1f);Check(queues==1&&updates==1,"registered source reuses native lighting data");
 auto refreshes=updates;
 for(unsigned frame=0;frame<6;++frame){
  s_end.x+=10;Light(1.f/120);
  Check(s_pool->world.x==s_end.x && s_pool->local.x==s_end.x,"pool moves on every frame between membership refreshes");
 }
 Check(updates==refreshes && queues==1,"smooth motion does not force a membership rebuild or requeue each frame");
 for(unsigned frame=0;frame<6;++frame){
  NiVector3 origin(float(frame),0,500);
  Check(TraceBeam(&hull,origin) && s_end.x==float(frame),"beam endpoint follows every collision query");
 }
 Check(rays==6,"no old 20 Hz ray timer remains");
 s_end={1,2,3};
 Cycle(&hull);Check(s_mode==kHold&&s_hold.z==3,"hold captures the verified beam endpoint");
 Gate(false);Check(s_pool->hidden&&hull.root.beam.hidden,"menu suspension hides pool and beam");
 Gate(true);Light(.1f);Check(creates==1&&queues==1&&!s_pool->hidden,"resume reuses the existing source");
 Cycle(&hull);Check(s_mode==kOff&&s_pool->hidden,"third press clears illumination");
 Cycle(&hull);s_hit=true;Light(.1f);Check(creates==1&&queues==1,"repeated toggles never allocate more sources");
 s_hit=false;Light(.1f);Check(s_pool->hidden,"no surface produces no floating pool");
 s_hit=true;Light(.01f);queryComplete=false;
 Check(!TraceBeam(&hull,{0,0,500}) && s_pool->hidden && hull.root.beam.hidden,"failed per-frame query hides both pool and beam");
 queryComplete=true;
 Reset();Check(s_mode==kOff&&s_hullID==0&&s_pool->hidden,"ride/world reset releases ownership of aircraft");
 ShadowSceneNode::current=&scene2;Gate(true);Cycle(&hull);s_hit=true;Light(.1f);
 Check(creates==1&&queues==2&&scene2.pending==s_pool,"new world requeues the same retained source");
 scene2.Flush();Reset();hull.root.loaded=false;Gate(true);Cycle(&hull);
 Check(s_mode==kOff&&creates==1,"missing model cannot enable an orphaned light");
 ShadowSceneNode::current=nullptr;Reset();Check(true,"unavailable scene cleanup is safe");
}
'''
with TemporaryDirectory(prefix='searchlight-contract-') as temp:
    cpp=Path(temp)/'test.cpp'; exe=Path(temp)/'test'
    cpp.write_text(fixture+body+tests)
    subprocess.run(['g++','-std=c++17','-O2','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
