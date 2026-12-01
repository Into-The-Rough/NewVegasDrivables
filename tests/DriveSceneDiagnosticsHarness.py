#!/usr/bin/env python3
"""Replay complete scene owner and actual diagnostic coordinator against frozen production."""
from pathlib import Path
import argparse,importlib.util,os,re,subprocess,tempfile
from SuspensionFixtureSchema import owned_bank_schema
ROOT=Path(__file__).resolve().parents[1]
BASE='9fd30dedd763c8684c789d0a425f30888fa287d2'
parser=argparse.ArgumentParser();parser.add_argument('--native',action='store_true');args=parser.parse_args()
old=subprocess.check_output(['git','show',BASE+':Drivables.cpp'],cwd=ROOT,text=True)
core=(ROOT/'Drivables.cpp').read_text()
if 'DriveSceneDiagnostics::TraceDeck(' not in core:
 spec=importlib.util.spec_from_file_location('scene_integration',ROOT/'build/core_to_5000/integrate_drive_scene.py');mod=importlib.util.module_from_spec(spec);spec.loader.exec_module(mod);_,changed=mod.prepare();core=changed['Drivables.cpp']
def slice(text):
 start=text.index('\t\t//landing burst trace') if 'DriveSceneDiagnostics::TraceDeck(' not in text else text.index('\t\tif (c.deckPropulsion && HkActive())\n\t\t\tDriveSceneDiagnostics::TraceDeck(')
 return text[start:text.index('\t\t//the actor landing capture',start)]
legacy=owned_bank_schema(slice(old))
legacy=re.sub(r'\(NiAVObject\*\)\(\(UInt8\*\(__cdecl\*\)\(UInt8\*,\s*const char\*\)\)kAddr_GetObjectByName\)\(vroot, nm\)',r'CdeclCall<NiAVObject*>(kAddr_GetObjectByName,vroot,nm)',legacy)
owner=(ROOT/'drivables/DriveSceneDiagnostics.cpp').read_text();assert 'CoreState' not in owner and 's_cur' not in owner
owner='\n'.join(line for line in owner.splitlines() if not line.startswith('#include'))
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include "internal/base_defs.h"
#endif
struct NiVector3{float x=0,y=0,z=0;};
struct NiMatrix33{float cr[3][3]={{1,0,0},{0,1,0},{0,0,1}};};
struct NiTransform{NiMatrix33 rotate;NiVector3 translate;float scale=1;};
#pragma pack(push,1)
struct NiAVObject{unsigned char prefix[0x68]={};NiTransform m_transformWorld;};
struct NiNode:NiAVObject{struct{std::uint32_t vtable=0;NiAVObject** data=nullptr;}m_children;};
#pragma pack(pop)
static_assert(sizeof(NiAVObject)==0x9C);static_assert(offsetof(NiNode,m_children)+offsetof(decltype(NiNode::m_children),data)==0xA0);
struct TESObjectREFR{NiVector3 position;};
#include "drivables/Config.h"
#include "drivables/SuspensionSpringState.h"
#include "drivables/LandingRuntime.h"
#include "drivables/ChassisPresentation.h"
#include "drivables/MountSuspension.h"
#include "drivables/DriveSceneDiagnostics.h"
namespace Drivables {
struct Bank{Config cfg;SuspensionSprings::State springs;LandingRuntime::State landing;ChassisPresentation::State chassisPresentation;MountSuspension::State mountSuspension;bool airborne=false;float vertical=0,groundLift=0;NiNode* root=nullptr;};
Bank banks[3];Bank* s_cur=&banks[0];NiNode root,lean,nodes[6],pivot[2];NiAVObject* children[1]={};NiNode* s_bicycleRiderVisualPivot=nullptr;
TESObjectREFR vehicle;float s_mountSettle=0,s_dbgSuspImpZ=0,s_dbgSuspTx=0,s_dbgSuspTy=0;unsigned tick=0,activeCalls=0,nameCalls=0,side=0;bool nativeActive=true;unsigned mask=0;std::vector<std::string> records;
#define s_airborne (s_cur->airborne)
#define s_hkRoot (s_cur->root)
#define s_fVertVel (s_cur->vertical)
#define s_landCaptureTime (s_cur->landing.landCaptureTime)
#define s_landCaptureHk (s_cur->landing.landCaptureHk)
#define s_hkPresZ (s_cur->chassisPresentation.hkPresZ)
#define s_visualGroundLift (s_cur->groundLift)
constexpr unsigned kAddr_GetObjectByName=0x4AAE30;
void Note(const char* text){records.emplace_back(text);}
void Mutate(unsigned phase){if(!(mask&(1u<<phase)))return;if(phase==2)s_cur=&banks[(tick+1)%3];vehicle.position.z+=.7f;s_fVertVel+=.4f;s_mountSettle+=.01f;s_dbgSuspImpZ+=1.f;s_dbgSuspTx+=2.f;s_dbgSuspTy+=3.f;s_visualGroundLift+=.9f;s_cur->mountSuspension.hkRigDrop+=.3f;s_cur->chassisPresentation.hkPresZ+=.2f;for(unsigned w=0;w<4;++w){s_cur->springs.fGndZ[w]-=.8f;s_cur->springs.fWheelSupport[w]+=.02f;}root.m_transformWorld.rotate.cr[2][2]-=.01f;s_bicycleRiderVisualPivot=&pivot[(phase+tick)%2];}
bool HkActive(){Note("active");++activeCalls;Mutate(0);return nativeActive;}
UInt8* GetVehicleNode(TESObjectREFR* veh){assert(veh==&vehicle);Note("root");Mutate(1);return tick%11==0?nullptr:(UInt8*)&root;}
UInt8* SpliceNode(UInt8* r,const char* bone,const char* own){assert(r==(UInt8*)&root&&!strcmp(bone,"Bip01")&&!strcmp(own,"##DrvLean"));Note("splice");Mutate(2);return tick%13==0?nullptr:(UInt8*)&lean;}
NiAVObject* Find(unsigned address,UInt8* r,const char* name){assert(address==0x4AAE30&&r==(UInt8*)&root);Note(name);Mutate(3);unsigned i=nameCalls++;assert(i<6);nodes[i].m_transformWorld.translate.z+=float(i)*.2f;return (tick+i)%7==0?nullptr:&nodes[i];}
}
template<class T>T CdeclCall(unsigned address,UInt8* root,const char* name){return (T)Drivables::Find(address,root,name);}
void Log(const char* fmt,...){using namespace Drivables;char out[1024];va_list ap;va_start(ap,fmt);vsnprintf(out,sizeof(out),fmt,ap);va_end(ap);records.emplace_back(out);if(strstr(fmt,"vehtree: riderpivot"))Mutate(5);else if(strstr(fmt,"vehtree:"))Mutate(4);else if(strstr(fmt,"deckland:"))Mutate(6);}
namespace Drivables::Legacy {float s_deckLandTrace=0;void Update(TESObjectREFR* veh,float dt){const Config& c=s_cur->cfg;LEGACY}}
OWNER
namespace Drivables::Actual {void Update(TESObjectREFR* veh,float dt){const Config& c=s_cur->cfg;ADAPTER}}
int main(){using namespace Drivables;unsigned total=0,rootCalls=0,splices=0,branches=0,mounts=0,decks=0,switches=0;float dts[]={1.f/30,1.f/60,1.f/144,0,-.01f};
 for(tick=0;tick<10000;++tick){std::vector<std::string> expected;Bank result[3];unsigned selected=0;float stats[4]={};
  for(side=0;side<2;++side){for(unsigned b=0;b<3;++b){banks[b]=Bank{};banks[b].cfg.deckPropulsion=(tick/53)%2==0;banks[b].cfg.bicycle=tick%17!=0;banks[b].cfg.standingRider=tick%19==0;banks[b].airborne=tick%79<4;banks[b].root=tick%5==0?nullptr:&root;banks[b].vertical=-float(tick%15);banks[b].landing.landCaptureTime=tick%79<10?.3f:0;banks[b].landing.landCaptureHk=-.5f;banks[b].chassisPresentation.hkPresZ=float(b)*.7f;banks[b].mountSuspension.hkRigDrop=float(b)-.4f;for(unsigned w=0;w<4;++w){banks[b].springs.fGndZ[w]=100.f+float(tick%13)-float(w);banks[b].springs.fWheelSupport[w]=.2f*w;}}
   s_cur=&banks[tick%3];vehicle.position={float(tick%21),float(tick%23),120.f+float(tick%9)};s_mountSettle=tick%97==0?0:1.5f-float(tick%43)*.03f;nativeActive=tick%23!=0;root=NiNode{};root.m_transformWorld.translate.z=123.f;lean=NiNode{};children[0]=tick%7==0?nullptr:&nodes[0];lean.m_children.data=tick%5==0?nullptr:children;for(unsigned i=0;i<6;++i){nodes[i]=NiNode{};nodes[i].m_transformWorld.translate.z=130.f+i;}for(unsigned p=0;p<2;++p){pivot[p]=NiNode{};pivot[p].m_transformWorld.translate.z=300.f+10*p;}s_bicycleRiderVisualPivot=tick%29==0?nullptr:&pivot[0];s_dbgSuspImpZ=1;s_dbgSuspTx=2;s_dbgSuspTy=3;mask=tick%128;activeCalls=nameCalls=0;records.clear();
   if(side==0)Legacy::Update(&vehicle,dts[(tick/503)%5]);else Actual::Update(&vehicle,dts[(tick/503)%5]);
   if(side==0){expected=records;for(unsigned b=0;b<3;++b)result[b]=banks[b];selected=unsigned(s_cur-banks);stats[0]=s_mountSettle;stats[1]=s_dbgSuspImpZ;stats[2]=s_dbgSuspTx;stats[3]=s_dbgSuspTy;}else{assert(expected==records);assert(selected==unsigned(s_cur-banks));for(unsigned b=0;b<3;++b){assert(result[b].vertical==banks[b].vertical&&result[b].groundLift==banks[b].groundLift&&result[b].mountSuspension.hkRigDrop==banks[b].mountSuspension.hkRigDrop);for(unsigned w=0;w<4;++w)assert(result[b].springs.fGndZ[w]==banks[b].springs.fGndZ[w]&&result[b].springs.fWheelSupport[w]==banks[b].springs.fWheelSupport[w]);}assert(stats[0]==s_mountSettle&&stats[1]==s_dbgSuspImpZ&&stats[2]==s_dbgSuspTx&&stats[3]==s_dbgSuspTy);}
   for(const auto& line:records){++total;if(line=="root")++rootCalls;if(line=="splice"){++splices;if(mask&4)++switches;}if(line.rfind("vehtree:",0)==0)++branches;if(line.rfind("mounttrace:",0)==0)++mounts;if(line.rfind("deckland:",0)==0)++decks;}
  }
  assert(Legacy::s_deckLandTrace==DriveSceneDiagnostics::s_deckTrace);
 }
 assert(rootCalls>1000&&splices>1000&&branches>100&&mounts>1000&&decks>100&&switches>100);
 printf("PASS drive scene: 10000 frames, %u ordered records, %u roots, %u splices, %u branches, %u mount/%u deck traces, %u bank-switch probes; native-before-record/live pivot/shared histories\n",total,rootCalls,splices,branches,mounts,decks,switches);
}
'''
for key,value in [('LEGACY',legacy),('OWNER',owner),('ADAPTER',slice(core))]:fixture=fixture.replace(key,value)
work=ROOT/'build/core_to_5000/drive_scene';work.mkdir(parents=True,exist_ok=True);(work/'replay.cpp').write_text(fixture)
with tempfile.TemporaryDirectory(prefix='replay-',dir=work if args.native else None) as tmp:
 cpp=Path(tmp)/'replay.cpp';cpp.write_text(fixture)
 for name,flags in [] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]:
  exe=Path(tmp)/name;subprocess.run([os.environ.get('CXX','g++'),'-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 if args.native:
  def windows(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
  for name,flags in [('win32',['/O2']),('win32_rtc',['/Od','/RTC1'])]:
   exe=Path(tmp)/(name+'.exe');bat=Path(tmp)/(name+'.bat');command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+windows(ROOT),windows(cpp),'/Fe:'+windows(exe)])
   bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',windows(bat)],cwd=tmp,check=True);subprocess.run([str(exe)],check=True)
