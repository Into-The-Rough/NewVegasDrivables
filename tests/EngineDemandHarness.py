"""Exact production engine startup/cut/input/damage replay, including boundary snapshots."""
from pathlib import Path
from SuspensionFixtureSchema import legacy_bank_schema
import argparse,re,subprocess
ROOT=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--native',action='store_true');p.add_argument('--source',type=Path);args=p.parse_args()
WORK=ROOT/'build/core_to_5000/engine_demand/replay'/('native' if args.native else 'host');WORK.mkdir(parents=True,exist_ok=True)
old=subprocess.check_output(['git','show','3e49cbee:Drivables.cpp'],cwd=ROOT,text=True)
def fn(s,m):
 a=s.index(m);b=s.index('{',a);d=1;e=b
 while d:e+=1;d+=(s[e]=='{')-(s[e]=='}')
 return s[a:e+1]
def strip(s):return '\n'.join(l for l in s.splitlines() if not l.startswith(('#include','#pragma once')))
code=r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <string>
#include <vector>
#ifdef _MSC_VER
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#else
#include <strings.h>
#define __thiscall
#define _stricmp strcasecmp
#endif
#include "drivables/Config.h"
#include "drivables/EngineDemand.h"
#include "dynamics/KickstartPolicy.h"
#include "audio/SoundPlayback.h"
#include "audio/AudioFrameState.h"
#include "audio/TyreAudioState.h"
struct Sound {UInt32 soundKey=0xFFFFFFFF;UInt8 byte04=0,pad05[3]={};UInt32 unk08=0;};
struct TESObjectREFR {float baseHealth=100,currentHealth=100;};
'''+re.sub(r'constexpr unsigned kAddr_SoundStop = [^;]+;','extern const std::uintptr_t kAddr_SoundStop;',strip((ROOT/'audio/SessionAudio.h').read_text()))+r'''
namespace Drivables {
using SoundHandle=Sound;
struct Bank {
 Config cfg;EngineDemand::State engineDemand;SessionAudio::State audio;
 UInt32 vehicleID=11;UInt8 surface=0;bool ai=false,driving=true,passive=false,boost=false;
 float rpm=800,omega=0,load=1,throttle=0;TESObjectREFR vehicle;
} bank,*s_cur=&bank;
bool selected=false,hasStart=false,hasShutdown=false,cranking=false,failedEngines=false,traceActive=false;
float fuel=20;bool keys[256]={};unsigned randomState=1,nextSound=100;
std::vector<std::string> calls;
unsigned bits(float v){unsigned b;memcpy(&b,&v,4);return b;}
void Event(const char* format,...){
 char msg[512];va_list ap;va_start(ap,format);vsnprintf(msg,sizeof(msg),format,ap);va_end(ap);
 auto& e=bank.engineDemand;char state[256];
 snprintf(state,sizeof(state),"|%u,%08x,%08x,%08x,%08x,%08x,%08x,%u,%08x,%08x,%u,%u,%u",unsigned(e.running),
  bits(e.startTimer),bits(e.healthFraction),bits(e.healthPoll),bits(e.misfireTimer),bits(e.misfireCut),bits(bank.rpm),
  unsigned(bank.boost),bits(bank.omega),bits(bank.throttle),unsigned(bank.audio.sndIdle.soundKey),unsigned(bank.audio.sndLow.soundKey),unsigned(bank.audio.sndHigh.soundKey));
 calls.emplace_back(std::string(msg)+state);
}
int rand(){randomState=randomState*1664525u+1013904223u;return int(randomState&0x7fffffff);}
SoundPlayback::Source CurrentSoundSource(){return {bank.vehicleID,bank.ai,bank.driving,bank.passive,bank.audio.bankGain,bank.load,!bank.ai};}
void Log(const char* format,...){char msg[512];va_list ap;va_start(ap,format);vsnprintf(msg,sizeof(msg),format,ap);va_end(ap);Event("log:%s",msg);}
void CornerMessage(const char* s){Event("message:%s",s);}
bool SoundDisabled(const char* p){return !p[0]||!_stricmp(p,"none");}
float VehicleBaseHealth(TESObjectREFR* v){Event("base-health");return v->baseHealth;}
float VehicleCurrentHealth(TESObjectREFR* v){Event("current-health");return v->currentHealth;}
constexpr UInt32 kFakeKeyForward=2;
bool KeyHeld(UInt32 key){assert(key<256);Event("key:%u",unsigned(key));return keys[key];}
namespace RideControls {
bool Held(Action action){
 switch(action){
 case Action::Ignition:return KeyHeld(bank.cfg.keyIgnition);
 case Action::MoveForward:return KeyHeld(kFakeKeyForward);
 default:Event("unmapped-action:%u",unsigned(action));assert(false);return false;
 }
}
}
namespace Plane {bool EnginesFailed(UInt32 id){Event("failed:%u",unsigned(id));return failedEngines;}unsigned EngineCount(UInt32){return 2;}}
namespace Kickstart {unsigned Kicks(const Config&,bool,UInt32){return 0;}}
struct FuelState {float fuel=20;} persist;
FuelState& Persist(UInt32 id,const Config&){Event("fuel:%u",unsigned(id));persist.fuel=fuel;return persist;}
namespace DashboardAccess {float Fuel(UInt32 id,const Config& c){return Persist(id,c).fuel;}}
namespace SoundPlayback {
void PlayAttachedVehicleSound(const Source& s,const char* path,float gain,bool vary){Event("sound:%u:%u:%s:%08x:%u",unsigned(s.vehicleID),unsigned(s.ai),path,bits(gain),unsigned(vary));}
void SetLoopVolDb(const Source&,Sound& s,float gain){Event("volume:%u:%08x",unsigned(s.soundKey),bits(gain));}
}
void PlayAttachedVehicleSound(const char* p,float v=1){SoundPlayback::PlayAttachedVehicleSound(CurrentSoundSource(),p,v);}
void PlayAttachedVehicleSoundFixedPitch(const char* p){SoundPlayback::PlayAttachedVehicleSound(CurrentSoundSource(),p,1,false);}
void SetLoopVolDb(Sound& s,float v){SoundPlayback::SetLoopVolDb(CurrentSoundSource(),s,v);}
namespace SessionAudio {
bool VertibirdAudio(const Config& c){return !_stricmp(c.audioProfile,"vertibird");}
void StartBeds(State& s,const Config&,bool profile,UInt32 id,UInt8 surface){Event("beds:%u:%u:%u",unsigned(profile),unsigned(id),unsigned(surface));s.sndIdle.soundKey=nextSound++;s.sndLow.soundKey=nextSound++;s.sndHigh.soundKey=nextSound++;s.tyreAudio.hardNext=rand()%2;}
void SeedMix(State& s,const Config&,bool p,float rpm){Event("seed:%u:%08x",unsigned(p),bits(rpm));s.volLow=rpm*.001f;}
}
namespace NpcEngineAudio {void Stop(unsigned& token){token=0;}}
namespace VehicleAudioFrame {
unsigned s_prevAudioSubmits=0,s_prevAudioAcquires=0,s_prevAudioSwaps=0;
'''+fn((ROOT/'audio/VehicleAudioFrame.cpp').read_text(),'void BeginLoops(')+r'''
}}
namespace VehicleAudio {
bool Selected(){Drivables::Event("selected");return Drivables::selected;}
bool SelectedHasShutdownSample(){Drivables::Event("has-shutdown");return Drivables::hasShutdown;}
bool SelectedHasStartSample(){Drivables::Event("has-start");return Drivables::hasStart;}
bool Cranking(){Drivables::Event("cranking");return Drivables::cranking;}
void NotifyEngineRunning(){Drivables::Event("running");Drivables::cranking=false;}
void NotifyCut(){Drivables::Event("cut");}void RequestStop(){Drivables::Event("stop-profile");}
bool Begin(bool e,bool c=false,bool s=true){Drivables::Event("begin:%u:%u:%u",unsigned(e),unsigned(c),unsigned(s));Drivables::cranking=c;return true;}
}
namespace StartupTrace {
bool Active(){Drivables::Event("trace-active");return Drivables::traceActive;}
void Begin(unsigned id,bool resume){Drivables::Event("trace-begin:%u:%u",id,unsigned(resume));Drivables::traceActive=true;}
void Mark(const char* s){Drivables::Event("trace:%s",s);}
}
namespace Drivables {
#ifdef _MSC_VER
bool __fastcall StopSound(Sound* s,void*)
#else
bool StopSound(Sound* s)
#endif
{s->unk08=2;Event("stop:%u",unsigned(s->soundKey));return true;}
const std::uintptr_t kAddr_SoundStop=(std::uintptr_t)&StopSound;
}
'''+strip((ROOT/'drivables/EngineDemand.cpp').read_text())+'\nnamespace Drivables::Frozen {\nstatic bool s_prevIgnKey=false;static float s_prevIgniteThrottle=0;\n'
fields={'s_cfg':'cfg','s_aiDriving':'ai','s_engineOn':'engineDemand.running','s_engStartTimer':'engineDemand.startTimer','s_rpm':'rpm','s_boostActive':'boost','s_vehRefID':'vehicleID','s_surface':'surface','s_dmgHpFrac':'engineDemand.healthFraction','s_dmgPoll':'engineDemand.healthPoll','s_misfireTimer':'engineDemand.misfireTimer','s_misfireCut':'engineDemand.misfireCut'}
code+='\n'.join(f'#define {a} (s_cur->{b})' for a,b in fields.items())+'\nbool VertibirdAudio(){return SessionAudio::VertibirdAudio(s_cfg);}\n'
for marker in ['static void PlayLifecycleSound(','static void StartEngineRunning(','static bool ProfileAudio(','static void StartVehicleLoops(','static void EngineCut(','static void TryIgnite(']:code+=fn(old,marker).replace('s_dynamics.engineOmega','s_cur->omega')+'\n'
a=old.index('\t\tif (s_cfg.damageFx && IsMotorized(s_cfg) && !UsesRotorcraftPresentation(s_cfg))',old.index('static bool ProduceDrivingControls('));b=old.index('\n\t\tfloat throttle =',a)
code+='void Damage(float dt){TESObjectREFR* veh=&bank.vehicle;\n'+old[a:b].replace('s_actions.throttle','bank.throttle')+'\n}\n'
a=old.index('\t\tbool ignKey =',b);b=old.index('\n\t\tif (s_rollover)',a)
code+='void Input(){float& throttle=bank.throttle;\n'+old[a:b].replace('s_cfg.keyForward','kFakeKeyForward')+'\n}\n}\n'
current=legacy_bank_schema((args.source or ROOT/'Drivables.cpp').read_text())
if 'EngineDemand::Ignite(' not in current:
 current=(ROOT/'build/core_to_5000/engine_demand/integration_preview/Drivables.cpp').read_text()
code+='namespace Drivables::Bridge {\n'
for marker in ['static void StartVehicleLoops(', 'static void EngineCut(', 'static void TryIgnite(']:
 code+=fn(current,marker).replace('s_dynamics.engineOmega','bank.omega')+'\n'
for call,name,argument,prelude in [('ApplyDamage','Damage','float dt','TESObjectREFR* veh=&bank.vehicle;'),('UpdateIgnition','Input','','float& throttle=bank.throttle;')]:
 start=current.index('EngineDemand::'+call+'(');end=current.index(';',start)+1
 body=current[start:end].replace('s_dynamics.engineOmega','bank.omega').replace('s_actions.throttle','bank.throttle')
 code+=f'void {name}({argument}){{{prelude}\n'+body+'\n}\n'
code+='}\n'+'\n'.join('#undef '+a for a in fields)+'\n'
code+=r'''
using namespace Drivables;
std::vector<unsigned> Snapshot(){
 std::vector<unsigned> v;
 for(float f:{bank.engineDemand.startTimer,bank.engineDemand.healthFraction,bank.engineDemand.healthPoll,bank.engineDemand.misfireTimer,bank.engineDemand.misfireCut,bank.rpm,bank.omega,bank.throttle,bank.audio.volHoverStrain,bank.audio.volHoverBrake,bank.audio.volLow,bank.audio.frame.prevShiftTimer})v.push_back(bits(f));
 for(bool b:{bank.engineDemand.running,bank.boost,cranking,traceActive,bank.audio.frame.shiftStartPending,bank.audio.frame.shiftReversalPending})v.push_back(b);
 for(Sound* s:{&bank.audio.sndIdle,&bank.audio.sndLow,&bank.audio.sndHigh}){v.push_back(unsigned(s->soundKey));v.push_back(s->byte04);v.push_back(unsigned(s->unk08));}
 v.push_back(randomState);v.push_back(nextSound);return v;
}
void Prepare(unsigned i){
 bank=Bank();bank.ai=i%3==0;bank.vehicleID=11+i%5;bank.surface=i%7;bank.boost=i%2;
 bank.engineDemand.running=i%4==0;bank.engineDemand.startTimer=i%7==0?.2f:0;
 bank.engineDemand.healthFraction=(i%41)*.025f;bank.engineDemand.healthPoll=i%3==0?.02f:0;
 bank.engineDemand.misfireTimer=i%5==0?.05f:0;bank.engineDemand.misfireCut=i%3==0?.08f:0;
 bank.vehicle.baseHealth=i%7?100:0;bank.vehicle.currentHealth=float(i%47);
 bank.cfg.bicycle=i%11==0;bank.cfg.motorcycle=i%13==0;bank.cfg.fixedWing=i%5==0;
 bank.cfg.rotorcraftPresentation=i%17==0;bank.cfg.damageFx=i%9!=0;bank.cfg.fuelOn=i%2;
 bank.cfg.profileExhaust=i%2;bank.cfg.ignitionOverridesProfile=i%3==0;bank.cfg.engineIdleRPM=i%7==0?0:float(500+i%701);
 strcpy(bank.cfg.audioProfile,i%4==0?"vertibird":"legacy");strcpy(bank.cfg.sndIgnition,i%6==0?"none":"ignition");strcpy(bank.cfg.sndDisengage,"disengage");
 bank.cfg.keyIgnition=1;keys[1]=i%3==0;keys[2]=i%7<4;
 bank.audio.frame.dismountAudioStarted=i%8==0;bank.audio.frame.prevShiftTimer=.3f;bank.audio.frame.shiftStartPending=bank.audio.frame.shiftReversalPending=true;
 bank.audio.sndIdle.soundKey=i%2?41:0xFFFFFFFF;bank.audio.sndLow.soundKey=i%3?42:0xFFFFFFFF;bank.audio.sndHigh.soundKey=i%5?43:0xFFFFFFFF;
 bank.audio.sndHoverStrain.soundKey=44;bank.audio.sndBrake.soundKey=45;
 bank.rpm=800+i%731;bank.omega=bank.rpm*.1f;bank.throttle=float(int(i%7)-2)*.2f;
 selected=i%3!=0;hasStart=i%5!=0;hasShutdown=i%7!=0;cranking=i%11==0;failedEngines=i%23==0;fuel=i%13?20:0;traceActive=i%3==0;
 nextSound=100;randomState=i+1;calls.clear();
}
int main(){
 for(unsigned i=0;i<18000;++i){
  unsigned op=i%6;float dt=.005f*(1+i%31);Prepare(i);if(i%37==0)Frozen::s_prevIgniteThrottle=0;
  if(op==0)Frozen::TryIgnite();if(op==1)Frozen::StartVehicleLoops();if(op==2)Frozen::EngineCut("test");if(op==3)Frozen::Damage(dt);if(op==4)Frozen::Input();
  if(op==5){Frozen::Damage(dt);Frozen::Input();Frozen::StartVehicleLoops();Frozen::EngineCut("sequence");}
  auto expected=Snapshot();auto trace=calls;Prepare(i);if(i%37==0)EngineDemand::ResetPlayerThrottle();
  if(op==0)Bridge::TryIgnite();if(op==1)Bridge::StartVehicleLoops();if(op==2)Bridge::EngineCut("test");if(op==3)Bridge::Damage(dt);if(op==4)Bridge::Input();
  if(op==5){Bridge::Damage(dt);Bridge::Input();Bridge::StartVehicleLoops();Bridge::EngineCut("sequence");}
  if(expected!=Snapshot()||trace!=calls||Frozen::s_prevIgnKey!=EngineDemand::s_previousKey||bits(Frozen::s_prevIgniteThrottle)!=bits(EngineDemand::s_previousThrottle)){printf("FAIL engine %u op %u\n",i,op);return 1;}
 }
 puts("EngineDemand: 18000 exact state/key/RNG/native-publication replays passed");
 bank.audio.npcEngine=42;Bridge::EngineCut("npc test");assert(!bank.audio.npcEngine);
 //an ai driver whose engine an impact cut turns the key with throttle and drives on once it catches
 bank=Bank();bank.ai=true;bank.cfg.fuelOn=true;fuel=20;failedEngines=false;Bridge::EngineCut("impact");
 assert(!bank.engineDemand.running&&EngineDemand::CanRun(bank.engineDemand,bank.cfg,bank.vehicleID));
 bank.throttle=1;Bridge::Input();assert(!bank.engineDemand.running&&bank.engineDemand.startTimer>1&&bank.throttle==0);
 bank.throttle=1;Bridge::Input();assert(bank.engineDemand.startTimer>1&&bank.throttle==0);
 Bridge::StartVehicleLoops();bank.throttle=1;Bridge::Input();assert(bank.engineDemand.running&&bank.throttle==1);
 bank.engineDemand.running=false;bank.engineDemand.startTimer=0;bank.throttle=-1;Bridge::Input();assert(bank.engineDemand.startTimer>1);
 //a dry tank, failed aircraft engines or a ride with no engine never become runnable and keep the throttle shut
 for(unsigned c=0;c<3;++c){
  bank=Bank();bank.ai=true;bank.cfg.fuelOn=c==0;fuel=c==0?0:20;bank.cfg.fixedWing=c==1;failedEngines=c==1;bank.cfg.livingMount=c==2;
  Bridge::EngineCut("impact");assert(!EngineDemand::CanRun(bank.engineDemand,bank.cfg,bank.vehicleID));
  bank.throttle=1;Bridge::Input();assert(!bank.engineDemand.running&&bank.engineDemand.startTimer==0&&bank.throttle==0);
  bank.engineDemand.running=true;assert(EngineDemand::CanRun(bank.engineDemand,bank.cfg,bank.vehicleID));
 }
 failedEngines=false;fuel=20;
 puts("EngineDemand: a cut ai engine restarts on throttle after the ignition delay, dry, failed and engineless rides stay off");
}
'''
cpp=WORK/'engine.cpp';cpp.write_text(code)
for name,flags in ([] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]):
 exe=WORK/name;subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
if args.native:
 def win(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
 for name,flags in [('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])]:
  exe=WORK/(name+'.exe');bat=WORK/(name+'.bat');cmd=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
  bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+cmd+'\nexit /b %errorlevel%\n')
  subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=WORK,check=True);subprocess.run([str(exe)],check=True)
