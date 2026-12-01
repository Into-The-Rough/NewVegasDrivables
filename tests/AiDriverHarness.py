"""Replay the complete AI identity/protection owner against 12def5d6."""
from pathlib import Path
import argparse
import difflib
import os
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BASELINE = '12def5d6'
p = argparse.ArgumentParser()
p.add_argument('--native', action='store_true')
p.add_argument('--source-root', type=Path, default=ROOT)
args = p.parse_args()
work = ROOT / 'build/core_to_10000/ai_driver/replay' / ('native' if args.native else 'host')
work.mkdir(parents=True, exist_ok=True)


def old(name):
    return subprocess.check_output(['git', 'show', BASELINE + ':' + name], cwd=ROOT, text=True)


def function(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 0
    for token in re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|[{}]', source[brace:], re.S):
        if token.group() == '{':
            depth += 1
        elif token.group() == '}':
            depth -= 1
            if not depth:
                return source[start:brace + token.end()]
    raise AssertionError(signature)


def between(source, first, last):
    start = source.index(first)
    return source[start:source.index(last, start)]


core = old('Drivables.cpp')
candidate = (args.source_root / 'Drivables.cpp').read_text()
assert 's_aiNpc.Bind(npc);' in candidate, 'candidate must contain the integrated AI driver owner'

prefix = r'''
#include <cassert>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#ifdef _MSC_VER
using UInt32=unsigned long;
#define EDX ,void*
#else
using UInt32=std::uint32_t;
#define __fastcall
#define __thiscall
#define EDX
#endif
using UInt8=unsigned char;
constexpr UInt32 kXData_ExtraGhost=31;
struct BaseExtraList{bool ghost=false;bool HasType(UInt32 type)const{assert(type==31);return ghost;}};
struct BaseProcess{struct CachedValues{enum{kCached_IsGhost=0x10000000};UInt32 flags=0;}*cachedValues=nullptr;};
#pragma pack(push,4)
struct TESForm{UInt32 refID=0,flags=0;bool actor=true;bool IsActor()const{return actor;}};
struct ActorFields{TESForm*baseForm=nullptr;TESForm*parentCell=nullptr;BaseExtraList extraDataList;BaseProcess*baseProcess=nullptr;UInt32 lifeState=0;bool model=true;};
struct Actor:TESForm,ActorFields{
 char beforeSit[0x1ac-sizeof(TESForm)-sizeof(ActorFields)]={};UInt32 sitSleepState=0;
 bool GetDisabled()const{return false;}
 bool IsDeleted()const{return (flags&0x20)!=0;}
 bool GetDead()const{return lifeState==1||lifeState==2;}
 void*GetRefNiNode()const{return model?(void*)this:nullptr;}
 bool GetIsGhost()const;
};
#pragma pack(pop)
static_assert(offsetof(Actor,sitSleepState)==0x1ac);
static_assert(sizeof(UInt32)==4);
GHOST_GETTER
namespace Drivables{
std::map<UInt32,TESForm*>forms;unsigned nativeCalls=0,lookups=0;
void Log(const char*format,...){va_list a;va_start(a,format);vprintf(format,a);putchar('\n');va_end(a);}
TESForm*LookupForm(UInt32 id){++lookups;auto it=forms.find(id);return it==forms.end()?nullptr:it->second;}
void __fastcall NativeGhost(Actor*actor EDX,bool on){
 ++nativeCalls;actor->extraDataList.ghost=on;
 if(actor->baseProcess&&actor->baseProcess->cachedValues){
  auto&flags=actor->baseProcess->cachedValues->flags;
  if(on)flags|=0x10000000;else flags&=~0x10000000;
 }
 Log("native ghost %08X %u",actor->refID,on?1u:0u);
}
template<class... A>void ThisCall(uintptr_t address,Actor*actor,A... a){
 assert(address==0x8acf10);
 ((void(__thiscall*)(Actor*,A...))&NativeGhost)(actor,a...);
}
SET_GHOST
HAS_GHOST
}
OWNER
namespace Drivables{
STATE
bool s_aiDriving=true;struct{bool aiDriverSitState=true;}s_cfgGlobal;
RESOLVE_FUNCTIONS
void Bind(Actor*npc){BIND}
void Apply(Actor*npc,bool protect){APPLY}
void Release(const char*why){RELEASE}
void Save(){SAVE}
void Reset(){RESET}
UInt32 RefID(){return REFID;}
bool Match(UInt32 id,Actor*actor){return MATCH;}
bool OwnedGhost(){return OWNED;}
bool AppliedGhost(){return APPLIED;}
Actor*Owned(){return OWNED_ACTOR;}
Actor*Resolve(){return LIVE_ACTOR;}
}
using namespace Drivables;
Actor rider,replacement,otherRider;TESForm base,otherBase,cell;BaseProcess process;
BaseProcess::CachedValues cache;unsigned scenarios=0;
void Fresh(){
 Reset();rider=Actor();replacement=Actor();otherRider=Actor();base.refID=0x100;otherBase.refID=0x101;cell.refID=0x200;
 rider.refID=replacement.refID=0x300;otherRider.refID=0x301;
 rider.baseForm=replacement.baseForm=otherRider.baseForm=&base;
 rider.parentCell=replacement.parentCell=otherRider.parentCell=&cell;
 cache.flags=0x123;process.cachedValues=&cache;rider.baseProcess=&process;
 forms.clear();forms[rider.refID]=&rider;forms[otherRider.refID]=&otherRider;
 nativeCalls=lookups=0;s_aiDriving=true;s_cfgGlobal.aiDriverSitState=true;
}
void Snapshot(const char*label){
 Actor*owned=Owned();Actor*live=Resolve();
 printf("state %s %u %u %u %u %u %u %u %u %u %u %u %u\n",label,(unsigned)RefID(),
  Match(rider.refID,&rider),Match(replacement.refID,&replacement),OwnedGhost(),AppliedGhost(),
  owned==&rider,live==&rider,(unsigned)rider.sitSleepState,rider.extraDataList.ghost,(unsigned)cache.flags,nativeCalls,lookups);
}
void Resolution(){
 for(unsigned invalid=0;invalid<11;++invalid){
  Fresh();Bind(&rider);Apply(&rider,true);++scenarios;
  if(invalid==1)forms.clear();if(invalid==2)forms[rider.refID]=&replacement;
  if(invalid==3)rider.actor=false;if(invalid==4)rider.flags|=0x20;
  if(invalid==5)rider.baseForm=nullptr;if(invalid==6)rider.baseForm=&otherBase;
  if(invalid==7)rider.parentCell=nullptr;if(invalid==8)rider.lifeState=1;if(invalid==9)rider.lifeState=2;
  if(invalid==10)rider.lifeState=3;
  assert((Owned()!=nullptr)==(invalid==0||invalid>=7));
  assert((Resolve()!=nullptr)==(invalid==0||invalid==10));
  Snapshot("resolution");Release("resolution");Snapshot("released");
  assert(rider.sitSleepState==((invalid>=1&&invalid<=6)?3:0));
  assert(rider.extraDataList.ghost==(invalid>=1&&invalid<=6));
 }
}
void Protection(){
 for(unsigned setup=0;setup<16;++setup)for(unsigned model=0;model<2;++model)for(unsigned sit=0;sit<2;++sit){
  Fresh();++scenarios;rider.extraDataList.ghost=(setup&1)!=0;
  if(setup&2)cache.flags|=0x10000000;if(setup&4)process.cachedValues=nullptr;if(setup&8)rider.baseProcess=nullptr;
  bool initialExtra=rider.extraDataList.ghost,initialEffective=rider.GetIsGhost();
  bool owned=!initialExtra&&!initialEffective;rider.model=model!=0;s_cfgGlobal.aiDriverSitState=sit!=0;Bind(&rider);
  assert(OwnedGhost()==owned);Snapshot("bound");Apply(&rider,true);Apply(&rider,true);Snapshot("protected");
  assert(AppliedGhost()==owned);assert(rider.sitSleepState==((model&&sit)?3:0));
  unsigned calls=nativeCalls;s_aiDriving=false;Save();assert(nativeCalls==calls);s_aiDriving=true;
  Save();Snapshot("save");calls=nativeCalls;Save();assert(nativeCalls==calls);
  assert(!AppliedGhost()&&!rider.sitSleepState);
  assert(rider.extraDataList.ghost==initialExtra);
  Apply(&rider,true);Snapshot("reapplied");Save();Snapshot("resaved");
  Apply(&rider,false);Snapshot("exposed");Release("end");Reset();Snapshot("reset");
 }
}
void Boundaries(){
 Fresh();++scenarios;Save();Release("empty");Snapshot("empty");
 Bind(&rider);Apply(&rider,true);rider.sitSleepState=7;Release("external sit");assert(rider.sitSleepState==7);Snapshot("external sit retained");
 Fresh();Bind(&rider);Apply(&rider,true);Reset();assert(rider.extraDataList.ghost&&rider.sitSleepState==3);Snapshot("reset is not release");
 Fresh();Bind(&rider);Apply(&rider,true);auto saved=s_aiNpc;s_aiNpc=decltype(s_aiNpc)();Bind(&otherRider);Apply(&otherRider,false);Snapshot("other bank");s_aiNpc=saved;Release("copied bank");assert(!rider.extraDataList.ghost&&!rider.sitSleepState);Snapshot("restored bank");
 Fresh();Bind(&rider);Apply(&rider,true);Bind(&otherRider);assert(RefID()==otherRider.refID&&AppliedGhost());Snapshot("bind preserves flags");
 Fresh();Bind(&rider);forms.erase(rider.refID);rider=Actor();rider.refID=0x300;rider.baseForm=&otherBase;rider.parentCell=&cell;forms[rider.refID]=&rider;assert(!Owned());Snapshot("same address new base");
 Fresh();Bind(&rider);base.refID=0x999;assert(!Owned());Snapshot("base identity changed in place");
 Fresh();Bind(&rider);rider.flags|=0x20;rider.baseForm=nullptr;assert(Match(rider.refID,&rider));assert(!Owned());Snapshot("diagnostic match remains narrow");
 Fresh();Bind(&rider);Save();Apply(&rider,false);Save();Snapshot("save gate cleared without protect");
}
int main(){Resolution();Protection();Boundaries();printf("scenarios %u\n",scenarios);}
'''


def translation(previous):
    source = core if previous else candidate
    bind = between(source, '\t\ts_aiNpc.refID = npc->refID;' if previous else '\t\ts_aiNpc.Bind(npc);', '\t\tLogCombatActorState(')
    apply = between(source, '\t\tif (s_aiNpc.ghostOwned' if previous else '\t\ts_aiNpc.ApplyProtection(', '\t\tif (s_cfgGlobal.aiDriverClearHeadTrack')
    replacements = {
        'GHOST_GETTER': function(core, 'bool Actor::GetIsGhost() const'),
        'SET_GHOST': function(core, 'void SetActorGhost('),
        'HAS_GHOST': function(core, 'bool ActorHasGhost('),
        'BIND': bind,
        'APPLY': apply,
    }
    if previous:
        replacements.update(OWNER='', STATE=function(old('drivables/CoreState.h'), 'struct AiNpcDriver') + '; AiNpcDriver s_aiNpc;',
                            RESOLVE_FUNCTIONS='\n'.join(function(core, sig) for sig in ['static Actor* AiNpcOwnedActor()\n', 'static Actor* AiNpcResolve()\n', 'static void AiNpcReleaseProtection(', 'void AiSaveGameRelease()']),
                            RELEASE='AiNpcReleaseProtection(why);', SAVE='AiSaveGameRelease();', RESET='s_aiNpc=AiNpcDriver();',
                            REFID='s_aiNpc.refID', MATCH='s_aiNpc.refID==id&&s_aiNpc.identity==(UInt32)actor',
                            OWNED='s_aiNpc.ghostOwned', APPLIED='s_aiNpc.ghosted', OWNED_ACTOR='AiNpcOwnedActor()', LIVE_ACTOR='AiNpcResolve()')
    else:
        owner = (args.source_root / 'drivables/AiDriver.cpp').read_text()
        owner = '\n'.join(line for line in owner.splitlines() if not line.startswith('#include'))
        replacements.update(OWNER='#include "drivables/AiDriver.h"\n#include "drivables/ActorProtectionApi.h"\n' + owner,
                            STATE='AiDriver::State s_aiNpc;', RESOLVE_FUNCTIONS='', RELEASE='s_aiNpc.ReleaseProtection(why);',
                            SAVE='s_aiNpc.BeforeSave(s_aiDriving);', RESET='s_aiNpc.Reset();', REFID='s_aiNpc.RefID()',
                            MATCH='s_aiNpc.Matches(id,actor)', OWNED='s_aiNpc.GhostOwned()', APPLIED='s_aiNpc.GhostApplied()',
                            OWNED_ACTOR='s_aiNpc.OwnedActor()', LIVE_ACTOR='s_aiNpc.Resolve()')
    out = prefix
    for key in sorted(replacements, key=len, reverse=True):
        out = re.sub(r'\b' + key + r'\b', lambda _: replacements[key], out)
    return out


def windows(path):
    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


modes = [('win32', ['/O2', '/fp:precise']), ('win32_rtc', ['/Od', '/RTC1'])] if args.native else [
    ('optimized', ['-O2', '-no-pie']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]
for mode, flags in modes:
    results = {}
    for label, previous in [('baseline', True), ('candidate', False)]:
        cpp = work / (label + '.cpp')
        cpp.write_text(translation(previous))
        exe = work / (label + '-' + mode + ('.exe' if args.native else ''))
        if args.native:
            command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags,
                                               '/I' + windows(args.source_root), windows(cpp), '/Fe:' + windows(exe)])
            bat = work / (label + '.bat')
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=work, check=True)
        else:
            subprocess.run(['g++', '-std=c++17', '-fpermissive', '-Wno-invalid-offsetof',
                            *flags, '-I', str(args.source_root), str(cpp), '-o', str(exe)], check=True)
        result = subprocess.run([str(exe)], capture_output=True, text=True,
                                env=dict(os.environ, ASAN_OPTIONS='detect_leaks=1'))
        (work / (label + '-' + mode + '.log')).write_text(result.stdout + result.stderr)
        assert result.returncode == 0 and not result.stderr, result.stdout + result.stderr
        results[label] = result.stdout
    if results['baseline'] != results['candidate']:
        print(''.join(difflib.unified_diff(results['baseline'].splitlines(True), results['candidate'].splitlines(True)))[:12000])
        raise SystemExit(mode + ' differs')
    print(mode, 'whole-owner replay matches:', len(results['candidate'].splitlines()), 'records', flush=True)
