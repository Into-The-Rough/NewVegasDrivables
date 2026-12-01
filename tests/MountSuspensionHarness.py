#!/usr/bin/env python3
"""Actual mount owner and projected/live scene adapters versus frozen full functions."""
from pathlib import Path
import importlib.util
import os
import re
import subprocess
import sys
import tempfile
ROOT=Path(__file__).resolve().parents[1]
import SuspensionFixtureSchema as mod
old=subprocess.check_output(['git','show',mod.BASE+':Drivables.cpp'],cwd=ROOT,text=True)
state=subprocess.check_output(['git','show',mod.BASE+':drivables/CoreState.h'],cwd=ROOT,text=True)
core=(ROOT/'Drivables.cpp').read_text()
if 'MountSuspension::Capture(' not in core:
    spec=importlib.util.spec_from_file_location('mount_integration',ROOT/'build/core_to_5000/integrate_mount_suspension.py')
    integration=importlib.util.module_from_spec(spec);spec.loader.exec_module(integration)
    _,projected=integration.prepare();core=projected['Drivables.cpp']
block=mod.block
markers=['void BindNodeRest(','static void RestoreNodeRest(','float RestZ(','static void CaptureHkMountPresentation(','float RestHover(']
legacy='namespace RestingVehicle {using Drivables::RestingVehicle::MountPose;using Drivables::RestingVehicle::ReadMountPose;\n'+block(old,'bool CaptureMount(')+'\n'+block(old,'void SeedMount(')+'\n}\n'+'\n'.join(block(old,m) for m in markers)
#schema translation only; all original control flow and field consumption remain frozen.
legacy=mod.owned_bank_schema(legacy)
macros=''
for name in sorted(set(re.findall(r'\bs_\w+',legacy))):
    match=re.search(r'^#define '+name+r' .+$',state,re.M)
    if match: macros+=match.group()+'\n'
owner_code=(ROOT/'drivables/MountSuspension.cpp').read_text();owner_code=owner_code[owner_code.index('namespace Drivables::MountSuspension'):]
assert 'CoreState' not in owner_code and 's_cur' not in owner_code
adapter='\n'.join(block(core,m) for m in markers)
post=old[old.index('Log("nodeRest: post-load restore'):old.index('\n\t\t\t\t\t}',old.index('Log("nodeRest: post-load restore'))]
post=mod.owned_bank_schema(post).replace('s_pendingStopRefID','id')
seed_call=core[core.index('\t\tMountSuspension::Seed('):core.index(';',core.index('\t\tMountSuspension::Seed('))+1]
load_call=core[core.index('\t\t\t\t\t\tMountSuspension::RestoreAfterLoad('):core.index(';',core.index('\t\t\t\t\t\tMountSuspension::RestoreAfterLoad('))+1].replace('s_pendingStopRefID','id')
invalidate=re.search(r'MountSuspension::InvalidateScene\([^;]+;',core).group()
fixture=r'''
#include <cassert>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <limits>
#include <string>
#include <vector>
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include "internal/base_defs.h"
static_assert(sizeof(UInt32)==4);
#else
#define __cdecl
#endif
#include "drivables/Config.h"
#include "dynamics/TyreDeformation.h"
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
struct NiMatrix33 {float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct NiTransform {NiMatrix33 rotate;NiVector3 translate;float scale=1;};
#pragma pack(push,4)
struct NiAVObject {
 unsigned char pad0[0x18]{};NiAVObject* m_parent=nullptr;unsigned char pad1[0x34-0x18-sizeof(void*)]{};
 NiTransform m_transformLocal,m_transformWorld;
 NiVector3& LocalTranslate(){return m_transformLocal.translate;}
 NiVector3& WorldTranslate(){return m_transformWorld.translate;}
 NiMatrix33& WorldRotate(){return m_transformWorld.rotate;}
};
struct NiNode:NiAVObject{struct{std::uint32_t allocator=0;NiAVObject** data=nullptr;}m_children;};
#pragma pack(pop)
static_assert(sizeof(NiAVObject)==0x9c);
static_assert(offsetof(NiAVObject,m_transformLocal)==0x34&&offsetof(NiAVObject,m_transformWorld)==0x68);
class PlayerCharacter;
struct TESObjectREFR {UInt32 refID=77;NiVector3 position;};
#include "drivables/MountSuspension.h"
#include "drivables/SuspensionSpringState.h"
#include "drivables/ChassisPresentation.h"
#include "drivables/WheelClearance.h"
#include "drivables/ContactSampling.h"
#include "drivables/WheelPose.h"
#include "drivables/RestingVehicle.h"
#include "dynamics/HavokBody.h"
using Drivables::Config;
struct Bank {Config cfg;Drivables::MountSuspension::State mountSuspension;Drivables::SuspensionSprings::State springs;Drivables::ChassisPresentation::State chassisPresentation;Drivables::WheelClearance::State wheelClearance;Drivables::ContactSampling::State contacts;float tyreDeflate[6]={};};
Bank oldBanks[3],newBanks[3];Bank* active=nullptr;
NiNode nodes[64];NiAVObject* children[1];
const char* names[]={"WheelFL","WheelFR","WheelRL","WheelRR","Base","##DrvLean"};
unsigned tick=0,mutation=0;bool rootValid=true,mountPose=false;float drops[64]={};bool authored[64]={};
Drivables::SuspensionContactFrame* currentFrame=nullptr;
std::vector<std::string> calls;
void Note(const char* format,...){char text[1024];va_list args;va_start(args,format);std::vsnprintf(text,sizeof text,format,args);va_end(args);calls.emplace_back(text);}
unsigned Index(NiAVObject* n){return unsigned(((char*)n-(char*)nodes)/sizeof(NiNode));}
void Log(const char* format,...){char text[1024];va_list args;va_start(args,format);std::vsnprintf(text,sizeof text,format,args);va_end(args);Note("log %s",text);}
namespace Drivables {
UInt8* GetVehicleNode(TESObjectREFR* v){Note("root %u",bool(v)&&rootValid);if(mutation==1&&currentFrame){currentFrame->contactPitch+=.01f;currentFrame->contactRoll-=.02f;}return v&&rootValid?(UInt8*)&nodes[63]:nullptr;}
UInt8* Lookup(UInt8* root,const char* name){Note("find %u %s",Index((NiAVObject*)root),name);for(unsigned i=0;i<6;++i)if(!std::strcmp(name,names[i]))return (tick+i)%13?(UInt8*)&nodes[i+(tick%11==0?8:0)]:nullptr;return (UInt8*)&nodes[unsigned(name[0])%32+16];}
const uintptr_t kAddr_GetObjectByName=(uintptr_t)&Lookup;
void UpdateSceneObject(UInt8* p){auto i=Index((NiAVObject*)p);Note("update %u %.9g",i,nodes[i].LocalTranslate().z);if(mutation==2)active->mountSuspension.restingHeaveRest+=.125f;}
NiVector3 WorldDeltaToLocal(NiAVObject* root,const NiVector3& d){Note("local %u %.9g",Index(root),d.z);auto&m=root->WorldRotate();float s=root->m_transformWorld.scale;return {(m.cr[0][0]*d.x+m.cr[1][0]*d.y+m.cr[2][0]*d.z)/s,(m.cr[0][1]*d.x+m.cr[1][1]*d.y+m.cr[2][1]*d.z)/s,(m.cr[0][2]*d.x+m.cr[1][2]*d.y+m.cr[2][2]*d.z)/s};}
namespace PuncturedTyre {bool WheelRest(NiAVObject*n,float& z){auto i=Index(n);Note("authored %u",i);z=float(i)*.5f;return authored[i];}float CurrentDrop(NiAVObject*n){auto i=Index(n);Note("drop %u %.9g",i,drops[i]);return drops[i];}}
namespace OneBody {void ResetBaseRest(TESObjectREFR*v){Note("base-reset %u",bool(v));if(mutation==3)active->cfg.rigDrop+=2;}}
namespace RestingVehicle {
bool ReadMountPose(TESObjectREFR*v,const Config&c,MountPose& pose){Note("mount-pose %u",mountPose);if(!mountPose)return false;pose.root=&nodes[63];pose.count=c.tandemRear?6:4;pose.leanX=.3f;pose.leanY=-.7f;pose.leanZ=4.2f;pose.lift=1.3f;for(unsigned w=0;w<pose.count;++w)pose.travel[w]=float(w)-2;return true;}
}
}
#define s_cur active
MACROS
namespace Legacy {
constexpr float kMountVisualDuration=Drivables::WheelPose::kMountVisualDuration;
using namespace Drivables;
LEGACY
void Load(UInt32 id,UInt8* root){POST}
void Invalidate(){s_cur->mountSuspension.nodeRestRoot=nullptr;}
void Seed(TESObjectREFR*v,SuspensionContactFrame&f){RestingVehicle::SeedMount(v,f.ground,f.contactPitch,f.contactRoll);}
}
OWNER
namespace Drivables {
ADAPTER
void FixtureSeed(TESObjectREFR*veh,SuspensionContactFrame&frame){const Config&c=s_cfg;SEED}
void FixtureLoad(UInt32 id,UInt8*root){LOAD}
void FixtureInvalidate(){INVALIDATE}
}
void Same(float a,float b){assert(a==b||(std::isnan(a)&&std::isnan(b)));}
void Compare(){for(unsigned bank=0;bank<3;++bank){auto&a=oldBanks[bank];auto&b=newBanks[bank];COMPARE}}
int main(){
 assert(newBanks[0].mountSuspension.hkRigDrop==-1&&newBanks[0].mountSuspension.nodeRestCount==0);
 assert(!newBanks[0].mountSuspension.restingSeedPending&&newBanks[0].springs.fWheelGnd[0]&&newBanks[0].springs.suspensionAuthorityBodyGain[3]==1);
 unsigned total=0,updates=0,captures=0,seeds=0;TESObjectREFR vehicle;
 for(tick=0;tick<6000;++tick){unsigned bank=tick%3;mutation=(tick/3)%5;rootValid=tick%17!=0;mountPose=tick%7==0;vehicle.position.z=100+tick%30;
  for(auto*banks:{oldBanks,newBanks}){auto&b=banks[bank];b.cfg=Config();b.cfg.tandemRear=tick%3==0;b.cfg.bicycle=tick%5==0;b.cfg.motorcycle=tick%9==0;b.cfg.nodeWheels=tick%11!=0;b.cfg.oneBody=tick%13!=0;b.cfg.suspensionContactAuthority=tick%4==0;b.cfg.suspensionRenderShadow=tick%6==0;b.cfg.wheelTravelDownF=b.cfg.wheelTravelDownR=8;b.cfg.hkTravelGain=tick%3==0?0:1;b.cfg.hkTravelFromWheelUp=tick%2;
   b.springs.fAnchorF=58;b.springs.fAnchorR=61;for(unsigned w=0;w<4;++w){b.contacts.fPhHit[w]=(tick+w)%13!=0;b.contacts.tandemPhHit[w]=(tick+w)%17!=0;b.contacts.tandemGndZ[w]=50+w;}for(unsigned w=0;w<6;++w)b.tyreDeflate[w]=float((tick+w)%4)*.2f;
  }
  for(unsigned i=0;i<64;++i){nodes[i]=NiNode();nodes[i].LocalTranslate().z=float(int(i)-12)*.25f;nodes[i].WorldTranslate().z=100+i;nodes[i].m_transformWorld.scale=.8f;drops[i]=float((i+tick)%5);authored[i]=(i+tick)%7==0;}
  children[0]=&nodes[6];nodes[5].m_children.data=nodes[13].m_children.data=children;
  NiNode saved[64];std::memcpy(saved,nodes,sizeof nodes);Drivables::SuspensionContactFrame input;input.contactPitch=.01f;input.contactRoll=-.03f;for(unsigned w=0;w<4;++w)input.ground[w]=57.f+w;
  auto run=[&](bool before){active=before?&oldBanks[bank]:&newBanks[bank];auto f=input;currentFrame=&f;calls.clear();auto root=(UInt8*)&nodes[63];
   if(tick%19==0){if(before)Legacy::Invalidate();else Drivables::FixtureInvalidate();}
   if(tick%5==0){if(before)Legacy::CaptureHkMountPresentation(&vehicle);else Drivables::CaptureHkMountPresentation(&vehicle);}
   if(tick%4==0){if(before)Legacy::BindNodeRest(root);else Drivables::BindNodeRest(root);}
   for(unsigned j=0;j<1+(tick%31);++j){unsigned i=16+j;static char extra[32][3];extra[j][0]=char('A'+j);extra[j][1]=0;float rest=before?Legacy::RestZ((UInt8*)&nodes[i],extra[j]):Drivables::RestZ((UInt8*)&nodes[i],extra[j]);Note("rest %.9g",rest);}
   if(before)Legacy::Seed(&vehicle,f);else Drivables::FixtureSeed(&vehicle,f);
   if(tick%3==0){if(before)Legacy::RestoreNodeRest(root);else Drivables::RestoreNodeRest(root);}
   if(tick%11==0){if(before)Legacy::Load(vehicle.refID,root);else Drivables::FixtureLoad(vehicle.refID,root);}
   float hover=before?Legacy::RestHover(&vehicle,active->cfg,f.ground):Drivables::RestHover(&vehicle,active->cfg,f.ground);Note("hover %.9g pitch %.9g roll %.9g",hover,f.contactPitch,f.contactRoll);
  };
  run(true);auto expected=calls;NiNode expectedNodes[64];std::memcpy(expectedNodes,nodes,sizeof nodes);std::memcpy(nodes,saved,sizeof nodes);run(false);
  if(calls!=expected){std::fprintf(stderr,"tick %u mutation %u\n",tick,mutation);for(auto&s:expected)std::fprintf(stderr,"old %s\n",s.c_str());for(auto&s:calls)std::fprintf(stderr,"new %s\n",s.c_str());std::abort();}
  for(unsigned i=0;i<64;++i)Same(nodes[i].LocalTranslate().z,expectedNodes[i].LocalTranslate().z);Compare();total+=(unsigned)calls.size();
  for(auto&s:calls){updates+=s.find("update ")==0;captures+=s.find("mount-pose ")==0;seeds+=s.find("spring history seeded")!=std::string::npos;}
  if(tick%101==0){oldBanks[(bank+1)%3]=oldBanks[bank];newBanks[(bank+1)%3]=newBanks[bank];Compare();}
  if(tick%139==0){oldBanks[bank]=Bank();newBanks[bank]=Bank();Compare();}
 }
 assert(updates>100&&captures>50&&seeds>20);
 std::printf("PASS mount suspension: 6000 episodes, %u ordered calls, %u updates, %u captures, %u seeds; cache rebuild, partial reset, load and bank copies\n",total,updates,captures,seeds);
}
'''
compare=''
for f in mod.MOUNT:
    if f=='nodeRest':
        compare+='for(unsigned i=0;i<a.mountSuspension.nodeRestCount;++i){auto&x=a.mountSuspension.nodeRest[i];auto&y=b.mountSuspension.nodeRest[i];assert(x.node==y.node&&bool(x.name)==bool(y.name));if(x.name)assert(!std::strcmp(x.name,y.name));Same(x.z,y.z);}\n'
    elif f in ('restingWheelTravel','restingWheelLength'):compare+=f'for(unsigned i=0;i<6;++i)Same(a.mountSuspension.{f}[i],b.mountSuspension.{f}[i]);\n'
    else:compare+=f'assert(a.mountSuspension.{f}==b.mountSuspension.{f});\n'
for owner,header in [('springs','SuspensionSpringState.h'),('chassisPresentation','ChassisPresentation.h'),('wheelClearance','WheelClearance.h')]:
    fields=block((ROOT/'drivables'/header).read_text(),'struct State\n\t{')
    for typ,f,count in re.findall(r'\b(float|bool|UInt32) (\w+)(?:\[(\d+)\])?',fields):
        if count: compare+=f'for(unsigned i=0;i<{count};++i)assert(a.{owner}.{f}[i]==b.{owner}.{f}[i]);\n'
        else: compare+=f'assert(a.{owner}.{f}==b.{owner}.{f});\n'
code=fixture
for key,value in [('MACROS',macros),('LEGACY',legacy),('POST',post),('OWNER',owner_code),('ADAPTER',adapter),('SEED',seed_call),('LOAD',load_call),('INVALIDATE',invalidate),('COMPARE',compare)]:code=code.replace(key,value)
native='--native' in sys.argv
work=ROOT/'build/core_to_5000/mount_suspension';work.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(prefix='replay-',dir=work if native else None) as tmp:
    cpp=Path(tmp)/'replay.cpp';cpp.write_text(code)
    if '--keep' in sys.argv:(work/'replay.cpp').write_text(code)
    for name,flags in [] if native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
        binary=Path(tmp)/name;subprocess.run([os.environ.get('CXX','g++'),'-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(binary)],check=True);subprocess.run([str(binary)],check=True)
    if native:
        def windows(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
        for name,flags in [('win32',['/O2']),('win32_rtc',['/Od','/RTC1'])]:
            binary=Path(tmp)/(name+'.exe');bat=Path(tmp)/(name+'.bat')
            command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+windows(ROOT),windows(cpp),'/Fe:'+windows(binary)])
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',windows(bat)],cwd=tmp,check=True);subprocess.run([str(binary)],check=True)
