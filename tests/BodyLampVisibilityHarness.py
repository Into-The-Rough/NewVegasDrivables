#!/usr/bin/env python3
"""Exercise the actual lamp scene adapter across damage, refresh and repair."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/HeadlightRuntime.cpp").read_text()
def between(first, last):
    start = re.search(r"^\t(?:static )?" + re.escape(first), source, re.M).start()
    return source[start:re.compile(r"\n\t(?:static )?" + re.escape(last), re.M).search(source, start).start()]
adapter = between("void ApplyLampState(", "void KillLamp(")
breaker = between("void BreakBodyHeadlamps(", "bool LampHitCheck(")
code = r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include "dynamics/BodyDent.h"
#define __cdecl
using UInt32=unsigned;using UInt8=unsigned char;
struct NiAVObject {
 unsigned m_flags=15;
 void SetHidden(bool hidden){m_flags=(m_flags&~1u)|unsigned(hidden);}
};
struct TESObjectREFR {
 unsigned refID=1,dented=0,broken=0;NiAVObject left,right;bool loaded=true,disabled=false;
 bool GetIsReference(){return true;}bool IsDeleted(){return false;}bool GetDisabled(){return disabled;}
};
static TESObjectREFR* current=nullptr;
static TESObjectREFR* LookupForm(UInt32 id){return current&&id==current->refID?current:nullptr;}
static UInt8 LampMaskFor(UInt32 id){auto ref=LookupForm(id);return ref?ref->broken:0;}
namespace BodyDeformation {UInt8 HiddenHeadlamps(TESObjectREFR* ref){return ref->dented;}}
namespace ScrapyardCrusher {bool active=false;bool Pressing(TESObjectREFR*){return active;}}
static unsigned updates=0;
static UInt8* GetVehicleNode(TESObjectREFR* ref){return ref->loaded?(UInt8*)ref:nullptr;}
static UInt8* Find(UInt8* root,const char* name){
 auto ref=(TESObjectREFR*)root;
 return (UInt8*)(!std::strcmp(name,"HeadlampDeadL")?&ref->left:&ref->right);
}
#define kAddr_GetObjectByName ((uintptr_t)&Find)
static void UpdateSceneObject(UInt8*){++updates;}
ADAPTER
static unsigned kills=0;
static void KillLamp(TESObjectREFR* ref,UInt32 side,const char*,bool){
 ++kills;ref->broken|=1u<<side;ApplyLampState(ref,ref->broken);
}
BREAKER
int main(){
 TESObjectREFR patrol;current=&patrol;
 patrol.broken=3;RefreshBodyHeadlamps(1);
 assert(patrol.left.m_flags==14&&patrol.right.m_flags==14);
 patrol.dented=1;BreakBodyHeadlamps(1,1);assert(kills==0);
 RefreshBodyHeadlamps(1);
 assert(patrol.left.m_flags==15&&patrol.right.m_flags==14);
 unsigned before=updates;RefreshBodyHeadlamps(1);assert(updates==before);
 patrol.dented=2;RefreshBodyHeadlamps(1);
 assert(patrol.left.m_flags==14&&patrol.right.m_flags==15);
 patrol.dented=3;RefreshBodyHeadlamps(1);
 assert(patrol.left.m_flags==15&&patrol.right.m_flags==15);
 patrol.dented=0;RefreshBodyHeadlamps(1);
 assert(patrol.left.m_flags==14&&patrol.right.m_flags==14);
 patrol.broken=0;RefreshBodyHeadlamps(1);
 assert(patrol.left.m_flags==15&&patrol.right.m_flags==15);
 ScrapyardCrusher::active=true;RefreshBodyHeadlamps(1);
 assert(patrol.left.m_flags==14&&patrol.right.m_flags==14&&!patrol.broken);
 ScrapyardCrusher::active=false;RefreshBodyHeadlamps(1);
 assert(patrol.left.m_flags==15&&patrol.right.m_flags==15);
 patrol.dented=1;BreakBodyHeadlamps(1,1);RefreshBodyHeadlamps(1);
 assert(kills==1&&patrol.left.m_flags==15&&patrol.right.m_flags==15);
 patrol.dented=0;RefreshBodyHeadlamps(1);assert(patrol.left.m_flags==14);
 patrol.disabled=true;patrol.dented=1;RefreshBodyHeadlamps(1);assert(patrol.left.m_flags==14);
 patrol.disabled=false;patrol.loaded=false;RefreshBodyHeadlamps(1);assert(patrol.left.m_flags==14);
 RefreshBodyHeadlamps(999);assert(patrol.left.m_flags==14);
 puts("PASS: ordinary broken lamps visible; only dented corners hidden; already-dead lamp refreshed without another break; dent removal restores broken faces; repair/unloaded/disabled refs and unrelated flags");
}
'''.replace("ADAPTER", adapter).replace("BREAKER", breaker)
with tempfile.TemporaryDirectory(prefix="body-lamp-") as tmp:
    path = Path(tmp) / "lamp.cpp"
    path.write_text(code)
    exe = Path(tmp) / "lamp"
    subprocess.run(["g++", "-std=c++17", "-O2", "-Wall", "-Wextra", "-I", str(ROOT), str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
