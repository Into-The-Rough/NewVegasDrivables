"""Replay the complete warp owner, native thunks and installation against frozen core."""
from pathlib import Path
import argparse,subprocess,tempfile,re,sys
ROOT=Path(__file__).resolve().parents[1]
BASELINE='a8b58663845edd170f73705d1c42ec945a7dbce9'
p=argparse.ArgumentParser();p.add_argument('--native',action='store_true');p.add_argument('--core',type=Path,default=ROOT/'Drivables.cpp');a=p.parse_args()
sys.path.insert(0,str(ROOT/'tools'))
from core_inventory import inventory
old=subprocess.check_output(['git','show',BASELINE+':Drivables.cpp'],cwd=ROOT,text=True)
start=old.index('\tstatic UInt32 s_engineWarpOrig = 0;');end=old.index('\tstatic AnimData* __fastcall CreatureGetAnimationHook',start)
body=old[start:end]
x=old.index('\t\ts_engineWarpOrig = 0x9DF010;');y=old.index('\n\t\tCamTrim::InstallHook();',x)
baseline='namespace Drivables::VehicleWarpGuards {\n'+body+'\nconst UInt32* MissedPackageSlots(){return kMissedPkgSlots;}\nvoid InitHooks(){\n'+old[x:y]+'\n}\n}\n'
owner=(ROOT/'drivables/VehicleWarpGuards.cpp').read_text();owner='\n'.join(l for l in owner.splitlines() if not l.startswith('#include'))
core=a.core.read_text()
assert re.search(r'HorseFalls::InitHooks\(knockAnim\);\s*VehicleWarpGuards::InitHooks\(\);\s*TravellerCrowd::InitHooks\(\);\s*CamTrim::InstallHook\(\);',core),'owner must stay between original neighboring installs'
assert re.search(r'\{\s*s_vehRefID,\s*s_hkBody,\s*VehicleWarpGuards::MissedPackageSlots\(\)\s*\}',core)
fixture=r'''
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cstdint>
#include <cassert>
#include <cmath>
#include <limits>
#include <map>
#ifdef _MSC_VER
#include <Windows.h>
using UInt32=unsigned long;using SInt32=signed long;
#define DUMMY_EDX ,void*
#define EDX_ARG ,nullptr
#else
#include <sys/mman.h>
using UInt32=std::uint32_t;using SInt32=std::int32_t;
#define __cdecl
#define __stdcall
#define __fastcall
#define __thiscall
#define DUMMY_EDX
#define EDX_ARG
#endif
using UInt8=unsigned char;using UInt16=unsigned short;
struct NiVector3{float x=0,y=0,z=0;};
struct TESForm{UInt32 refID=0;VIRTUAL_PADDING virtual bool IsActor(){return false;}};
struct TESObjectREFR:TESForm{TESForm*baseForm=nullptr;NiVector3 position;bool actor=true;bool IsActor()override{return actor;}};
struct PlayerCharacter:TESObjectREFR{static PlayerCharacter*GetSingleton();};
PlayerCharacter player;PlayerCharacter*PlayerCharacter::GetSingleton(){return &player;}
struct Mover{char pad[0x28]={};TESObjectREFR*actor=nullptr;};
static_assert(offsetof(Mover,actor)==0x28);
UInt32 tick=0;UInt32 TestTick(){printf("tick %u\n",tick);return tick;}
#define GetTickCount TestTick
void Log(const char*fmt,...){va_list args;va_start(args,fmt);vprintf(fmt,args);putchar('\n');va_end(args);}
namespace Drivables{
namespace NativeTravellerFollow { bool Active(UInt32) { return false; } }
constexpr UInt32 kAddr_SetLocationOnReference=0x575830;
UInt32 workerBases[32]={};UInt32 workerCount=0;
bool IsWorkerVehicleBase(TESForm*base){if(!base)return false;UInt32 count=workerCount;if(count>32)count=32;for(UInt32 i=0;i<count;++i)if(base->refID==workerBases[i])return true;return false;}
void TraceCameraPositionWrite(const char*kind,TESObjectREFR*ref,const NiVector3&pos,UInt32 caller){Log("trace %s %u %.3f %.3f %.3f %08X",kind,ref->refID,pos.x,pos.y,pos.z,caller);}
}
#include "nvse/nvse/SafeWrite.h"
#include "drivables/VehicleWarpGuards.h"
#include "drivables/CameraPositionTraceApi.h"
void __stdcall SafeWrite32(UInt32 addr,UInt32 value){Log("write32 %08X %08X",addr,value);std::memcpy((void*)(uintptr_t)addr,&value,4);}
void RelJump(UInt32 addr,UInt32 value,UInt8 opcode){UInt32 displacement=value-addr-5;*(UInt8*)(uintptr_t)addr=opcode;std::memcpy((void*)(uintptr_t)(addr+1),&displacement,4);}
void __stdcall WriteRelCall(UInt32 addr,UInt32 value){Log("call %08X %08X",addr,value);RelJump(addr,value,0xE8);}
void __stdcall WriteRelJump(UInt32 addr,UInt32 value){Log("jump %08X %08X",addr,value);RelJump(addr,value,0xE9);}
UInt32 expectedCaller=0;void*expectedThis=nullptr;NiVector3*expectedPos=nullptr;
unsigned followCalls=0,creatureCalls=0,locationCalls=0,hardCalls=0,pkgCalls[4]={};
bool nativeResult=false;bool reenter=false;void(*nested)()=nullptr;
UInt32 __fastcall OriginalFollow(Mover*self DUMMY_EDX,NiVector3*pos){assert(self==expectedThis&&pos==expectedPos);++followCalls;Log("original follow %u %.1f %.1f %.1f",self->actor?self->actor->refID:0,pos->x,pos->y,pos->z);if(reenter&&nested){reenter=false;nested();}return nativeResult?1:0;}
UInt32 __fastcall OriginalCreature(TESObjectREFR*self DUMMY_EDX,NiVector3*pos){assert(self==expectedThis&&pos==expectedPos);++creatureCalls;Log("original creature %u %.1f %.1f %.1f",self->refID,pos->x,pos->y,pos->z);if(reenter&&nested){reenter=false;nested();}return 0x4321abcd;}
template<unsigned N>void __fastcall OriginalPackage(void*self DUMMY_EDX,TESObjectREFR*ref,bool flag){assert(self==(void*)(uintptr_t)(0x77000000+N));++pkgCalls[N];Log("original package %u %u %u",N,ref?ref->refID:0,flag?1:0);if(reenter&&nested){reenter=false;nested();}}
#ifdef _MSC_VER
UInt32 resumeStack=0,resumeThis=0,resumeDX=0,resumeB=0,resumeSI=0,resumeDI=0,resumeCaller=0,resumePos=0;
void CheckResume(unsigned kind){assert(resumeStack==(kind?8u:0x44u));assert(resumeThis==(UInt32)expectedThis&&resumePos==(UInt32)expectedPos&&resumeCaller==expectedCaller);assert(resumeDX==0x87654321&&resumeB==0x13572468&&resumeSI==0x24681357&&resumeDI==0x55aa55aa);if(kind)++hardCalls;else ++locationCalls;Log("resume %u %u %.1f %.1f %.1f",kind,((TESObjectREFR*)expectedThis)->refID,expectedPos->x,expectedPos->y,expectedPos->z);}
void __declspec(naked) LocationResume(){__asm{
 mov resumeThis,ecx
 mov resumeDX,edx
 mov resumeB,ebx
 mov resumeSI,esi
 mov resumeDI,edi
 mov eax,ebp
 sub eax,esp
 mov resumeStack,eax
 mov eax,[ebp+4]
 mov resumeCaller,eax
 mov eax,[ebp+8]
 mov resumePos,eax
 push 0
 call CheckResume
 add esp,4
 mov eax,0x1234abcd
 mov esp,ebp
 pop ebp
 ret 4
}}
void __declspec(naked) HardResume(){__asm{
 mov resumeThis,ecx
 mov resumeDX,edx
 mov resumeB,ebx
 mov resumeSI,esi
 mov resumeDI,edi
 mov eax,ebp
 sub eax,esp
 mov resumeStack,eax
 mov eax,[ebp+4]
 mov resumeCaller,eax
 mov eax,[ebp+8]
 mov resumePos,eax
 push 1
 call CheckResume
 add esp,4
 mov eax,0x5678abcd
 mov esp,ebp
 pop ebp
 ret 4
}}
UInt32 __declspec(naked) InvokeOne(void*target,void*self,NiVector3*pos){__asm{
 push ebp
 mov ebp,esp
 push ebx
 push esi
 push edi
 mov expectedCaller,offset returned
 mov ecx,[ebp+12]
 mov expectedThis,ecx
 mov eax,[ebp+16]
 mov expectedPos,eax
 push eax
 mov edx,0x87654321
 mov ebx,0x13572468
 mov esi,0x24681357
 mov edi,0x55aa55aa
 call dword ptr [ebp+8]
 returned:
 cmp ebx,0x13572468
 jne bad
 cmp esi,0x24681357
 jne bad
 cmp edi,0x55aa55aa
 jne bad
 lea ecx,[ebp-12]
 cmp esp,ecx
 jne bad
 pop edi
 pop esi
 pop ebx
 pop ebp
 ret
 bad:
 int 3
}}
#else
UInt32 InvokeOne(void*target,void*self,NiVector3*pos);
#endif
PRODUCTION
using namespace Drivables;
using namespace Drivables::VehicleWarpGuards;
#ifndef _MSC_VER
UInt32 InvokeOne(void*target,void*self,NiVector3*pos){expectedThis=self;expectedPos=pos;expectedCaller=0x12345678;return ((UInt32(*)(void*,NiVector3*))target)(self,pos);}
#endif
void Pointer(UInt32 value,const char*name){printf("pointer %08X %s\n",value,name);}
void MapEngine(){for(UInt32 base:{0x570000,0x8e0000,0x930000,0x9d0000,0x9e0000,0x1080000}){
#ifdef _MSC_VER
 void*p=VirtualAlloc((void*)base,0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE);
#else
 void*p=mmap((void*)(uintptr_t)base,0x10000,PROT_READ|PROT_WRITE|PROT_EXEC,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
#endif
 if(p!=(void*)(uintptr_t)base)Log("map failed %08X",base);assert(p==(void*)(uintptr_t)base);}}
void Seed(unsigned config){
 const UInt32 calls[3]={0x8e1e09,0x9defaf,0x9e8aee};for(unsigned i=0;i<3;++i){unsigned variant=config%3;config/=3;RelJump(calls[i],variant==1?0x810000:0x9df010,variant==2?0xe9:0xe8);}
 const unsigned char location[6]={0x55,0x8b,0xec,0x83,0xec,0x44},hard[6]={0x55,0x8b,0xec,0x83,0xec,8};memcpy((void*)0x575830,location,6);memcpy((void*)0x931620,hard,6);
 if(config&1)*(UInt8*)0x575830=0xe9;if(config&2)*(UInt8*)0x931625=9;
 UInt32 setpos=(UInt32)(uintptr_t)&OriginalCreature;memcpy((void*)0x1087354,&setpos,4);
 UInt32 originals[4]={(UInt32)(uintptr_t)&OriginalPackage<0>,(UInt32)(uintptr_t)&OriginalPackage<1>,(UInt32)(uintptr_t)&OriginalPackage<2>,(UInt32)(uintptr_t)&OriginalPackage<3>};for(unsigned i=0;i<4;++i)memcpy((void*)(uintptr_t)MissedPackageSlots()[i],&originals[i],4);
#ifdef _MSC_VER
 RelJump(0x575836,(UInt32)&LocationResume,0xe9);RelJump(0x931626,(UInt32)&HardResume,0xe9);RelJump(0x9df010,(UInt32)&OriginalFollow,0xe9);
#endif
}
void InvokePackage(unsigned i,TESObjectREFR*ref,bool flag){using Fn=void(__thiscall*)(void*,TESObjectREFR*,bool);
#ifdef _MSC_VER
 ((Fn)*(UInt32*)MissedPackageSlots()[i])((void*)(uintptr_t)(0x77000000+i),ref,flag);
#else
 void(*const hooks[4])(void*,void*,TESObjectREFR*,bool)={MissedPackagesHook<0>,MissedPackagesHook<1>,MissedPackagesHook<2>,MissedPackagesHook<3>};hooks[i]((void*)(uintptr_t)(0x77000000+i),nullptr,ref,flag);
#endif
}
int main(){
 setvbuf(stdout,nullptr,_IONBF,0);
 MapEngine();
 Pointer((UInt32)(uintptr_t)EngineWarpHook,"follow-hook");Pointer((UInt32)(uintptr_t)CreatureSetPosHook,"creature-hook");Pointer((UInt32)(uintptr_t)SetLocationCaptureHook,"location-hook");Pointer((UInt32)(uintptr_t)HardSetPosCaptureHook,"hard-hook");Pointer((UInt32)(uintptr_t)OriginalCreature,"creature-original");
 Pointer((UInt32)(uintptr_t)MissedPackagesHook<0>,"pkg0-hook");Pointer((UInt32)(uintptr_t)MissedPackagesHook<1>,"pkg1-hook");Pointer((UInt32)(uintptr_t)MissedPackagesHook<2>,"pkg2-hook");Pointer((UInt32)(uintptr_t)MissedPackagesHook<3>,"pkg3-hook");Pointer((UInt32)(uintptr_t)OriginalPackage<0>,"pkg0-original");Pointer((UInt32)(uintptr_t)OriginalPackage<1>,"pkg1-original");Pointer((UInt32)(uintptr_t)OriginalPackage<2>,"pkg2-original");Pointer((UInt32)(uintptr_t)OriginalPackage<3>,"pkg3-original");
 for(unsigned i=0;i<108;++i){Log("install %u",i);Seed(i);InitHooks();for(UInt32 site:{0x8e1e09,0x9defaf,0x9e8aee,0x575830,0x931620}){UInt32 disp;memcpy(&disp,(void*)(uintptr_t)(site+1),4);Log("installed %08X %u %08X %u",site,*(UInt8*)(uintptr_t)site,site+5+disp,*(UInt8*)(uintptr_t)(site+5));}}
 Seed(0);InitHooks();
 TESForm worker,other;worker.refID=10;other.refID=11;workerBases[0]=10;workerCount=1;TESObjectREFR hull,npc,object;hull.refID=77;hull.baseForm=&worker;npc.refID=78;npc.baseForm=&other;object.refID=79;object.baseForm=&worker;object.actor=false;player.refID=20;player.baseForm=&other;Mover mover;NiVector3 pos{600,0,0};
 for(TESObjectREFR*ref:{(TESObjectREFR*)nullptr,&hull,&npc,&object,(TESObjectREFR*)&player}){Log("ref %u",ref?ref->refID:0);mover.actor=ref;for(bool result:{false,true}){nativeResult=result;UInt32 value=InvokeOne((void*)EngineWarpHook,&mover,&pos);assert((value&255)==(ref&&ref->baseForm==&worker?1u:result?1u:0u));Log("result %u",value&255);}for(unsigned i=0;i<4;++i)for(bool flag:{false,true})InvokePackage(i,ref,flag);}
#ifdef _MSC_VER
 Log("installed native callers");for(UInt32 site:{0x8e1e09,0x9defaf,0x9e8aee}){const UInt8 pushArg[4]={0xff,0x74,0x24,4},ret[3]={0xc2,4,0};memcpy((void*)(site-4),pushArg,4);memcpy((void*)(site+5),ret,3);for(TESObjectREFR*ref:{&hull,&npc}){mover.actor=ref;nativeResult=false;UInt32 value=InvokeOne((void*)(site-4),&mover,&pos);assert((value&255)==(ref==&hull?1u:0u));Log("native call result %08X %u",site,value&255);}}
#endif
 for(UInt32 time:{0u,4999u,5000u,5001u,10000u,0xfffffff0u,0x20u,0x1500u}){tick=time;for(unsigned i=0;i<4;++i)InvokePackage(i,&hull,true);}
 for(float distance:{0.0f,499.0f,500.0f,501.0f,-500.0f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){pos={distance,0,0};for(TESObjectREFR*ref:{&hull,&npc,&object,(TESObjectREFR*)&player}){
 Log("position %.3f %u",distance,ref->refID);UInt32 result=InvokeOne((void*)CreatureSetPosHook,ref,&pos);assert(result==0x4321abcd);
#ifdef _MSC_VER
 result=InvokeOne((void*)0x575830,ref,&pos);assert(result==0x1234abcd);result=InvokeOne((void*)0x931620,ref,&pos);assert(result==0x5678abcd);
#else
 result=InvokeOne((void*)SetLocationCaptureHook,ref,&pos);assert(result==0x1234abcd);result=InvokeOne((void*)HardSetPosCaptureHook,ref,&pos);assert(result==0x5678abcd);
#endif
 }}
 LogSetLocationCore(nullptr,&pos,99);LogSetLocationCore(&hull,nullptr,99);LogHardSetPos(nullptr,&pos,99);LogHardSetPos(&hull,nullptr,99);LogVehicleWarp(nullptr,&pos,99);
 Log("nested original package");nested=[](){InvokePackage(3,nullptr,false);};reenter=true;InvokePackage(1,&npc,true);nested=nullptr;
 Log("worker bound");workerCount=33;workerBases[31]=11;assert(ShouldBlockEngineWarp(&npc));workerCount=0;assert(!ShouldBlockEngineWarp(&npc));
 Log("counts %u %u %u %u %u %u %u %u",followCalls,creatureCalls,locationCalls,hardCalls,pkgCalls[0],pkgCalls[1],pkgCalls[2],pkgCalls[3]);
}
'''
fixture=fixture.replace('VIRTUAL_PADDING','\n'.join(f'virtual void Padding{i}(){{}}' for i in range(64)))
# Host replay compiles the real policy/installation; native replay additionally executes every naked thunk.
host_thunks={
'EngineWarpHook':r'''static UInt32 EngineWarpHook(Mover*self,NiVector3*pos){if(ShouldBlockEngineWarp(self->actor))return 1;return OriginalFollow(self,pos);}''',
'CreatureSetPosHook':r'''static UInt32 CreatureSetPosHook(TESObjectREFR*self,NiVector3*pos){LogVehicleWarp(self,pos,expectedCaller);return OriginalCreature(self,pos);}''',
'SetLocationCaptureHook':r'''static UInt32 SetLocationCaptureHook(TESObjectREFR*self,NiVector3*pos){LogSetLocationCore(self,pos,expectedCaller);++locationCalls;Log("resume 0 %u %.1f %.1f %.1f",self->refID,pos->x,pos->y,pos->z);return 0x1234abcd;}''',
'HardSetPosCaptureHook':r'''static UInt32 HardSetPosCaptureHook(TESObjectREFR*self,NiVector3*pos){LogHardSetPos(self,pos,expectedCaller);++hardCalls;Log("resume 1 %u %.1f %.1f %.1f",self->refID,pos->x,pos->y,pos->z);return 0x5678abcd;}'''}
def prepare(source):
 if not a.native:
  spans=inventory(source)['functions']
  replacements=[]
  for name,replacement in host_thunks.items():
   span=next(x for x in spans if x['short']==name)
   oldfunc='\n'.join(source.splitlines()[span['start']-1:span['end']]);replacements.append((oldfunc,replacement))
  for oldfunc,replacement in replacements:source=source.replace(oldfunc,replacement)
  source=source.replace('(UInt32)', '(UInt32)(uintptr_t)')
  # Reads are unaligned x86 operands. memcpy is the portable host equivalent; native keeps the actual operands.
  source=source.replace('*(UInt32*)0x8E1E0A','Read32(0x8E1E0A)').replace('*(UInt32*)0x9DEFB0','Read32(0x9DEFB0)').replace('*(UInt32*)0x9E8AEF','Read32(0x9E8AEF)')
 generated=fixture.replace('PRODUCTION',source)
 if a.native:
  # Windows reserves low pages for process data. Relocate only the synthetic engine-address arena;
  # the thunk opcodes, displaced stack frames, native declarations and relative call arithmetic stay real.
  generated=re.sub(r'0x[0-9A-Fa-f]+',lambda m:hex(int(m[0],16)+0x20000000) if 0x400000<=int(m[0],16)<0x1200000 else m[0],generated)
 if not a.native:
  header=(ROOT/'nvse/nvse/SafeWrite.h').read_text().replace('#pragma once','').replace('*(SInt32*)(jumpSrc + 1)','(SInt32)Read32(jumpSrc + 1)')
  header='UInt32 Read32(UInt32 a){UInt32 v;memcpy(&v,(void*)(uintptr_t)a,4);return v;}\n'+header
  generated=generated.replace('#include "nvse/nvse/SafeWrite.h"',header)
 return generated
variants={'baseline':prepare(baseline),'candidate':prepare(owner)}
work=ROOT/'build/core_to_5000/vehicle_warp_guards';work.mkdir(parents=True,exist_ok=True)
def normalize(s):
 lines=s.splitlines();pointers=[]
 for line in lines:
  if line.startswith('pointer '):_,address,name=line.split();pointers.append((address,name))
 out='\n'.join(line for line in lines if not line.startswith('pointer '))
 for address,name in sorted(pointers,key=lambda x:len(x[0]),reverse=True):out=out.replace(address,'@'+name)
 # The only process-dependent caller is this harness's fixed InvokeOne return site.
 out=re.sub(r'(trace [^\n]+ |caller )([A-F0-9]{8})',lambda m:m[1]+('@invoke' if m[2]!='00000063' else m[2]),out)
 return out
with tempfile.TemporaryDirectory(prefix='replay-',dir=work if a.native else None) as tmp:
 tmp=Path(tmp)
 for mode,flags in ([('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])] if a.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'])]):
  results={}
  for name,source in variants.items():
   cpp=tmp/(name+'.cpp');cpp.write_text(source);(work/(name+'.cpp')).write_text(source);exe=tmp/(name+'-'+mode+('.exe' if a.native else ''))
   if a.native:
    def windows(p):return subprocess.check_output(['wslpath','-w',str(p)],text=True).strip()
    bat=tmp/(name+'.bat');command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+windows(ROOT),windows(cpp),'/Fe:'+windows(exe),'/link','/BASE:0x10000000','/DYNAMICBASE:NO']);bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',windows(bat)],cwd=tmp,check=True)
   else:subprocess.run(['g++','-std=c++17',*flags,'-no-pie','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
   result=subprocess.run([str(exe)],capture_output=True,text=True);results[name]=normalize(result.stdout);(work/(name+'-'+mode+'.log')).write_text(results[name]);assert result.returncode==0,(result.returncode,result.stdout[-2000:],result.stderr);assert not result.stderr,result.stderr
  if results['baseline']!=results['candidate']:
   import difflib
   print(''.join(difflib.unified_diff(results['baseline'].splitlines(True),results['candidate'].splitlines(True)))[:16000]);raise SystemExit(mode+' differs')
  print(f'{mode}: exact owner replay matches ({len(results["candidate"].splitlines())} records)',flush=True)
