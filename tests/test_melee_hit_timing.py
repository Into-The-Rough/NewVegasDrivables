"""Exercise the actual target hooks at prediction and native hit-event boundaries."""

import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT/'drivables/RiderMelee.cpp').read_text()
start = source.index('\tstruct HitContext {')
hooks = source[start:source.index('\n\tvoid Install()', start)]
code = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <initializer_list>
#define __cdecl
#define __fastcall
struct TESObjectREFR { unsigned refID=1; };
struct Actor: TESObjectREFR {};
struct PlayerCharacter: Actor {
 bool deleted=false,disabled=false;
 bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;}
 static PlayerCharacter* GetSingleton();
} player, replacement;
static PlayerCharacter* livePlayer=&player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return livePlayer;}
struct NiVector3 {};
namespace Bumpers {struct Shot {};}
namespace Boots {struct Shot {};}
namespace RearLights {struct Shot {};}
namespace BodyDeformation {struct MeleeHit {};}
static unsigned s_mainThreadId=1,thread=1,s_logs=0;
static unsigned GetCurrentThreadId(){return thread;}
static struct {bool driving=false;} s_playerSession;
namespace RiderMeleeAccess {
 bool IsMainThread(){return GetCurrentThreadId()==s_mainThreadId;}
 bool PlayerDriving(){return s_playerSession.driving;}
}
static Actor actor,rider;
static TESObjectREFR car;
static Actor* nativeTarget=nullptr;
static Actor* riderTarget=nullptr;
static Actor* finalTarget=nullptr;
static bool skipQuery=false,reenter=false,reenterEffects=false,inNested=false,disableAfter=false,replaceAfter=false;
static unsigned nativeCalls=0,picks=0,hits=0;
static float reach=140,expectedReach=140;
static void Log(const char*,...){}
static Actor* RiderInReach(PlayerCharacter*,float){return riderTarget;}
static TESObjectREFR* HullAtAim(PlayerCharacter*,float value,NiVector3&,Bumpers::Shot&,Boots::Shot&,RearLights::Shot*,BodyDeformation::MeleeHit*) {
 assert(value==expectedReach);++picks;return &car;
}
static void HitHull(PlayerCharacter*,TESObjectREFR*,const NiVector3&,Bumpers::Shot,Boots::Shot,RearLights::Shot,BodyDeformation::MeleeHit);
static Actor* FacingTargetHook(Actor*,float);
static Actor* MeleeTargetHook(Actor*,void*);
static Actor* Facing(Actor*,float){return nativeTarget;}
static Actor* NativeHit(Actor* who) {
 ++nativeCalls;
 Actor* selected=skipQuery ? nullptr : FacingTargetHook(who,reach);
 if(reenter && !inNested){
  inNested=true;float saved=reach;reach=999;
  MeleeTargetHook(who,nullptr);FacingTargetHook(who,999);
  reach=saved;inNested=false;
 }
 if(disableAfter)player.disabled=true;
 if(replaceAfter)livePlayer=&replacement;
 return finalTarget ? finalTarget : selected;
}
static auto s_originalFacingTarget=&Facing;
static auto s_originalMeleeTarget=&NativeHit;
HOOKS
static void HitHull(PlayerCharacter* pc,TESObjectREFR*,const NiVector3&,Bumpers::Shot,Boots::Shot,RearLights::Shot,BodyDeformation::MeleeHit){
 ++hits;
 if(reenterEffects){
  reenterEffects=false;MeleeTargetHook(pc,nullptr);FacingTargetHook(pc,999);
 }
}
int main(){
 //start-of-swing and late prediction queries must remain observational
 for(float time:{0.f,.15f,.29f}){(void)time;assert(!FacingTargetHook(&player,reach));}
 assert(!hits&&!picks&&!s_hitContext);
 assert(!MeleeTargetHook(&player,nullptr));assert(hits==1&&picks==1&&!s_hitContext);
 for(int i=0;i<4;++i)FacingTargetHook(&player,reach);
 assert(hits==1);
 reenter=true;reenterEffects=true;
 MeleeTargetHook(&player,nullptr);assert(hits==2&&picks==2&&!s_hitContext);
 reenter=false;
 nativeTarget=&actor;assert(MeleeTargetHook(&player,nullptr)==&actor);nativeTarget=nullptr;
 riderTarget=&rider;assert(FacingTargetHook(&player,reach)==&rider);
 assert(MeleeTargetHook(&player,nullptr)==&rider);riderTarget=nullptr;
 finalTarget=&actor;assert(MeleeTargetHook(&player,nullptr)==&actor);finalTarget=nullptr;
 skipQuery=true;MeleeTargetHook(&player,nullptr);skipQuery=false;
 disableAfter=true;MeleeTargetHook(&player,nullptr);disableAfter=false;player.disabled=false;
 replaceAfter=true;MeleeTargetHook(&player,nullptr);replaceAfter=false;livePlayer=&player;
 player.deleted=true;MeleeTargetHook(&player,nullptr);player.deleted=false;
 s_playerSession.driving=true;MeleeTargetHook(&player,nullptr);s_playerSession.driving=false;
 thread=2;MeleeTargetHook(&player,nullptr);thread=1;
 MeleeTargetHook(&actor,nullptr);MeleeTargetHook(nullptr,nullptr);
 reach=std::numeric_limits<float>::quiet_NaN();MeleeTargetHook(&player,nullptr);reach=expectedReach;
 assert(hits==2&&picks==2&&!s_hitContext);
 MeleeTargetHook(&player,nullptr);assert(hits==3&&picks==3&&!s_hitContext);
 assert(nativeCalls>10);
 puts("PASS: prediction has no damage; one impact per native hit event; chained actor/rider priority, cancellation, identity/thread/driving gates and nested queries/effects");
}
'''.replace('HOOKS', hooks)

with tempfile.TemporaryDirectory(prefix='drivables-hit-timing-') as temp:
    path = Path(temp)/'timing.cpp'
    path.write_text(code)
    exe = Path(temp)/'timing'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
