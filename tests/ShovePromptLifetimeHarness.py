"""Actual shove aftermath and UI continuation; native event and identity-contract probes."""
from pathlib import Path
import argparse
import difflib
import re
import subprocess

ROOT=Path(__file__).resolve().parents[1]
BASELINE='27e2c9fc'
p=argparse.ArgumentParser();p.add_argument('--source-root',type=Path,default=ROOT);p.add_argument('--native',action='store_true');args=p.parse_args()
WORK=ROOT/'build/core_to_10000/shove_prompt_lifetime/replay'/('native' if args.native else 'host');WORK.mkdir(parents=True,exist_ok=True)

def read(old):return subprocess.check_output(['git','show',BASELINE+':Drivables.cpp'],cwd=ROOT,text=True) if old else (args.source_root/'Drivables.cpp').read_text()
def block(s,m):
    start=s.index(m);opening=s.index('{',start);depth=0
    for item in re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]',s[opening:],re.S):
        if item.group()=='{':depth+=1
        elif item.group()=='}':
            depth-=1
            if not depth:return s[start:opening+item.end()]
    raise AssertionError(m)

PREFIX=r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <string>
#include <vector>
#ifdef _MSC_VER
using UInt32=unsigned long;using SInt32=signed long;
#define EDX ,void*
#else
using UInt32=std::uint32_t;using SInt32=std::int32_t;
#define __thiscall
#define __fastcall
#define __cdecl
#define __forceinline inline
#define EDX
template<size_t N,class...T>int sprintf_s(char(&s)[N],const char*f,T...v){return snprintf(s,N,f,v...);}
#endif
using UInt8=unsigned char;static_assert(sizeof(UInt32)==4);
struct NiVector3{float x=0,y=0,z=0;};struct NiNode{unsigned m_flags=0;};struct AnimData{};class Actor;
uintptr_t NativeAddress(uintptr_t);
template<class R=void,class...A>R ThisCall(uintptr_t p,void*self,A...a){return((R(__thiscall*)(void*,A...))NativeAddress(p))(self,a...);}
enum{kFormType_TESObjectREFR=20};
struct TESForm{UInt32 refID=0;unsigned typeID=0;bool actor=false;bool IsActor(){return actor;}};
struct TESObjectREFR:TESForm{NiVector3 position;};
struct BaseProcess{char prefix[0x20]={};float stamp=17;int knocked=1;AnimData*data=nullptr;
 AnimData*GetAnimData(){return data;}int GetKnockedState(){return knocked;}
 void PushActorAway(Actor*a,float x,float y,float z,float force){ThisCall(0x91FEE0,this,a,x,y,z,force);}
};static_assert(offsetof(BaseProcess,stamp)==0x20);
struct Actor:TESObjectREFR{Actor(){actor=true;}BaseProcess*baseProcess=nullptr;UInt32 lifeState=0;NiNode*root=nullptr;
SDK_DEAD
 bool GetHasKnockedState(){return baseProcess&&baseProcess->knocked!=0;}UInt32 GetSitSleepState(){return 0;}NiNode*GetRefNiNode(){return root;}
 float AdjustPushForce(float f){return f*1.2f;}void DamageHealthAndFatigue(float,float,Actor*);
};
struct PlayerCharacter:Actor{AnimData*animData1stPerson=nullptr;static PlayerCharacter*GetSingleton();};
enum ControlCode{eCtrlID_Activate=5};enum KeyState{kKeyState_Pressed=1};
struct OSInputGlobals{bool pressed=true;unsigned char controllerBinds[28]={};static OSInputGlobals*GetSingleton();
SDK_CONTROL
};
struct TESGlobal{float data=0;};struct GameTimeGlobals{TESGlobal*hour=nullptr,*timeScale=nullptr;static GameTimeGlobals*Get();};
PlayerCharacter*player=nullptr,*currentPlayer=nullptr;PlayerCharacter replacement;BaseProcess*process=nullptr;BaseProcess replacementProcess;AnimData animation,replacementAnimation;NiNode body;TESObjectREFR hull;
OSInputGlobals input,replacementInput;OSInputGlobals*currentInput=&input;TESGlobal hour,scale,replacementHour;GameTimeGlobals timeGlobals;
PlayerCharacter*PlayerCharacter::GetSingleton(){return currentPlayer;}OSInputGlobals*OSInputGlobals::GetSingleton(){return currentInput;}GameTimeGlobals*GameTimeGlobals::Get(){return &timeGlobals;}
std::vector<std::string> events;unsigned messages=0,pushes=0,damages=0,controlCalls=0,checks=0,failures=0,mutation=0,pushMutation=0,damageMutation=0;
void Event(const char*s){events.push_back(s);}void Log(const char*f,...){char out[400];va_list ap;va_start(ap,f);vsnprintf(out,sizeof out,f,ap);va_end(ap);events.push_back(out);}
#include "drivables/RideContinuation.h"
#include "drivables/RideControlsPolicy.h"
namespace Drivables{
namespace RiderKnockdown{struct Watch{int state=0;float ragdoll=0;};
int Observe(Watch&w,Actor*a,float dt){int s=a&&a->baseProcess?a->baseProcess->knocked:-1;w.ragdoll=s==2?w.ragdoll+dt:0;w.state=s;return s;}
bool EndStuckRagdoll(Watch&w,Actor*a,float){if(w.ragdoll<5||!a->baseProcess)return false;Event("finish knockdown");a->baseProcess->knocked=0;w.ragdoll=0;return true;}}
struct Bank{bool driving=false,active=false;UInt32 vehRefID=0,uncullFrames=0;struct{unsigned phase=0;}transition;}s_playerSession,otherBank;Bank*s_cur=&s_playerSession;unsigned s_cycleAPGeneration=1;
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->active)
#define s_vehRefID (s_cur->vehRefID)
std::map<UInt32,TESForm*>forms;TESForm*LookupForm(UInt32 id){auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}TESObjectREFR*ResolveVehicleRef(UInt32 id){return static_cast<TESObjectREFR*>(LookupForm(id));}
bool IsAiBank(Bank*b){return b==&otherBank;}
TOKEN
#define kAddr_QueueUIMessage NativeAddress(0x7052F0)
PLAYER_MESSAGE
CORNER_MESSAGE
CONTROL_TEXT
void SetPlayerCulled(PlayerCharacter*pc,bool c){assert(!c);Event("reveal");pc->root->m_flags&=~1u;}
namespace ShoveOffBike{
STATE
RESET
ARM
AFTER
}
}
using namespace Drivables;
void Mutate(unsigned m){Event("callback mutation");switch(m){case 0:break;
 case 1:ShoveOffBike::Reset();break;case 2:ShoveOffBike::ArmGetUpWatch(player,77);break;case 3:ShoveOffBike::ArmGetUpWatch(player,88);break;
 case 4:++ShoveOffBike::s_pushGeneration;ShoveOffBike::s_pushArmed=true;ShoveOffBike::s_pushDelay=91;break;
 case 5:s_cur=&otherBank;break;case 6:++s_cycleAPGeneration;break;case 7:s_driving=true;break;case 8:s_driveActive=true;break;case 9:s_vehRefID=77;break;
 case 10:currentPlayer=&replacement;forms[1]=&replacement;break;case 11:forms[1]=&replacement;break;case 12:player->baseProcess=&replacementProcess;break;case 13:player->baseProcess=nullptr;break;
 case 14:process->data=&replacementAnimation;break;case 15:process->data=nullptr;break;
 case 16:process->knocked=0;break;case 17:player->lifeState=1;break;
 case 18:currentInput=&replacementInput;break;case 19:timeGlobals.hour=&replacementHour;break;
 case 20:currentPlayer=&replacement;forms[1]=&replacement;delete player;player=nullptr;break;
 case 21:player->baseProcess=&replacementProcess;delete process;process=nullptr;break;
 case 22:ShoveOffBike::Reset();ShoveOffBike::ArmGetUpWatch(player,77);break;
 default:std::abort();}}
void Actor::DamageHealthAndFatigue(float health,float fatigue,Actor*source){assert(health==8&&fatigue==0&&!source);++damages;Event("damage");if(damageMutation)Mutate(damageMutation);}
void __fastcall NativePush(BaseProcess*p EDX,Actor*a,float x,float y,float z,float force){assert(a&&p==a->baseProcess&&force==12&&x==2&&y==3&&z==4);++pushes;Event("push");if(pushMutation)Mutate(pushMutation);}
void __fastcall NativeGetUp(PlayerCharacter*p EDX){assert(p==currentPlayer);Event("request get up");}
SInt32 __fastcall NativeControl(OSInputGlobals*i EDX,UInt32 code,UInt32 state){assert(code==eCtrlID_Activate&&state==kKeyState_Pressed);++controlCalls;Event("control");return i->pressed?1:0;}
void __cdecl NativeText(unsigned control,char*out,bool raw){assert(control==eCtrlID_Activate&&!raw);strcpy(out,"E");Event("binding");}
void __cdecl NativeUI(const char*text,UInt32 emotion,const char*icon,const char*sound,float duration,UInt8 append){assert(emotion==0&&icon&&!sound&&duration==2.5f&&!append);++messages;Event(text);if(mutation)Mutate(mutation);}
uintptr_t NativeAddress(uintptr_t a){switch(a){case 0x7052F0:return(uintptr_t)&NativeUI;case 0x7039B0:return(uintptr_t)&NativeText;case 0x953EE0:return(uintptr_t)&NativeGetUp;case 0xA24660:return(uintptr_t)&NativeControl;case 0x91FEE0:return(uintptr_t)&NativePush;default:std::abort();}}
void Seed(){delete player;delete process;player=new PlayerCharacter;process=new BaseProcess;currentPlayer=player;player->refID=1;player->baseProcess=process;player->root=&body;process->data=&animation;replacement=PlayerCharacter();replacement.refID=1;replacement.baseProcess=&replacementProcess;replacement.root=&body;replacementProcess=BaseProcess();replacementProcess.stamp=999;replacementProcess.data=&replacementAnimation;
 input=OSInputGlobals();replacementInput=OSInputGlobals();replacementInput.pressed=false;currentInput=&input;hour.data=20;scale.data=30;replacementHour.data=60;timeGlobals.hour=&hour;timeGlobals.timeScale=&scale;
 body=NiNode();hull=TESObjectREFR();hull.refID=77;hull.typeID=kFormType_TESObjectREFR;hull.position={1,2,3};forms.clear();forms[1]=player;forms[77]=&hull;s_playerSession=Bank();otherBank=Bank();s_cur=&s_playerSession;s_cycleAPGeneration=1;
 ShoveOffBike::Reset();ShoveOffBike::ArmGetUpWatch(player,77);ShoveOffBike::s_pushArmed=false;ShoveOffBike::s_pushDelay=0;ShoveOffBike::s_pushOrigin={2,3,4};ShoveOffBike::s_pushForce=10;ShoveOffBike::s_pushDamage=8;ShoveOffBike::s_watchNext=1;
 mutation=pushMutation=damageMutation=messages=pushes=damages=controlCalls=0;events.clear();}
void Check(bool ok,const char*s){++checks;if(!ok){++failures;printf("FAIL %s mutation%u\n",s,mutation);}}
void Dump(){printf("state watch%.2f next%.2f asked%d prompted%d id%u armed%d delay%.2f stamp%.4f messages%u push%u damage%u\n",ShoveOffBike::s_watch,ShoveOffBike::s_watchNext,ShoveOffBike::WATCH_FLAG,ShoveOffBike::s_getUpPrompted,unsigned(ShoveOffBike::s_thrownVehID),ShoveOffBike::s_pushArmed,ShoveOffBike::s_pushDelay,process?process->stamp:0,messages,pushes,damages);for(auto&s:events)puts(s.c_str());}
void Valid(){for(unsigned n=0;n<24;++n){Seed();switch(n){case 1:ShoveOffBike::s_getUpPrompted=true;break;case 2:process->knocked=0;break;case 3:process->knocked=2;break;case 4:player->lifeState=1;break;case 5:ShoveOffBike::s_watch=3.5f;break;case 6:ShoveOffBike::s_watch=0;break;case 7:input.pressed=false;break;case 8:currentInput=nullptr;break;case 9:timeGlobals.hour=nullptr;break;case 10:timeGlobals.timeScale=nullptr;break;case 11:ShoveOffBike::s_watchNext=0;break;case 12:ShoveOffBike::s_pushArmed=true;break;case 13:ShoveOffBike::s_pushArmed=true;ShoveOffBike::s_pushDelay=1;break;case 14:ShoveOffBike::s_pushArmed=true;s_playerSession.driving=true;break;case 15:ShoveOffBike::s_pushArmed=true;s_playerSession.transition.phase=1;break;case 16:ShoveOffBike::s_pushArmed=true;body.m_flags=1;break;case 17:ShoveOffBike::s_pushArmed=true;s_playerSession.uncullFrames=3;break;case 18:ShoveOffBike::s_pushArmed=true;ShoveOffBike::s_pushDamage=0;break;case 19:ShoveOffBike::s_pushArmed=true;pushMutation=1;break;case 20:ShoveOffBike::s_pushArmed=true;damageMutation=1;break;case 21:player->baseProcess=nullptr;break;case 22:currentPlayer=nullptr;break;case 23:s_cur=&otherBank;break;}
 printf("case%u\n",n);ShoveOffBike::AfterRide(.1f);Dump();}
 for(float dt:{-1.0f,0.0f,4.0f,9.0f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){Seed();ShoveOffBike::AfterRide(dt);Dump();}}
void Reentry(){for(unsigned m=1;m<=15;++m){Seed();mutation=m;ShoveOffBike::s_pushArmed=true;ShoveOffBike::AfterRide(.1f);Check(messages==1,"prompt reached");Check(controlCalls==0&&!pushes&&!damages,"stale aftermath aborted");Check(process->stamp==17&&replacementProcess.stamp==999,"no old or replacement process write");if(m==2||m==3)Check(ShoveOffBike::s_watch==8&&!ShoveOffBike::s_getUpPrompted,"replacement watch preserved");if(m==4)Check(ShoveOffBike::s_pushDelay==91,"replacement push untouched");}
 for(unsigned m:{16u,17u}){Seed();mutation=m;ShoveOffBike::AfterRide(.1f);Check(controlCalls==0&&process->stamp==17,"same-process down predicate refreshed");}
 Seed();mutation=18;ShoveOffBike::AfterRide(.1f);Check(process->stamp==17,"new input singleton observed");
 Seed();mutation=19;ShoveOffBike::AfterRide(.1f);Check(fabsf(process->stamp-(60-30*.002f))<.0001f,"live time form read preserved");
 for(unsigned m:{20u,21u,22u}){Seed();mutation=m;ShoveOffBike::s_pushArmed=true;ShoveOffBike::AfterRide(.1f);Check(!controlCalls&&!pushes&&!damages&&replacementProcess.stamp==999,"identity-contract freed/restarted state aborted");}
 printf("ShovePromptLifetime %u checks, %u failures\n",checks,failures);}
void Knock(){
#ifdef CANDIDATE
 auto finished=[](){for(auto&e:events)if(e=="finish knockdown")return true;return false;};
 Seed();process->knocked=2;ShoveOffBike::s_getUpPrompted=true;input.pressed=false;
 for(int i=0;i<24;++i)ShoveOffBike::AfterRide(.2f);
 Check(!finished()&&ShoveOffBike::s_watch==8,"ragdoll inside the stuck window is left to the engine");
 for(int i=0;i<6;++i)ShoveOffBike::AfterRide(.2f);
 Check(finished()&&process->knocked==0,"stuck ragdoll ends through the engine no-GetUp end");
 ShoveOffBike::AfterRide(.1f);Check(ShoveOffBike::s_watch==0,"watch closes once the player is up");
 Seed();process->knocked=1;ShoveOffBike::s_getUpPrompted=true;input.pressed=false;
 for(int i=0;i<100;++i)ShoveOffBike::AfterRide(.2f);
 Check(ShoveOffBike::s_watch==8&&!finished(),"a knockdown holds the watch past the old fixed window");
 Seed();process->knocked=0;
 for(int i=0;i<50;++i)ShoveOffBike::AfterRide(.2f);
 Check(ShoveOffBike::s_watch<=0&&!finished(),"a push that never knocks closes after the window");
 Seed();process->knocked=2;ShoveOffBike::s_getUpPrompted=true;player->lifeState=2;
 ShoveOffBike::AfterRide(.2f);Check(ShoveOffBike::s_watch==0&&!finished(),"death closes the watch");
#endif
 printf("Knock %u checks, %u failures\n",checks,failures);}
int main(int argc,char**argv){assert(argc==2);if(!strcmp(argv[1],"valid"))Valid();else if(!strcmp(argv[1],"knock"))Knock();else if(!strcmp(argv[1],"reentry"))Reentry();else if(!strcmp(argv[1],"baseline-red")){Seed();mutation=16;ShoveOffBike::AfterRide(.1f);Check(process->stamp==17,"UI callback standing player does not receive old knocked stamp");printf("baseline checks%u failures%u\n",checks,failures);}else if(!strcmp(argv[1],"uaf-contract")){Seed();mutation=20;ShoveOffBike::AfterRide(.1f);}else std::abort();delete player;delete process;return failures?1:0;}
'''

def make(old):
    core=read(old);shove=block(core,re.search(r'namespace ShoveOffBike\s*\{',core).group());out=('' if old else '#define CANDIDATE\n')+PREFIX
    state=shove[shove.index('static UInt32 s_pendingNpcID'):shove.index('static void Reset()')]
    out=out.replace('STATE','constexpr float kDamage=8.0f,kGetUpWatchSeconds=8.0f;\n'+state).replace('WATCH_FLAG','s_getUpAsked' if old else 's_watchKnocked')
    for key,m in [('RESET','static void Reset()'),('ARM','static void ArmGetUpWatch('),('AFTER','static void AfterRide(')]:out=out.replace(key,block(shove,m).replace(')0x953EE0',')NativeAddress(0x953EE0)'))
    #the candidate get-up prompt reads activate through the ride control layer, stubbed onto the same fake engine control the baseline read
    after=block(shove,'static void AfterRide(')
    if not old:
        assert after.count('RideControls::ControlState(eCtrlID_Activate, kKeyState_Pressed)')==1 and 'input->GetControlState(' not in after
        out=out.replace('namespace ShoveOffBike{','namespace RideControls{bool ControlState(unsigned c,unsigned state){OSInputGlobals*input=OSInputGlobals::GetSingleton();return input&&input->GetControlState((ControlCode)c,(KeyState)state);}}\nnamespace ShoveOffBike{',1)
    out=out.replace('TOKEN','\n'.join(block(core,m)for m in ['RideContinuation::Token RideContinuation::Capture(','bool RideContinuation::Current(']))
    out=out.replace('PLAYER_MESSAGE',block(core,'void PlayerMessage(const char* msg)\n')).replace('CORNER_MESSAGE',block(core,'void CornerMessage(const char* msg)\n'))
    out=out.replace('SDK_DEAD',block((ROOT/'nvse/GameObjects.h').read_text(),'bool GetDead() const'))
    out=out.replace('SDK_CONTROL',block((ROOT/'nvse/GameOSDepend.h').read_text(),'__forceinline bool GetControlState(').replace(')0xA24660',')NativeAddress(0xA24660)'))
    out=out.replace('CONTROL_TEXT',block((ROOT/'drivables/EngineUI.h').read_text(),'inline void ControlPushText(').replace(')0x7039B0',')NativeAddress(0x7039B0)'))
    return out

def win(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
def build(cpp,exe,flags):
    if not args.native:subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True);return
    bat=exe.with_suffix('.bat');command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
    bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
    subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=WORK,check=True)

for old in [True,False]:(WORK/('baseline.cpp' if old else 'candidate.cpp')).write_text(make(old))
modes=[('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]
for name,flags in modes:
    exes=[]
    for label in ['baseline','candidate']:
        exe=WORK/(label+'_'+name+('.exe' if args.native else ''));build(WORK/(label+'.cpp'),exe,flags);exes.append(exe)
    valid=[re.sub(r'body (?:0x)?[0-9A-Fa-f]+ hidden', 'body <pointer> hidden',subprocess.check_output([str(exe),'valid'],text=True))for exe in exes]
    #the get-up package request is gone and a knockdown holds the watch open until the player is up, by design
    valid=[re.sub(r'watch-?[0-9.]+ next([^ ]+) asked[01] ',r'watch <held> next\1 ',re.sub(r'(?m)^(request get up|shove: player still knocked .*|shove: player up, .*)\n','',v))for v in valid]
    assert valid[0]==valid[1],''.join(difflib.unified_diff(valid[0].splitlines(True),valid[1].splitlines(True)))
    (WORK/(name+'_valid.txt')).write_text(valid[1])
    red=subprocess.run([str(exes[0]),'baseline-red'],capture_output=True,text=True);assert red.returncode==1,red.stdout+red.stderr;(WORK/(name+'_baseline_red.txt')).write_text(red.stdout+red.stderr)
    green=subprocess.run([str(exes[1]),'reentry'],capture_output=True,text=True);assert green.returncode==0,green.stdout+green.stderr;(WORK/(name+'_candidate.txt')).write_text(green.stdout+green.stderr)
    knock=subprocess.run([str(exes[1]),'knock'],capture_output=True,text=True);assert knock.returncode==0 and 'Knock 6 checks, 0 failures' in knock.stdout,knock.stdout+knock.stderr;(WORK/(name+'_knock.txt')).write_text(knock.stdout+knock.stderr)
    if name=='sanitized':
        red=subprocess.run([str(exes[0]),'uaf-contract'],capture_output=True,text=True);assert red.returncode and 'heap-use-after-free' in red.stderr,red.stdout+red.stderr;(WORK/'baseline_uaf_contract.txt').write_text(red.stdout+red.stderr)
    print(name,'matched',len(valid[1].splitlines()),'valid trace records;',green.stdout.strip(),knock.stdout.strip().splitlines()[-1],flush=True)
