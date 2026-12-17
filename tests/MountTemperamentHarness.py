"""Replay actual fright/health/rear/bolt ownership and core calls against frozen code."""
from pathlib import Path
import argparse, re, subprocess
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--native',action='store_true');p.add_argument('--source',type=Path);args=p.parse_args()
WORK=ROOT/'build/core_to_5000/mount_temperament/replay'/('native' if args.native else 'host');WORK.mkdir(parents=True,exist_ok=True)
BASELINE='a15ca2e3'
old=subprocess.check_output(['git','show',BASELINE+':Drivables.cpp'],cwd=ROOT,text=True)
current=(args.source or ROOT/'Drivables.cpp').read_text()
if 'MountTemperament::PollHealth(' not in current:current=(ROOT/'build/core_to_5000/mount_temperament/integration_preview/Drivables.cpp').read_text()
current=current.replace("s_cur->planarMotion.speed", "s_cur->speed")
def fn(s,m):
 a=s.index(m);b=s.index('{',a);i=b;d=1
 while d:i+=1;d+=(s[i]=='{')-(s[i]=='}')
 return s[a:i+1]
def strip(s):return '\n'.join(l for l in s.splitlines() if not l.startswith(('#include','#pragma once')))
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdarg>
#include <cstring>
#include <string>
#include <vector>
#include <limits>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#endif
#include "drivables/Config.h"
#include "drivables/MountTemperament.h"
#include "drivables/MountAbility.h"
#include "drivables/HorseExperiencePolicy.h"
#include "drivables/LivingMount.h"
struct NiVector3 {float x=0,y=0,z=0;};
void Event(const char*);
struct ActorValueOwner {float health=100;float GetActorValue(UInt32 av){assert(av==16);Event("health");return health;}};
class Actor {public:UInt32 refID=0;NiVector3 position;ActorValueOwner avOwner;};
class PlayerCharacter:public Actor {public:Actor* foe=nullptr;Actor* GetCombatTarget(){Event("target");return foe;}};
constexpr UInt32 kAVCode_Health=16;
namespace Drivables {
struct Bank {MountTemperament::State mountTemperament;bool driving=true;Config cfg;float heading=0,speed=0;struct{float steer=0;}actions;}bank,*s_cur=&bank;
Actor mount,enemy;PlayerCharacter player;
std::vector<std::string> calls;
unsigned bits(float v){unsigned out;memcpy(&out,&v,4);return out;}
std::vector<unsigned> Snapshot(const LivingMount::Input& c){auto& s=bank.mountTemperament;return {bits(s.riderControl),bits(s.seconds),bits(s.away),bits(s.cooldown),unsigned(s.rear),bits(s.healthSeen),bits(c.forward),bits(c.reverse),bits(c.brake),bits(c.steer),unsigned(c.sprint),unsigned(c.coast),bits(c.cap),bits(c.sweepYaw)};}
void Log(const char* format,...){char text[512];va_list ap;va_start(ap,format);vsnprintf(text,sizeof(text),format,ap);va_end(ap);Event(text);}
namespace HorseReactions {int side=99; void Frighten(unsigned,float,int dir=0){side=dir;}}
namespace HorseOwnership {HorseExperiencePolicy::State Experience(UInt32 id){Event("experience");auto value=HorseExperiencePolicy::Generate(id);value.bond=(id%11)*1000;return value;}}
}
void Event(const char* text){auto& s=Drivables::bank.mountTemperament;char line[1024];snprintf(line,sizeof(line),"%s|%08x,%08x,%08x,%08x,%u,%08x",text,Drivables::bits(s.riderControl),Drivables::bits(s.seconds),Drivables::bits(s.away),Drivables::bits(s.cooldown),unsigned(s.rear),Drivables::bits(s.healthSeen));Drivables::calls.emplace_back(line);}
'''+strip((ROOT/'drivables/MountTemperament.cpp').read_text())+'\n'
fields={'s_livingMountPanicControl':'mountTemperament.riderControl','s_livingMountPanicAway':'mountTemperament.away','s_livingMountPanicCooldown':'mountTemperament.cooldown','s_livingMountPanicRear':'mountTemperament.rear','s_livingMountHealthSeen':'mountTemperament.healthSeen','s_livingMountPanic':'mountTemperament.seconds','s_driving':'driving','s_cfg':'cfg','s_heading':'heading','s_speed':'speed','s_actions':'actions'}
fixture+='\n'.join(f'#define {a} (s_cur->{b})' for a,b in fields.items())+'\n'
for ns,text in [('Frozen',old),('Bridge',current)]:
 fixture+='namespace Drivables::'+ns+' {\n'+fn(text,'static void FrightenLivingMount(').replace('s_cur->livingMountPanicControl','s_cur->mountTemperament.riderControl')+'\n'
 reset=fn(text,'void ResetMountKickContext(');end=reset.index('s_livingMountSwimming') if ns=='Frozen' else reset.index('s_livingMountSwimming')
 fixture+='void Reset(){'+reset[reset.index('{')+1:end]+'}\n'
 for method,marker,rear in [('Player','static void UpdateLivingMount(','panicRear'),('Ai','static void UpdateAiLivingMount(','aiPanicRear')]:
  src=fn(text,marker)
  if ns=='Frozen':
   a=src.index('if (s_livingMountPanicCooldown > 0)');b=src.index('s_livingMountHealthSeen = mountHealth;',a)+len('s_livingMountHealthSeen = mountHealth;');poll=src[a:b]
   a=src.index('bool '+rear+' =');b=src.index('s_livingMountPanicRear = false;',a)+len('s_livingMountPanicRear = false;');take=src[a:b]
   bolt=fn(src,'if (s_livingMountPanic > 0').replace('s_cur->livingMountPanicControl','s_cur->mountTemperament.riderControl')
   if method=='Ai':take+='\naiPanicRear=aiPanicRear&&MountAbility::Rear(s_cfg);'
  else:
   def call(m):
    a=src.index('MountTemperament::'+m+'(');b=src.index(';',a)+1;return src[a:b]
   poll=call('PollHealth');take='bool '+rear+' = '+call('TakeRear');bolt=call('ApplyBolt')
  fixture+='bool '+method+'''(LivingMount::Input& command,bool actionLocked,bool actionCoasts,bool onGround,bool s_livingMountJumping,bool rearReady,unsigned s_mountPhase,float steer,float dt){Actor* mount=&Drivables::mount;PlayerCharacter* pc=&player;\n'''+poll+'\n'+take+'\n'+bolt+'\n'
  if method=='Ai':fixture+='if(aiPanicRear)command=LivingMount::Input();\n'
  fixture+='return '+rear+';\n}\n'
 fixture+='}\n'
fixture+='\n'.join('#undef '+a for a in fields)+'\n'
fixture+=r'''
using namespace Drivables;
void Prepare(unsigned i){
 bank={};mount={};enemy={};player={};mount.refID=0x400+i;mount.position={float(int(i%17)-8)*7,float(int(i%13)-6)*5,3};enemy.position={18,60,9};
 mount.avOwner.health=float(i%97);player.foe=i%3==0?&enemy:i%3==1?&mount:nullptr;
 auto& s=bank.mountTemperament;s.riderControl=float(i%11)*.1f;s.seconds=i%4==0?0:float(i%17)*.03f;s.away=float(int(i%63)-31)*.1f;s.cooldown=i%3==0?0:float(i%7)*.01f;s.rear=i%3==0;s.healthSeen=i%5==0?-1:float(i%107);
 bank.driving=i%7!=0;bank.cfg.livingMount=i%11!=0;bank.cfg.horseAppearance=i%13!=0;bank.heading=float(int(i%61)-30)*.1f;bank.speed=float(int(i%7)-3)*.25f;bank.actions.steer=float(int(i%9)-4)*.25f;
 if(i%97==0)s.healthSeen=std::numeric_limits<float>::quiet_NaN();if(i%89==0)mount.avOwner.health=std::numeric_limits<float>::quiet_NaN();if(i%83==0)s.seconds=-.01f;
 calls.clear();
}
int main(){
 Prepare(0); bank.cfg.mountGhoul=false; bank.cfg.livingMount=true; bank.driving=true; bank.heading=0; mount.position={};
 for(NiVector3 p : {NiVector3{-80,0,0},NiVector3{80,0,0},NiVector3{0,80,0}}) {
  bank.mountTemperament={}; Bridge::FrightenLivingMount(&mount,&p,1,"shot");
  assert(HorseReactions::side==(p.x<0?-1:p.x>0?1:0));
 }
 bank.heading=1.5707963f;NiVector3 right={0,-80,0};
 bank.mountTemperament={};Bridge::FrightenLivingMount(&mount,&right,1,"shot");assert(HorseReactions::side==1);
 auto& panic=bank.mountTemperament;float seconds=panic.seconds,control=panic.riderControl,cooldown=panic.cooldown;
 MountTemperament::Soothe(panic);assert(panic.seconds>0 && panic.seconds<seconds*.5f && panic.riderControl>control && !panic.rear && panic.cooldown==cooldown);
 panic.seconds=0;control=panic.riderControl;MountTemperament::Soothe(panic);assert(panic.riderControl==control);
 for(unsigned i=0;i<18000;++i){
  unsigned op=i%7;float dt=.01f*float(i%21);if(i%79==0)dt=-.1f;if(i%127==0)dt=std::numeric_limits<float>::quiet_NaN();
  bool locked=i%5==0,coasts=i%3==0,grounded=i%7!=0,jumping=i%4==0,rearReady=i%9==0;unsigned phase=i%7;float steer=float(int(i%11)-5)*.2f;
  float strength=float(i%19)*.07f;if(i%53==0)strength=std::numeric_limits<float>::quiet_NaN();if(i%59==0)strength=std::numeric_limits<float>::infinity();
  NiVector3 source={float(int(i%19)-9)*8,float(int(i%23)-11)*6,10};
  Prepare(i);LivingMount::Input before={.7f,.2f,.3f,-.2f,false,true};before.cap=90;before.sweepYaw=.2f;LivingMount::Input command=before;bool expectedRear=false;
  if(op==0)Frozen::Reset();if(op==1)Frozen::FrightenLivingMount(i%17?&mount:nullptr,i%3?&source:nullptr,strength,"test");
  if(op==2||op==4||op==6)expectedRear=Frozen::Player(command,locked,coasts,grounded,jumping,rearReady,phase,steer,dt);
  if(op==3||op==5||op==6)expectedRear=Frozen::Ai(command,locked,coasts,grounded,jumping,rearReady,phase,steer,dt);
  if(op==4||op==5)Frozen::FrightenLivingMount(&mount,&source,strength,"after");
  auto expected=Snapshot(command);auto trace=calls;Prepare(i);command=before;bool actualRear=false;
  if(op==0)Bridge::Reset();if(op==1)Bridge::FrightenLivingMount(i%17?&mount:nullptr,i%3?&source:nullptr,strength,"test");
  if(op==2||op==4||op==6)actualRear=Bridge::Player(command,locked,coasts,grounded,jumping,rearReady,phase,steer,dt);
  if(op==3||op==5||op==6)actualRear=Bridge::Ai(command,locked,coasts,grounded,jumping,rearReady,phase,steer,dt);
  if(op==4||op==5)Bridge::FrightenLivingMount(&mount,&source,strength,"after");
  if(expected!=Snapshot(command)||trace!=calls||expectedRear!=actualRear){printf("FAIL temperament %u op %u\n",i,op);return 1;}
  if(op==0)assert(bits(bank.mountTemperament.riderControl)==bits(float(i%11)*.1f));
 }
 for(unsigned i=0;i<2000;++i){
  Prepare(i);bank.driving=true;bank.cfg.livingMount=1;bank.cfg.mountGhoul=true;auto& s=bank.mountTemperament;s.cooldown=0;s.seconds=0;s.rear=false;s.healthSeen=100;mount.avOwner.health=20;
  NiVector3 source={30,40,0};LivingMount::Input command;
  Bridge::FrightenLivingMount(&mount,&source,1.0f,"ghoul");
  assert(calls.empty()&&s.seconds==0&&!s.rear&&s.cooldown==0);
  Bridge::Player(command,false,false,true,false,false,0,0,.016f);
  assert(s.seconds==0&&!s.rear&&s.cooldown==0&&s.healthSeen==20);
  for(auto& call:calls)assert(call.rfind("experience",0)!=0&&call.find("frightened")==std::string::npos);
  bank.cfg.mountGhoul=false;s.healthSeen=100;calls.clear();
  Bridge::FrightenLivingMount(&mount,&source,1.0f,"living");
  assert(s.seconds>0&&s.cooldown>0);
 }
 puts("MountTemperament: 18000 exact state/command/native-order replays passed, a ghoul mount takes no fright from a blast or a wound");
}
'''
cpp=WORK/'temperament.cpp';cpp.write_text(fixture)
for name,flags in ([] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]):
 exe=WORK/name;subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
if args.native:
 def win(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
 for name,flags in [('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])]:
  exe=WORK/(name+'.exe');bat=WORK/(name+'.bat');cmd=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
  bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+cmd+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=WORK,check=True);subprocess.run([str(exe)],check=True)
