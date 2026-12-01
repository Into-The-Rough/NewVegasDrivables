#!/usr/bin/env python3
"""Exercise actual hook-integrity decisions, bounded logging, and recovery order."""
from pathlib import Path
import argparse, subprocess

ROOT = Path(__file__).resolve().parents[1]

def block(source, marker):
    a = source.index(marker)
    while ';' in source[a:source.index('{', a)]:
        a = source.index(marker, a + len(marker))
    b = source.index('{', a) + 1
    depth = 1
    while depth:
        depth += (source[b] == '{') - (source[b] == '}')
        b += 1
    return source[a:b]

def compile_run(code, work, label, native=False):
    work.mkdir(parents=True, exist_ok=True)
    source = work/(label+'.cpp'); source.write_text(code)
    def win(path): return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
    modes = [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]
    if native: modes = [('win32', ['/O2', '/fp:precise']), ('rtc', ['/Od', '/RTC1'])]
    result = {}
    for mode, flags in modes:
        exe = work/(label+'_'+mode+('.exe' if native else ''))
        if native:
            bat = work/(label+'_'+mode+'.bat')
            command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', *flags, win(source), '/Fe:'+win(exe)])
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', win(bat)], cwd=work, check=True)
        else:
            subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', *flags, str(source), '-o', str(exe)], check=True)
        output = subprocess.check_output([str(exe)])
        (work/(label+'_'+mode+'.out')).write_bytes(output)
        result[mode] = output
    return result

PREFIX = r'''
#ifdef _MSC_VER
using UInt32=unsigned long;
#else
#include <cstdint>
using UInt32=uintptr_t;
#endif
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <vector>
using CreatureActivateFn=UInt32;
using ActorMoveFn=UInt32;
using CreatureMagicTargetFn=UInt32;
using VATSLoSFn=UInt32;
UInt32 s_canaryPre=0,s_canaryPost=0,s_originalCreatureActivate=0,s_originalCreatureActivateBackup=0;
UInt32 s_originalCreatureMove=0,s_originalCreatureMagicTarget=0,s_originalVATSLoS=0,s_hookBackups[4]{};
unsigned logs=0,recoveries=0;UInt32 currentLogged[5]{},savedLogged[4]{};
namespace VehicleProfiles {
 std::vector<UInt32> forms;UInt32 expected=0;
 const auto& BaseForms(){return forms;} UInt32 WorkerBaseCount(){return expected;}
 void RecoverBaseForms(){
  assert(s_canaryPre==0xC0FFEE01&&s_canaryPost==0xC0FFEE02);
  const UInt32 actual[]={s_originalCreatureActivate,s_originalCreatureMove,s_originalCreatureMagicTarget,s_originalVATSLoS};
  for(unsigned i=0;i<4;i++)assert(!s_hookBackups[i]||actual[i]==s_hookBackups[i]);
  ++recoveries;forms.resize(expected);
 }
}
void Log(const char* format,...){
 ++logs;va_list args;va_start(args,format);
 if(strstr(format,"CORRUPTION: hooks"))for(auto& x:currentLogged)x=va_arg(args,UInt32);
 if(strstr(format,"CORRUPTION: saved"))for(auto& x:savedLogged)x=va_arg(args,UInt32);
 va_end(args);
}
'''

CASES = r'''
int main(){
 unsigned count=0;
 for(unsigned failure=0;failure<8;failure++)for(unsigned backupMask=0;backupMask<16;backupMask++)for(unsigned expected=0;expected<3;expected++){
  s_canaryPre=failure&1?0:0xC0FFEE01;s_canaryPost=0xC0FFEE02;
  s_originalCreatureActivate=failure&2?11:101;s_originalCreatureActivateBackup=101;
  s_originalCreatureMove=12;s_originalCreatureMagicTarget=13;s_originalVATSLoS=14;
  for(unsigned i=0;i<4;i++)s_hookBackups[i]=backupMask&(1<<i)?201+i:0;
  VehicleProfiles::expected=expected;VehicleProfiles::forms.resize(failure&4?expected+1:expected);
  logs=recoveries=0;for(auto& x:currentLogged)x=0;for(auto& x:savedLogged)x=0;
  const UInt32 before[]={s_originalCreatureActivate,s_originalCreatureMove,s_originalCreatureMagicTarget,s_originalVATSLoS};
  bool formsBad=expected&&(failure&4);bool bad=(failure&3)||formsBad;
  CheckTyreCanaries();
  assert(logs==(bad?3u:0u)&&recoveries==unsigned(formsBad));
  assert(s_canaryPre==0xC0FFEE01&&s_canaryPost==0xC0FFEE02);
  const UInt32 after[]={s_originalCreatureActivate,s_originalCreatureMove,s_originalCreatureMagicTarget,s_originalVATSLoS};
  for(unsigned i=0;i<4;i++)assert(after[i]==(bad&&s_hookBackups[i]?s_hookBackups[i]:before[i]));
  if(bad){
   assert(currentLogged[0]==before[0]&&currentLogged[1]==101);
   for(unsigned i=1;i<4;i++)assert(currentLogged[i+1]==before[i]);
   for(unsigned i=0;i<4;i++)assert(savedLogged[i]==s_hookBackups[i]);
  }
  count++;
 }
 s_canaryPre=0xC0FFEE01;s_canaryPost=0xC0FFEE02;s_originalCreatureActivate=77;s_originalCreatureActivateBackup=0;
 VehicleProfiles::expected=0;VehicleProfiles::forms.resize(9);logs=0;CheckTyreCanaries();assert(!logs&&s_originalCreatureActivate==77);
 printf("hook integrity: %u corrupt/clean/partial-backup cases and zero-backup gate passed\n",count);
}
'''

if __name__ == '__main__':
    p=argparse.ArgumentParser();p.add_argument('--source',type=Path,default=ROOT/'drivables/Tyres.cpp');p.add_argument('--native',action='store_true');args=p.parse_args()
    source=args.source.read_text()
    if args.source == ROOT/'drivables/Tyres.cpp' and 'void CheckTyreCanaries()' not in source:
        source=(ROOT/'drivables/VehicleHooks.cpp').read_text()
    marker='void CheckTyreCanaries()' if 'void CheckTyreCanaries()' in source else 'void CheckIntegrity()'
    check=block(source,marker).replace(marker,'void CheckTyreCanaries()')
    assert 'const UInt32 current[]' in check and 'const UInt32 saved[]' in check, 'bounded diagnostic prerequisite not integrated; pass --source for its preview'
    assert 'b[row' not in check and '&s_originalCreatureActivate' not in check
    code=PREFIX+block(source,'static void HealHookPointers()')+'\n'+check+'\n'+CASES
    for mode,output in compile_run(code,ROOT/'build/core_to_10000/vehicle_hooks'/('integrity_native'if args.native else'integrity_host'),'integrity',args.native).items():
        print(mode+': '+output.decode().strip())
