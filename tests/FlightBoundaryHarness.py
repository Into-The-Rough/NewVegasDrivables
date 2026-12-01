"""Replay the complete boundary hook owner, chaining, rollback and frame guards."""
from pathlib import Path
import subprocess,re,argparse
root=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--native',action='store_true');p.add_argument('--source-root',type=Path,default=root);args=p.parse_args()
work=root/'build/core_to_10000/flight_boundary'/('native'if args.native else'host');work.mkdir(parents=True,exist_ok=True)
old=subprocess.check_output(['git','show','12def5d6:Drivables.cpp'],cwd=root,text=True)
a=old.index('\tnamespace LoadedAreaFlightFix');b=old.index('\n\tstatic AnimData* __fastcall CreatureGetAnimationHook',a);baseline='namespace Drivables {\n'+old[a:b]+'\n}\n'
new=(args.source_root/'drivables/FlightBoundary.cpp').read_text();new='\n'.join(x for x in new.splitlines()if not x.startswith('#include'))
access=(args.source_root/'drivables/FlightBoundaryAccess.h').read_text().replace('#pragma once','')
c=(args.source_root/'Drivables.cpp').read_text();a=c.index('\tbool LoadedAreaFlightFix::ReadOwnedFlight(');end='\n\tstatic SoundPlayback::Source CurrentSoundSource();' if 'VehicleHooks::InstallActivation(' in c else '\n\tstatic AnimData* __fastcall CreatureGetAnimationHook';b=c.index(end,a);new=access+'\nnamespace Drivables {\n'+c[a:b]+'\n}\n'+new
prefix=r'''
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cassert>
#ifdef _MSC_VER
#include <Windows.h>
#define DUMMY ,void*
#define INVOKE_ACTOR WarpActorFn
#define INVOKE_BODY WarpBodyFn
#define INVOKE_EDX
#else
#include <sys/mman.h>
#define __thiscall
#define __fastcall
#define __stdcall
#define DUMMY
#define INVOKE_ACTOR void(*)(LoadedAreaBound*,void*,Actor*)
#define INVOKE_BODY void(*)(LoadedAreaBound*,void*,bhkRigidBody*,void*)
#define INVOKE_EDX nullptr,
#endif
#ifdef _MSC_VER
using UInt32=unsigned long;using SInt32=signed long;
#else
using UInt32=std::uint32_t;using SInt32=std::int32_t;
#endif
using UInt8=std::uint8_t;
struct Actor{unsigned id;};struct PlayerCharacter:Actor{static PlayerCharacter*GetSingleton();};
struct bhkRigidBody{unsigned id;};struct LoadedAreaBound{unsigned id;};
PlayerCharacter player;PlayerCharacter*PlayerCharacter::GetSingleton(){return &player;}
Actor outsider;bhkRigidBody owned,foreignBody;LoadedAreaBound bound;int moved;
unsigned actorCalls[2]={},bodyCalls[2]={},raceActorCalls=0,roadActorCalls=0,raceBodyCalls=0,roadBodyCalls=0;
bool raceActor=false,roadActor=false,raceBody=false,roadBody=false,nested=false;
void Nested();
template<unsigned N>void __fastcall ActorOriginal(LoadedAreaBound*b DUMMY,Actor*a){assert(b==&bound&&a);++actorCalls[N];if(nested){nested=false;Nested();}}
template<unsigned N>void __fastcall BodyOriginal(LoadedAreaBound*b DUMMY,bhkRigidBody*v,void*m){assert(b==&bound&&v&&m==&moved);++bodyCalls[N];if(nested){nested=false;Nested();}}
UInt32 Read32(UInt32 address){UInt32 value;memcpy(&value,(void*)(uintptr_t)address,4);return value;}
void __stdcall WriteRelCall(UInt32 site,UInt32 target){*(UInt8*)(uintptr_t)site=0xe8;UInt32 delta=target-site-5;memcpy((void*)(uintptr_t)(site+1),&delta,4);}
DETOUR
namespace Drivables{
UInt32 s_mainThreadId=1,thread=1,frame=0;
UInt32 TestThread(){return thread;}
#define GetCurrentThreadId TestThread
UInt32 DrivablesFrame(){return frame;}
struct {bool driving=true,driveActive=true,hkLive=true,hkFollowLive=false,flightAuthority=false;UInt32 vehRefID=123;UInt8*hkWorldObj=(UInt8*)&owned;struct{bool fixedWing=true;}cfg;}s_playerSession;
static auto PlayerFlight(){return s_playerSession.driving&&s_playerSession.driveActive?&s_playerSession:nullptr;}
void Log(const char*fmt,...){va_list a;va_start(a,fmt);if(strstr(fmt,"held %s")){const char*k=va_arg(a,const char*);const char*t=va_arg(a,const char*);auto v=va_arg(a,UInt32);auto b=va_arg(a,void*);auto n=va_arg(a,unsigned);printf("report %s %s %u %u %u\n",k,t,v,b==&owned,n);}else puts(strstr(fmt,"installed")?"installed":"rolled back");va_end(a);}
namespace Racing{enum class RoadCorrection{BodyRecovery};bool KeepRoadActor(Actor*){++raceActorCalls;return raceActor;}bool KeepRoadBody(bhkRigidBody*,RoadCorrection){++raceBodyCalls;return raceBody;}}
namespace RaceRoad{bool KeepLoadedActor(Actor*){++roadActorCalls;return roadActor;}bool KeepLoadedBody(bhkRigidBody*){++roadBodyCalls;return roadBody;}void BoundaryHeld(unsigned n){assert(n==1);puts("road held");}}
}
PRODUCTION
using namespace Drivables;using namespace Drivables::LoadedAreaFlightFix;
constexpr UInt32 sites[]={0x6274c8,0x628f08,0x627730,0x628ba5};
UInt32 Native(unsigned i){switch(i){case 0:return (UInt32)(uintptr_t)&ActorOriginal<0>;case 1:return (UInt32)(uintptr_t)&ActorOriginal<1>;case 2:return (UInt32)(uintptr_t)&BodyOriginal<0>;default:return (UInt32)(uintptr_t)&BodyOriginal<1>;}}
UInt32 Target(unsigned i){return sites[i]+5+Read32(sites[i]+1);}
void Nested(){auto previous=thread;thread=2;WarpBodyHook<1>(&bound,nullptr,&foreignBody,&moved);thread=previous;}
void Reset(){actorCalls[0]=actorCalls[1]=bodyCalls[0]=bodyCalls[1]=0;raceActorCalls=roadActorCalls=raceBodyCalls=roadBodyCalls=0;raceActor=roadActor=raceBody=roadBody=nested=false;thread=1;s_playerSession={};s_playerSession.hkWorldObj=(UInt8*)&owned;}
void Invoke(){
 ((INVOKE_ACTOR)(uintptr_t)Target(0))(&bound,INVOKE_EDX &player);((INVOKE_ACTOR)(uintptr_t)Target(1))(&bound,INVOKE_EDX &outsider);
 ((INVOKE_BODY)(uintptr_t)Target(2))(&bound,INVOKE_EDX &owned,&moved);((INVOKE_BODY)(uintptr_t)Target(3))(&bound,INVOKE_EDX &foreignBody,&moved);
 bool velocity=KeepFlightVelocity(&owned);printf("route %u %u %u %u %u %u %u %u %u\n",actorCalls[0],actorCalls[1],bodyCalls[0],bodyCalls[1],raceActorCalls,roadActorCalls,raceBodyCalls,roadBodyCalls,velocity);
}
int main(){
#ifdef _MSC_VER
 void*arena=VirtualAlloc((void*)0x620000,0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);assert(arena==(void*)0x620000);
#else
 void*arena=mmap((void*)0x620000,0x10000,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0);assert(arena==(void*)0x620000);
#endif
 for(unsigned fail=0;fail<4;++fail){for(unsigned i=0;i<4;++i)WriteRelCall(sites[i],Native(i));*(UInt8*)(uintptr_t)sites[fail]=0x90;assert(!InitHooks());for(unsigned i=0;i<4;++i)if(i!=fail)assert(Target(i)==Native(i));}
 for(unsigned i=0;i<4;++i)WriteRelCall(sites[i],Native(i));assert(InitHooks());
 for(unsigned bits=0;bits<512;++bits){Reset();auto&b=s_playerSession;b.driving=(bits&1)!=0;b.driveActive=(bits&2)!=0;b.hkLive=(bits&4)!=0;b.hkFollowLive=(bits&8)!=0;b.flightAuthority=(bits&16)!=0;b.cfg.fixedWing=(bits&32)!=0;b.vehRefID=bits&64?123:0;b.hkWorldObj=bits&128?(UInt8*)&owned:nullptr;thread=bits&256?1:2;frame=bits;Invoke();}
 for(unsigned mode=0;mode<8;++mode){Reset();s_playerSession.driving=false;raceActor=mode&1;roadActor=mode&2;raceBody=mode&4;roadBody=mode&2;Invoke();}
 Reset();assert(!KeepFlightActor(nullptr)&&!KeepFlightBody(nullptr)&&!KeepFlightVelocity(nullptr));s_playerSession.driving=false;nested=true;Invoke();assert(bodyCalls[1]==2);
 Reset();frame=1000;Invoke();frame=1001;Invoke();frame=1300;Invoke();s_playerSession.vehRefID=456;Invoke();puts("complete flight owner replay passed");}
'''
detour=(root/'nvse/nvse/SafeWrite.h').read_text();start=detour.index('class CallDetour');end=detour.index('// 6 bytes');detour=detour[start:end]
if not args.native:detour=detour.replace('*(SInt32*)(jumpSrc + 1)','(SInt32)Read32(jumpSrc + 1)')
for mode,flags in ([('win32',['/O2','/fp:precise']),('rtc',['/Od','/RTC1'])]if args.native else[('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'])]):
 outputs=[]
 for name,body in [('before',baseline),('after',new)]:
  if not args.native:body=body.replace('(UInt32)','(UInt32)(uintptr_t)')
  code=prefix.replace('DETOUR',detour).replace('PRODUCTION',body)
  if args.native:code=re.sub(r'0x[0-9a-fA-F]+',lambda m:hex(int(m[0],16)+0x20000000)if 0x400000<=int(m[0],16)<0x1200000 else m[0],code)
  cpp=work/(name+'.cpp');exe=work/(name+'_'+mode+('.exe'if args.native else''));cpp.write_text(code)
  if args.native:
   def win(p):return subprocess.check_output(['wslpath','-w',str(p)],text=True).strip()
   bat=work/(name+'.bat');cmd=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,win(cpp),'/Fe:'+win(exe),'/link','/BASE:0x10000000','/DYNAMICBASE:NO']);bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+cmd+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=work,check=True)
  else:subprocess.run(['g++','-std=c++17',*flags,'-no-pie',str(cpp),'-o',str(exe)],check=True)
  out=subprocess.check_output([str(exe)]);(work/(name+'_'+mode+'.out')).write_bytes(out);outputs.append(out)
 assert outputs[0]==outputs[1],mode+' replay differs'
 print(mode,'complete owner matches',len(outputs[0].splitlines()),'ordered records',flush=True)
