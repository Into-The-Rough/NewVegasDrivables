#!/usr/bin/env python3
"""Replay the complete creature playback owner and SDK sound call boundaries."""
from pathlib import Path
import argparse
import os
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
old = subprocess.check_output(['git', 'show', '3dfe7321:Drivables.cpp'], cwd=ROOT, text=True)
legacy = old[old.index('\tstatic bool PlayCreatureSoundForm('):old.index('\n\tstatic void PlayOneShot(')]
legacy = 'namespace Legacy {\n' + legacy.replace('kAddr_SoundPlay', '0xAD8830') + '\n}\n'
live = (ROOT / 'audio/CreatureSounds.cpp').read_text()
assert 'CoreState.h' not in live and 's_cur' not in live
current = live[live.index('namespace Drivables'):].replace('namespace Drivables', 'namespace Current', 1)
sdk = (ROOT / 'nvse/GameSound.h').read_text()
sound = sdk[sdk.index('struct Sound\n'):sdk.index('// 254')]
manager = sdk[sdk.index('\t__forceinline void InitSoundForm('):sdk.index('\n};', sdk.index('\t__forceinline void InitSoundForm('))]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <string>
#include <vector>
#include "drivables/HorseHoofTrace.h"
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include "internal/base_defs.h"
#define NATIVE __fastcall
#define EDX ,void*
#else
using UInt32=unsigned;
using UInt8=unsigned char;
#define __thiscall
#define __cdecl
#define __forceinline inline
#define NATIVE
#define EDX
#endif
static_assert(sizeof(UInt32)==4);
#define ThisCall BoundaryThisCall
#define CdeclCall BoundaryCdeclCall
std::vector<std::string> calls;
void Log(const char* fmt,...){char s[256];va_list ap;va_start(ap,fmt);vsnprintf(s,sizeof s,fmt,ap);va_end(ap);calls.emplace_back(s);}
struct NiVector3 {float x=0,y=0,z=0;};
struct NiNode {NiVector3 at{3,4,12};const NiVector3& WorldTranslate(){return at;}};
constexpr unsigned kFormType_TESCreature=43,kFormType_TESSound=13;
struct TESForm {UInt32 refID=0x55000C33;UInt8 typeID=kFormType_TESCreature;};
struct TESSound:TESForm {};
struct TESObjectREFR {UInt32 refID=42;TESForm* baseForm=nullptr;NiNode* node=nullptr;NiVector3 position;NiNode* GetRefNiNode(){Log("node");return node;}};
TESForm* binding=nullptr;TESSound* selected=nullptr;
bool inRange=true,resolves=true,accepted=true;
TESForm* LookupForm(UInt32 id){Log("lookup %08X",id);return binding;}
uintptr_t NativeAddress(UInt32 address);
template<class R=void,class... A> R ThisCall(UInt32 address,void* self,A... a){return ((R(__thiscall*)(void*,A...))NativeAddress(address))(self,a...);}
template<class R,class... A> R CdeclCall(UInt32 address,A... a){return ((R(__cdecl*)(A...))NativeAddress(address))(a...);}
SOUND
using SoundHandle=Sound;
struct BSGameSound{enum {kFlag_UnkBit8=0x100,kFlag_3D=2,kFlag_2D=1};};
struct BSAudioManager {
 static BSAudioManager* Get(){Log("manager");static BSAudioManager s;return &s;}
 MANAGER
};
namespace HorseHoofAudio {
 void Bind(TESSound*) {}
 bool Initialize(unsigned, TESSound*, Sound&, unsigned) { return false; }
}
TESSound* NATIVE Select(TESForm* base EDX,UInt32 slot){Log("select %08X %u",base->refID,slot);return selected;}
bool __cdecl Range(TESSound* form,float x,float y,float z,float scale){Log("range %08X %.9g %.9g %.9g %.9g",form->refID,x,y,z,scale);return inRange;}
void NATIVE Init(BSAudioManager* EDX,Sound* sound,UInt32 id,UInt32 flags){Log("init %08X %u",id,flags);sound->soundKey=resolves?123:~0u;}
void NATIVE Position(Sound* sound EDX,float x,float y,float z){Log("position %u %.9g %.9g %.9g",sound->soundKey,x,y,z);}
void NATIVE Follow(Sound* sound EDX,NiNode* node){assert(node);Log("follow %u",sound->soundKey);}
bool NATIVE Play(Sound* sound EDX,bool flag){Log("play %u %u",sound->soundKey,flag);sound->unk08=1;return accepted;}
uintptr_t NativeAddress(UInt32 address){switch(address){case 0x5F92D0:return (uintptr_t)&Select;case 0x82ECA0:return (uintptr_t)&Range;case 0xAE5870:return (uintptr_t)&Init;case 0xAD8B60:return (uintptr_t)&Position;case 0xAD8F20:return (uintptr_t)&Follow;case 0xAD8830:return (uintptr_t)&Play;default:assert(false);return 0;}}
LEGACY
CURRENT
int main(){
 unsigned records=0,cases=0;
 for(unsigned n=0;n<4096;++n){
  TESForm base;TESSound form;NiNode node;TESObjectREFR actor;
  actor.baseForm=n&1?&base:nullptr;base.typeID=n&2?kFormType_TESCreature:99;
  actor.node=n&4?&node:nullptr;form.typeID=n&8?kFormType_TESSound:99;
  selected=n&16?&form:nullptr;inRange=n&32;resolves=n&64;accepted=n&128;
  bool spatial=n&256,report=n&512,trace=n&1024;TESObjectREFR* ref=n&2048?&actor:nullptr;
  binding=n%3?&form:nullptr;UInt8 mod=n%5?0x55:0xFF;
  for(unsigned route=0;route<3;++route){
   HorseHoofTrace::Playback a,b;
   calls.clear();Legacy::BindHorseHoofSound(mod);bool expected=true;
   if(route==0)expected=Legacy::PlayCreatureSound(ref,7,spatial,report,trace?&a:nullptr);
   else if(route==1)expected=Legacy::PlayCreatureSoundForm(ref,&form,spatial,report,trace?&a:nullptr);
   else Legacy::PlayCreatureSoundForm(ref,Legacy::s_horseHoofSound,true,false,&a);
   auto sequence=calls;calls.clear();Current::BindHorseHoofSound(mod);bool actual=true;
   if(route==0)actual=Current::PlayCreatureSound(ref,7,spatial,report,trace?&b:nullptr);
   else if(route==1)actual=Current::PlayCreatureSoundForm(ref,&form,spatial,report,trace?&b:nullptr);
   else Current::PlayHorseHoofSound(ref,b);
   assert(expected==actual&&calls==sequence);
   assert(a.outcome==b.outcome&&a.form==b.form&&a.key==b.key&&a.nodeOffset==b.nodeOffset);
   assert(Current::s_horseHoofSound==Legacy::s_horseHoofSound);
   records+=(unsigned)calls.size();++cases;
  }
 }
 printf("CreatureSounds: %u cases, %u ordered records matched\n",cases,records);
}
'''
source = fixture.replace('SOUND', sound).replace('MANAGER', manager)
source = source.replace('LEGACY', legacy).replace('CURRENT', current)
source = re.sub(r'\)0xAD8830\)', ')(uintptr_t)&Play)', source)
work = ROOT / 'build/core_to_10000/creature_sounds'
work.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix='native-' if args.native else 'host-', dir=work) as directory:
    path = Path(directory)
    cpp = path / 'replay.cpp'
    cpp.write_text(source)
    if args.native:
        def win(p):
            return subprocess.check_output(['wslpath', '-w', str(p)], text=True).strip()
        for name, flags in [('win32', ['/O2']), ('win32_rtc', ['/Od', '/RTC1'])]:
            binary = path / (name + '.exe')
            command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++17', '/EHsc', '/fp:precise', *flags,
                                               '/I' + win(ROOT), win(cpp), '/Fe:' + win(binary)])
            bat = path / (name + '.bat')
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', win(bat)], cwd=path, check=True)
            subprocess.run([str(binary)], check=True)
    else:
        for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
            binary = path / name
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)
