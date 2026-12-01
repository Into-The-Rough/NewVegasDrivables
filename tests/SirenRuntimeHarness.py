#!/usr/bin/env python3
"""exercise the siren's beacon alternation, light ownership and sound lifetime."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
ROOT=Path(__file__).resolve().parents[1]
source=(ROOT/'drivables/Siren.cpp').read_text()
body=source[source.index('namespace Drivables::Siren'):]
fixture=r'''
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
using UInt8=unsigned char;
using UInt32=uintptr_t;
struct NiVector3 { float x=0,y=0,z=0; NiVector3()=default; NiVector3(float X,float Y,float Z):x(X),y(Y),z(Z){} };
struct NiColor { float r=0,g=0,b=0; NiColor()=default; NiColor(float R,float G,float B):r(R),g(G),b(B){} };
struct NiMatrix33 { float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}}; };
struct NiFixedString { const char* value; static NiFixedString Intern(const char* n){return {n};} };
struct NiAVObject {
 enum {kNiFlag_DisplayObject=2,kNiFlag_IsPointLight=0x20000000,kNiFlag_DoneInitLights=0x40000000};
 UInt32 m_flags=1; NiMatrix33 rot; NiVector3 world; unsigned updates=0;
 void SetHidden(bool h){m_flags=h?(m_flags|1):(m_flags&~1);}
 void Hide(){SetHidden(true);} void Show(){SetHidden(false);}
 NiMatrix33& WorldRotate(){return rot;} NiVector3& WorldTranslate(){return world;}
};
struct NiNode { NiAVObject glows[2]; bool loaded=true;
 NiAVObject* GetObjectByName(NiFixedString* key){ if(!loaded)return nullptr;
  return !strcmp(key->value,"SirenGlowL")?&glows[0]:!strcmp(key->value,"SirenGlowR")?&glows[1]:nullptr;} };
struct TESForm { UInt32 refID=42; bool GetIsReference(){return true;} };
struct TESObjectREFR:TESForm { NiNode* root=nullptr; void* parentCell=(void*)1; bool deleted=false;
 NiNode* GetRefNiNode(){return root;} bool IsDeleted(){return deleted;} };
NiNode rootA,rootB;
TESObjectREFR car;
TESForm* LookupForm(UInt32 id){return id==car.refID?&car:nullptr;}
unsigned sceneUpdates=0;
namespace Drivables { void UpdateSceneObject(UInt8* o){++sceneUpdates;++reinterpret_cast<NiAVObject*>(o)->updates;} }
struct NiPointLight:NiAVObject {
 long m_uiRefCount=0; NiColor ambientColor,diffuseColor; NiVector3 local;
 float fadeValue=0,radius=0,radius0E4=0;void* baseLight=nullptr;void* obj0EC=nullptr;bool resetTraits=false;int extraFlags=0;
 static NiPointLight* Create();
 NiVector3& LocalTranslate(){return local;}
};
unsigned creates=0,queues=0,updates=0;
NiPointLight* NiPointLight::Create(){++creates;return new NiPointLight;}
long InterlockedIncrement(long* n){return ++*n;}
struct LightingData {NiPointLight* light=nullptr;};
struct ShadowSceneNode {
 LightingData data;NiPointLight* pending=nullptr;bool active=false;
 static ShadowSceneNode* current;
 static ShadowSceneNode* GetSingleton(){return current;}
 LightingData* FindPointLight(NiPointLight* p){return active&&data.light==p?&data:nullptr;}
 LightingData* QueuePointLight(NiPointLight* p,bool dynamic){if(!dynamic||pending)std::abort();++queues;pending=p;data.light=p;return &data;}
 void UpdateQueuedLight(LightingData* d){if(d!=&data||!active)std::abort();++updates;}
 void Flush(){active=pending!=nullptr||active;pending=nullptr;}
};
ShadowSceneNode scene;
ShadowSceneNode* ShadowSceneNode::current=&scene;
struct Sound { UInt32 soundKey=0xFFFFFFFF; bool playing=false; void Play(){playing=true;} };
struct BSGameSound { enum {kFlag_2D=1,kFlag_Loop=0x10,kFlag_UnkBit8=0x100}; };
unsigned inits=0,plays=0; UInt32 lastFlags=0; const char* lastPath=nullptr;
struct BSAudioManager { static BSAudioManager* Get(){static BSAudioManager m;return &m;}
 void InitSoundPath(Sound& s,const char* path,UInt32 flags){++inits;lastPath=path;lastFlags=flags;s.soundKey=0x77;} };
struct BSWin32Audio { static BSWin32Audio* Get(){static BSWin32Audio a;return &a;} };
unsigned fades=0,stops=0,lastFadeMs=0;
template<typename R> R ThisCall(UInt32 address,Sound* s){if(address!=0xAD88F0)std::abort();++stops;s->soundKey=0xFFFFFFFF;return R(true);}
template<typename R> R ThisCall(UInt32 address,Sound* s,unsigned ms){if(address!=0xAD8DA0)std::abort();++fades;lastFadeMs=ms;s->soundKey=0xFFFFFFFF;return R(true);}
namespace Drivables {void Log(const char*,...){} }
float lastDb=1000;
namespace Drivables::SoundPlayback {bool StartCueLoop(Sound& s,const char* path,float db){BSAudioManager::Get()->InitSoundPath(s,path,BSGameSound::kFlag_2D|BSGameSound::kFlag_UnkBit8|BSGameSound::kFlag_Loop);lastDb=db;s.Play();return true;} }
#include "drivables/Siren.h"
#include "dynamics/SirenPolicy.h"
'''
tests=r'''
using namespace Drivables::Siren;
void Check(bool value,const char* name){if(!value){printf("FAIL %s\n",name);std::exit(1);}printf("PASS %s\n",name);}
bool Lit(NiNode& r,int i){return !(r.glows[i].m_flags&1);}
int main(){
 Check(LampAt(0)==kLeft&&LampAt(1.0f/12)==kDark&&LampAt(6.0f/12)==kRight&&LampAt(-1)==kDark&&LampAt(NAN)==kDark,"pattern double-flashes each side and rejects bad clocks");
 Check(Advance(0.9f,0.2f)>0.09f&&Advance(0.9f,0.2f)<0.11f&&Advance(0.5f,NAN)==0.5f&&Advance(0.5f,-1)==0.5f,"clock wraps a cycle and ignores bad deltas");
 unsigned lefts=0,rights=0; for(unsigned i=0;i<kSteps;++i){Lamp l=LampAt((i+.5f)/kStepRate);lefts+=l==kLeft;rights+=l==kRight;}
 Check(lefts==2&&rights==2,"each beacon flashes twice per cycle");
 car.root=&rootA;
 Release();Reset();Check(!inits&&!sceneUpdates&&!stops,"idle release and reset touch nothing");
 Check(Toggle(&car,"siren.wav",-8)&&inits==1&&lastFlags==(BSGameSound::kFlag_2D|BSGameSound::kFlag_UnkBit8|BSGameSound::kFlag_Loop)&&!strcmp(lastPath,"siren.wav"),"toggle starts the authored loop");
 Check(lastDb==-8,"the loop starts as a cue loop at the siren level");
 Update(&car,.01f);
 Check(Lit(rootA,0)&&!Lit(rootA,1)&&creates==1&&queues==1,"first flash lights the left beacon and queues one light");
 Check(s_light->diffuseColor.r==1.0f&&s_light->diffuseColor.b<.1f,"left beacon spills red");
 Check(std::fabs(s_light->world.z-kLightLift)<1e-4f,"light sits above the lit beacon");
 unsigned before=sceneUpdates; Update(&car,.01f);Check(sceneUpdates==before,"a steady lamp republishes nothing");
 scene.Flush();
 Update(&car,1.0f/12);Check(!Lit(rootA,0)&&!Lit(rootA,1)&&(s_light->m_flags&1),"dark step hides both beacons and the light");
 Update(&car,5.0f/12);Check(!Lit(rootA,0)&&Lit(rootA,1)&&s_light->diffuseColor.b==1.0f,"hand-over lights the right beacon blue");
 Check(creates==1&&queues==1,"the one light is reused across flashes");
 for(int i=0;i<24;++i)Update(&car,1.0f/12);
 Check(sceneUpdates<=before+2+24*2,"glow updates stay bounded by lamp changes");
 car.root=&rootB;Update(&car,.001f);
 Check(Lit(rootB,0)==(LampAt(s_clock)==kLeft)&&Lit(rootB,1)==(LampAt(s_clock)==kRight),"a reloaded model is re-applied");
 Check(!Toggle(&car,"siren.wav",-8)&&fades==1&&lastFadeMs==kReleaseMs,"second press fades the loop out");
 Check(!Lit(rootB,0)&&!Lit(rootB,1)&&(s_light->m_flags&1),"switching off darkens beacons and light");
 Toggle(&car,nullptr,-8);Check(inits==1,"a disabled loop still runs the beacons silently");
 Update(&car,.01f);Check(Lit(rootB,0),"silent siren still flashes");
 car.deleted=true;Update(&car,.01f);car.deleted=false;
 Check(!Lit(rootB,0)&&!Lit(rootB,1)&&!s_on,"a deleted vehicle resets the siren");
 Toggle(&car,"siren.wav",-8);Release();Check(fades==2&&!s_on,"release fades a running siren");
 Toggle(&car,"siren.wav",-8);Reset();Check(stops==1&&!s_on,"reset hard-stops a running siren");
 rootB.loaded=false;Toggle(&car,"siren.wav",-8);Update(&car,.01f);Check(s_on&&(s_light->m_flags&1),"a model without beacons keeps only the sound");
 return 0;
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'harness.cpp'
    cpp.write_text(fixture+body+tests)
    exe=Path(tmp)/'harness'
    subprocess.run(['g++','-std=c++17','-O1','-Wall','-Wno-unused-function','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
