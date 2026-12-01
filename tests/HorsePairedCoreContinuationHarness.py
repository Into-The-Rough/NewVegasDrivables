"""Replay actual core fall/AI/death call-site fragments and real ride tokens."""
from pathlib import Path
import argparse
import difflib
import re
import subprocess

ROOT=Path(__file__).resolve().parents[1]
BASELINE='3dfe7321'
p=argparse.ArgumentParser();p.add_argument('--source-root',type=Path,default=ROOT);p.add_argument('--native',action='store_true');args=p.parse_args()
WORK=ROOT/'build/core_to_10000/horse_pair_callers/core_replay'/('native' if args.native else 'host');WORK.mkdir(parents=True,exist_ok=True)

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
#include <cstdio>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#ifdef _MSC_VER
using UInt32=unsigned long;
#else
using UInt32=std::uint32_t;
#endif
using UInt8=unsigned char;static_assert(sizeof(UInt32)==4);
struct NiVector3{float x=0,y=0,z=0;};
#include "drivables/RideContinuation.h"
#include "drivables/HorseMount.h"
#include "drivables/HorseFall.h"
#include "drivables/LivingMount.h"
#include "drivables/SessionLimits.h"
struct AnimData{};struct bhkCharacterController{struct{unsigned hkState=0;}chrContext;};
namespace hkpCharacterState{enum{kState_Jumping=1};}
struct TESForm{UInt32 refID=0;};struct TESObjectREFR:TESForm{};
struct BaseProcess{AnimData*animation=nullptr;bhkCharacterController*controller=nullptr;AnimData*GetAnimData(){return animation;}};
struct Actor:TESObjectREFR{BaseProcess*baseProcess=nullptr;bool GetDead(){return false;}};
struct PlayerCharacter:Actor{AnimData*animData1stPerson=nullptr;static PlayerCharacter*GetSingleton();};
PlayerCharacter player,replacementPlayer;Actor horse,replacementHorse;PlayerCharacter*PlayerCharacter::GetSingleton(){return &player;}
BaseProcess playerProcess,horseProcess,replacementProcess;AnimData playerAnimation,horseAnimation,replacementAnimation,firstPerson;
bhkCharacterController controller,replacementController;
std::vector<std::string>events;unsigned path=0,mutation=0,checks=0,failures=0,postEventIndex=0;bool accepted=true,captured=false;unsigned controllerReads=0;
void Event(const char*s){events.push_back(s);}void Boundary(unsigned site);
namespace Drivables{
struct Bank{bool driving=true,active=true;UInt32 vehID=77;struct{float speed=250;}planarMotion;struct{bool cantering=true,galloping=false,sprinting=false;float yawRate=0;}mountMotion;struct{float mountCanterThreshold=200;}cfg;
 float livingMountFallCooldown=0;struct{bool falling=true;}livingMountFallPresentation;
 bool jumping=true,sawAirborne=true;float jumpTime=8,landTimer=0;UInt32 launch=9,grace=10;
}banks[2],sentinels[2];Bank*s_cur=&banks[0];auto&s_playerSession=banks[0];unsigned s_cycleAPGeneration=1,s_playerRideGeneration=1;
#define s_driving (s_cur->driving)
#define s_driveActive (s_cur->active)
#define s_vehRefID (s_cur->vehID)
#define s_cfg (s_cur->cfg)
#define s_livingMountJumping (s_cur->jumping)
#define s_livingMountSawAirborne (s_cur->sawAirborne)
#define s_livingMountJumpTime (s_cur->jumpTime)
#define s_livingMountLandTimer (s_cur->landTimer)
#define s_hopperLaunchMS (s_cur->launch)
#define s_jumpGrace (s_cur->grace)
float s_moveWX=2,s_moveWY=3;UInt8 s_curAnimGroup=0;std::map<UInt32,TESForm*>forms;
TESForm*LookupForm(UInt32 id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
TESObjectREFR*ResolveVehicleRef(UInt32 id){return static_cast<TESObjectREFR*>(LookupForm(id));}
UInt8*GetCharCtrl(Actor*a){if(captured)++controllerReads;return a&&a->baseProcess?(UInt8*)a->baseProcess->controller:nullptr;}
void Log(const char*,...){Event("log");}void ResetDriveByFire(){Event("reset fire");}
namespace VehicleCamera{enum{kNormalExit};}
void StopLivingMount(bool,bool,void*,int){Event("death fallback");}
namespace HorseTravel {
 unsigned generation=1;
 uint32_t CurrentGeneration(){return generation;}
 bool CurrentBinding(uint32_t id,uint32_t epoch){return id==77&&epoch==generation;}
}
namespace NativeTravellerFollow {bool Moving(UInt32){return false;}}
TOKEN
}
namespace HorseMount{
 bool ReleaseJumpForFall(PlayerCharacter*,Actor*){Boundary(1);return accepted;}
 bool AiActive(unsigned){return true;}
 bool AiUpdateGroundContact(unsigned,bool,bool,bool,float){Boundary(2);return accepted;}
 void AiUpdate(unsigned,Actor*,TESObjectREFR*,const Signals&,float){Boundary(3);}
 bool DeathActive(){return false;}
 bool BeginDeath(PlayerCharacter*,TESObjectREFR*,bool){Boundary(4);return accepted;}
}
using namespace Drivables;
void Mark(){for(auto&b:banks){b.planarMotion.speed=901;b.livingMountFallCooldown=902;b.jumping=true;b.sawAirborne=true;b.jumpTime=903;b.landTimer=904;b.launch=905;b.grace=906;}std::memcpy(sentinels,banks,sizeof banks);captured=true;postEventIndex=(unsigned)events.size();}
void Boundary(unsigned site){Event(site==1?"release jump":site==2?"ground contact":site==3?"ai update":"begin death");unsigned wanted=path<2?1:path==2?2:path==3?3:4;if(site!=wanted||!mutation)return;
 switch(mutation){case 1:s_cur=&banks[1];break;case 2:++s_cycleAPGeneration;break;case 3:s_driving=false;break;case 4:s_driveActive=false;break;case 5:s_vehRefID=88;break;
 case 6:forms[20]=&replacementPlayer;break;case 7:forms.erase(20);break;case 8:forms[77]=&replacementHorse;break;case 9:forms.erase(77);break;
 case 10:player.baseProcess=&replacementProcess;break;case 11:player.baseProcess=nullptr;break;case 12:horse.baseProcess=&replacementProcess;break;case 13:horse.baseProcess=nullptr;break;
 case 14:playerProcess.animation=&replacementAnimation;break;case 15:playerProcess.animation=nullptr;break;case 16:horseProcess.animation=&replacementAnimation;break;case 17:horseProcess.animation=nullptr;break;
 case 18:++s_cycleAPGeneration;s_cur=&banks[0];s_driving=s_driveActive=true;s_vehRefID=77;break;
 case 19:horseProcess.controller=&replacementController;break;
 case 20:++HorseTravel::generation;break;
 case 21:++s_playerRideGeneration;break;default:std::abort();}Mark();}
void Reset(unsigned p,bool a,unsigned m){path=p;accepted=a;mutation=m;captured=false;controllerReads=postEventIndex=0;events.clear();banks[0]=banks[1]=Bank{};s_cur=&banks[0];s_cycleAPGeneration=1;forms.clear();
 player={};horse={};replacementPlayer={};replacementHorse={};playerProcess={};horseProcess={};replacementProcess={};player.refID=replacementPlayer.refID=20;horse.refID=replacementHorse.refID=77;
 player.baseProcess=&playerProcess;horse.baseProcess=&horseProcess;playerProcess.animation=&playerAnimation;horseProcess.animation=&horseAnimation;replacementProcess.animation=&replacementAnimation;horseProcess.controller=&controller;playerProcess.controller=&controller;player.animData1stPerson=&firstPerson;
 forms[20]=&player;forms[77]=&horse;s_moveWX=2;s_moveWY=3;HorseTravel::generation=s_playerRideGeneration=1;}
FRAGMENTS
bool Run(){if(path==0)return CleanFall();if(path==1){Falling();return false;}if(path==2||path==3){AiFrame();return false;}return Death();}
void Check(bool okay,const char*s){++checks;if(!okay){++failures;printf("FAIL %s path=%u accepted=%d mutation=%u\n",s,path,accepted,mutation);}}
void Valid(){for(unsigned p=0;p<5;++p)for(bool a:{false,true}){Reset(p,a,0);bool result=Run();printf("state %u %d result%d jumping%d land%.1f speed%.1f\n",path,accepted,result,s_cur->jumping,s_cur->landTimer,s_cur->planarMotion.speed);for(auto&s:events)printf("  %s\n",s.c_str());}puts("valid pass");}
void Reentry(){for(unsigned p=0;p<5;++p)for(bool a:{false,true})for(unsigned m=1;m<=21;++m){if(m==19&&(p==0||p==4))continue;if(m>=20&&p!=1)continue;Reset(p,a,m);bool result=Run();Check(captured&&!std::memcmp(sentinels,banks,sizeof banks),"replacement state untouched");Check(events.size()==postEventIndex,"no post-event work");if(p==0)Check(result,"fall admission aborted");if(p==4)Check(!result,"death admission aborted");if(m!=19)Check(controllerReads==0,"no invalid actor controller read");}printf("HorsePairedCoreContinuation %u checks, %u failures\n",checks,failures);}
int main(int argc,char**argv){assert(argc==2);if(!strcmp(argv[1],"valid"))Valid();else if(!strcmp(argv[1],"reentry"))Reentry();else if(!strcmp(argv[1],"baseline-red")){Reset(4,false,18);Run();Check(events.size()==postEventIndex,"no replacement ride death fallback");printf("baseline checks=%u failures=%u\n",checks,failures);}else std::abort();return failures?1:0;}
'''

def make(old):
    core=subprocess.check_output(['git','show',BASELINE+':Drivables.cpp'],cwd=ROOT,text=True) if old else (args.source_root/'Drivables.cpp').read_text()
    token='\n'.join(block(core,x) for x in ['RideContinuation::Token RideContinuation::Capture(','bool RideContinuation::Current('])
    for marker in ['RideContinuation::PlayerToken RideContinuation::CapturePlayer(', 'bool RideContinuation::CurrentPlayer(']:
        if marker in core:token+='\n'+block(core,marker)
    fall=block(block(core,'static bool ProcessHorseFall('),'if (strongest.impact.severity == HorseFall::kClean)')
    update=block(core,'static void UpdateLivingMount(')
    falling=block(update,'if (falling)')
    begin=update.index('\t\tauto mountContinuation =')
    guard=block(update,'auto currentMount = [&]()')
    end=update.index(guard,begin)+len(guard)+1
    continuation=update[begin:end]
    ai=block(block(core,'static void UpdateAiLivingMount('),'if (npc && index < kMaxAiSessions && HorseMount::AiActive(index))')
    death=block(block(core,'static bool PrepareDrivingFrame('),'if (!HorseMount::DeathActive())')
    fragments='bool CleanFall(){Actor*mount=&horse;PlayerCharacter*pc=&player;struct{HorseFall::Impact impact;HorseFall::Flight afterFlight;struct{HorseFall::Flight flight;}after;}strongest;strongest.impact.severity=HorseFall::kClean;strongest.impact.landing=true;strongest.impact.heavy=true;strongest.after.flight.active=true;strongest.after.flight.falling=true;strongest.impact.speed=1;strongest.after.flight.drop=10;strongest.after.flight.seconds=3;'+fall+'\nEvent("clean tail");return false;}\n'
    fragments+='void Falling(){Actor*mount=&horse;PlayerCharacter*pc=&player;bhkCharacterController*controller=(bhkCharacterController*)GetCharCtrl(mount);bool falling=true,wasFalling=false;struct{float takeoffZ=10,seconds=2,descentSeconds=1;}flight;struct{NiVector3 position,velocity;}fallSample;'+continuation+falling+'\nEvent("falling tail");}\n'
    fragments+='void AiFrame(){Actor*mount=&horse;Actor*npc=&player;unsigned index=0;float dt=.1f;bool aiPanicRear=false,onGround=true,inAir=false,pairedTakeoff=false,native=false;UInt32 presentedGroup=LivingMount::kIdleGroup;float presentedFrequency=1;struct{float pivot=0,turnCapacity=0,turnDeadZone=0;}motion;bhkCharacterController*controller=(bhkCharacterController*)GetCharCtrl(mount);'+ai+'\nEvent("ai tail");}\n'
    fragments+='bool Death(){Actor*actor=&horse;PlayerCharacter*pc=&player;'+death+'\nEvent("death tail");return true;}\n'
    return PREFIX.replace('TOKEN',token).replace('FRAGMENTS',fragments)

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
    valid=[subprocess.check_output([str(exe),'valid'],text=True) for exe in exes]
    assert valid[0]==valid[1],''.join(difflib.unified_diff(valid[0].splitlines(True),valid[1].splitlines(True)))
    (WORK/(name+'_valid.txt')).write_text(valid[1])
    red=subprocess.run([str(exes[0]),'baseline-red'],capture_output=True,text=True);assert red.returncode==1,red.stdout+red.stderr;(WORK/(name+'_baseline_red.txt')).write_text(red.stdout+red.stderr)
    green=subprocess.run([str(exes[1]),'reentry'],capture_output=True,text=True);assert green.returncode==0,green.stdout+green.stderr;(WORK/(name+'_candidate.txt')).write_text(green.stdout+green.stderr)
    print(name,'matched',len(valid[1].splitlines()),'valid trace records;',green.stdout.strip())
