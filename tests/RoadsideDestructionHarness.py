"""Exercise production eligibility and mutation boundaries with native query stubs."""
import configparser
import json
import re
import subprocess
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/RoadsideDestruction.cpp').read_text()
start = source.index('\tstruct PendingRoadsideDisable')
functions = source[start:source.index('\n\tvoid LoadDestructibles(', start)]
extras = (root / 'nvse/GameExtraData.h').read_text()
extras = extras[extras.index('enum\n{'):extras.index('\n};', extras.index('enum\n{')) + 3]
code = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <strings.h>
#include <limits>
#include <string>
#include <vector>
#include "drivables/RoadsideFx.h"
namespace RoadsideFx=Drivables::RoadsideFx;
using NiVector3=RoadsideFx::Point;
using UInt32=unsigned; using UInt8=unsigned char;
#define __thiscall
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
EXTRAS
constexpr unsigned kFormType_TESObjectREFR=0x3A, kFormType_TESObjectSTAT=0x20,
 kFormType_BGSStaticCollection=0x21,kFormType_TESObjectCONT=0x1B;
struct TESForm {
 unsigned typeID=kFormType_TESObjectSTAT,refID=0x15479;
 const char* editorID="SignStop01"; bool quest=false;
 const char* GetEditorID(){return editorID;}
} base;
struct TESObjectCONT:TESForm {struct {void* script=nullptr;} scriptForm;};
struct ExtraDataList {
 bool present[kXData_ExtraMax]={};
 bool HasType(unsigned type)const{return present[type];}
};
struct TESObjectREFR:TESForm {
 TESObjectREFR(){typeID=kFormType_TESObjectREFR;refID=0x123456;}
 TESForm* baseForm=&base; bool deleted=false,disabled=false,persistent=false;
 ExtraDataList extraDataList;
 RoadsideFx::Point position{1,2,3};
 bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;}
 bool IsPersistent(){return persistent;} bool BaseIsQuestItem(){return baseForm->quest;}
};
#include "drivables/RoadsideSafety.h"
namespace RoadsideSafety=Drivables::RoadsideSafety;
struct NiAVObject {};
struct hkpWorldObject {enum{ kFilterFlag_NoCollision=0x40 };};
struct hkpRigidBody { unsigned filterFlags=0; } body,otherBody;
static unsigned filters=0,clouds=0,disables=0,bursts=0,sounds=0;
static bool fxReady=true,audioEnabled=true,hasBody=true,bodyReplaced=false,disableReset=false;
static unsigned stage=0,mode=0;
namespace RoadsideSigns {
 bool supported=false,committed=false,preparing=false;unsigned attempts=0;
 bool Supports(unsigned){return supported;}
 bool Strike(TESObjectREFR*,const RoadsideFx::Impact&,bool* accepted){++attempts;*accepted=committed||preparing;return committed;}
}
namespace RoadsideMailbox {
 bool committed=false;unsigned attempts=0;
 bool Damage(TESObjectREFR*,const RoadsideFx::Impact&){++attempts;return committed;}
}
namespace VehicleImpact {
 constexpr unsigned kClass_Vegetation=1;
 bool Enabled(){return audioEnabled;}
}
NiVector3 lastSound{};
void PlayRandomFromFolder(const char*,float,const NiVector3*);
struct bhkWorldObject { void UpdateCollisionFilter(){++filters;} } wrapper;
struct DestructibleSpec {float breakEnergyKJ=.3f,impactWorkKJ=.05f;unsigned soundClass=0;} spec;
struct PropImpactResult {const DestructibleSpec* spec=nullptr;bool broke=false;bool accepted=false;float workKJ=0;bool plant=false;};
TESObjectREFR* live=nullptr; bool listed=true;
PropImpactResult DestroyRoadsideProp(TESObjectREFR*,float,const RoadsideFx::Impact* = nullptr);
void ResetRoadsideDisables();
static void ProcessDeferredDisables(float);
TESForm* LookupForm(unsigned id){return live && live->refID==id ? live : nullptr;}
const DestructibleSpec* FindDestructible(const char*){return listed?&spec:nullptr;}
std::vector<std::string> logs;
void Log(const char* fmt,...){
 char line[1024];va_list args;va_start(args,fmt);vsnprintf(line,sizeof(line),fmt,args);va_end(args);
 logs.emplace_back(line);
}
UInt8* HkResolveBody(TESObjectREFR* r,UInt8** w,NiAVObject**){
 assert(r==live);*w=(UInt8*)&wrapper;
 return hasBody?(UInt8*)(bodyReplaced?&otherBody:&body):nullptr;
}
void Disable(TESObjectREFR* r){
 assert(r==live);assert(!RoadsideSafety::Rejection(r));
 assert(!DestroyRoadsideProp(r,100).broke);
 ProcessDeferredDisables(1);
 ++disables;r->disabled=true;
 if(disableReset)ResetRoadsideDisables();
}
auto kAddr_RefrDisable=(std::uintptr_t)&Disable;
void Callback(TESObjectREFR* r,unsigned currentStage){
 assert(r==live && filters==0);
 assert(!DestroyRoadsideProp(r,100).broke);
 ProcessDeferredDisables(1);
 if(stage!=currentStage)return;
 if(mode==1){delete live;live=nullptr;}
 if(mode==2){static TESForm other;other=base;other.refID=99;live->baseForm=&other;}
 if(mode==3)live->extraDataList.present[kXData_ExtraScript]=true;
 if(mode==4)live->persistent=true;
 if(mode==5)live->extraDataList.present[kXData_ExtraOwnership]=true;
 if(mode==6)live->extraDataList.present[kXData_ExtraEnableStateChildren]=true;
 if(mode==7){ResetRoadsideDisables();delete live;live=new TESObjectREFR;}
 if(mode==8)live->disabled=true;
 if(mode==9)base.quest=true;
}
void PlayRandomFromFolder(const char* folder,float gain,const NiVector3* at){
 assert(!strcmp(folder,"Data\\Sound\\fx\\fx\\melee\\sledge\\wood\\"));
 assert(gain==.85f && bursts==0 && disables==0);++sounds;lastSound=*at;
 Callback(live,1);
}
void SpawnDestructionCloud(TESObjectREFR* r){++clouds;Callback(r,3);}
namespace Drivables::RoadsideFx {
 bool lastWood=false;
 bool Spawn(TESObjectREFR* r,const Impact&,bool wood){lastWood=wood;++bursts;Callback(r,2);return fxReady;}
}
FUNCTIONS
int main(){
 auto fresh=[](){
  s_deferDisableCount=0;delete live;live=new TESObjectREFR;base=TESForm();
  filters=clouds=disables=bursts=sounds=0;body.filterFlags=otherBody.filterFlags=0;
  mode=stage=0;spec=DestructibleSpec();fxReady=audioEnabled=hasBody=listed=true;
  bodyReplaced=disableReset=false;s_propVetoLogTimer=0;logs.clear();
  RoadsideSigns::supported=RoadsideSigns::committed=RoadsideSigns::preparing=false;RoadsideSigns::attempts=0;
  RoadsideMailbox::committed=false;RoadsideMailbox::attempts=0;
  assert(!s_propDispatching);
 };
 auto untouched=[](){
  auto result=DestroyRoadsideProp(live,100);
  assert(!result.broke && !result.workKJ && !filters && !clouds && !bursts && !sounds && !disables);
  assert(!s_deferDisableCount && !body.filterFlags && !live->disabled);
 };
 fresh();assert(!DestroyRoadsideProp(live,.29f).broke && !filters && !clouds);
 assert(!DestroyRoadsideProp(live,std::numeric_limits<float>::quiet_NaN()).broke);
 assert(!DestroyRoadsideProp(live,std::numeric_limits<float>::infinity()).broke);
 assert(!DestroyRoadsideProp(live,-1).broke);
 live->disabled=true;assert(!DestroyRoadsideProp(live,100).broke);live->disabled=false;
 listed=false;untouched();listed=true;

 //no non-stat type can opt in by borrowing an approved name/id, even an empty container.
 for(unsigned type=0;type<0x79;++type){
  if(type==kFormType_TESObjectSTAT)continue;
  fresh();base.typeID=type;untouched();
 }
 for(unsigned type: {kXData_ExtraScript,kXData_ExtraContainerChanges,kXData_ExtraOwnership,
   kXData_ExtraLock,kXData_ExtraMerchantContainer,kXData_ExtraEnableStateParent,
   kXData_ExtraEnableStateChildren,kXData_ExtraLinkedRef,kXData_ExtraLinkedRefChildren,
   kXData_ExtraActivateRef,kXData_ExtraActivateRefChildren,kXData_ExtraOpenCloseActivateRef,
   kXData_ExtraAction,kXData_ExtraUsedMarkers,kXData_ExtraReservedMarkers,kXData_ExtraPackage,
   kXData_ExtraPackageStartLocation,kXData_ExtraRunOncePacks,kXData_ExtraPackageData,
   kXData_ExtraPatrolRefData,kXData_ExtraPatrolRefInUseData,kXData_ExtraTeleport,
   kXData_ExtraMapMarker,kXData_ExtraXTarget,kXData_ExtraNavMeshPortal,kXData_ExtraModelSwap,
   kXData_ExtraDroppedItemList,kXData_ExtraAshPileRef}){
  fresh();live->extraDataList.present[type]=true;untouched();
 }
 fresh();live->persistent=true;untouched();
 fresh();base.quest=true;untouched();
 fresh();base.refID=0x01015479;untouched();
 fresh();base.refID=0xFF015479;untouched();
 fresh();base.editorID="YuccaANV";untouched();
 fresh();base.refID=0x78578;base.editorID="DoorBarricade";untouched();
 for(const auto& profile:RoadsideSafety::profiles){
  fresh();base.refID=profile.baseID;base.editorID=profile.editorID;
  assert(!RoadsideSafety::Rejection(live));
 }
 fresh();live->extraDataList.present[kXData_ExtraHavok]=true;
 live->extraDataList.present[kXData_ExtraScale]=true;
 assert(!RoadsideSafety::Rejection(live));

 fresh();TESObjectCONT mailbox;mailbox.refID=RoadsideSafety::kMailboxBase;
 mailbox.typeID=kFormType_TESObjectCONT;mailbox.editorID="MailboxDestroyed";live->baseForm=&mailbox;
 live->extraDataList.present[kXData_ExtraContainerChanges]=true;
 assert(RoadsideSafety::Rejection(live) && !RoadsideSafety::Rejection(live,true));
 assert(!DestroyRoadsideProp(live,10).accepted && RoadsideMailbox::attempts==1);
 RoadsideMailbox::committed=true;
 assert(DestroyRoadsideProp(live,10).accepted && RoadsideMailbox::attempts==2);
 assert(!disables && !filters && !clouds && !bursts && !s_deferDisableCount && !live->disabled);
 mailbox.scriptForm.script=&mailbox;untouched();mailbox.scriptForm.script=nullptr;
 live->extraDataList.present[kXData_ExtraLock]=true;untouched();

 fresh();auto result=DestroyRoadsideProp(live,.3f);
 assert(result.broke && result.accepted && result.workKJ==.05f && filters==1 && clouds==1 && !disables);
 assert(s_deferDisableCount==1 && s_deferDisable[0].time==.15f);
 assert(!DestroyRoadsideProp(live,100).broke && clouds==1);
 ProcessDeferredDisables(.05f);assert(!disables && s_deferDisableCount==1);
 ProcessDeferredDisables(.11f);assert(disables==1 && !s_deferDisableCount);
 fresh();RoadsideSigns::supported=true;result=DestroyRoadsideProp(live,1);
 assert(RoadsideSigns::attempts==1 && !result.broke && !result.accepted && !result.workKJ);
 assert(!filters && !clouds && !bursts && !disables && !s_deferDisableCount);
 RoadsideSigns::preparing=true;result=DestroyRoadsideProp(live,1);
 assert(!result.broke && result.accepted && result.workKJ==.05f && !clouds && !disables && !s_deferDisableCount);
 RoadsideSigns::preparing=false;RoadsideSigns::committed=true;result=DestroyRoadsideProp(live,1);
 assert(result.broke && result.accepted && result.workKJ==.05f && !clouds && !disables && !s_deferDisableCount);
 fresh();RoadsideSigns::supported=true;live->persistent=true;untouched();assert(!RoadsideSigns::attempts);
 fresh();s_deferDisableCount=8;for(auto& pending:s_deferDisable)pending.refID=999;
 assert(DestroyRoadsideProp(live,1).broke && disables==1 && !filters);
 fresh();spec.soundClass=1;
 RoadsideFx::Impact contact{{10,20,30},{1,0,0},8};
 result=DestroyRoadsideProp(live,1,&contact);
 assert(result.broke && result.plant && bursts==1 && sounds==1 && !clouds && disables==1);
 assert(!s_deferDisableCount && !filters && lastSound.x==10 && lastSound.z==30);
 assert(!DestroyRoadsideProp(live,1,&contact).broke && bursts==1 && sounds==1);
 fresh();spec.soundClass=1;audioEnabled=false;
 assert(DestroyRoadsideProp(live,1).broke && bursts==1 && !sounds && disables==1);
 fresh();base.refID=0x8D47C;base.editorID="TreeJoshANV";
 assert(DestroyRoadsideProp(live,1).plant && bursts==1 && disables==1);
 fresh();spec.soundClass=1;fxReady=false;
 assert(DestroyRoadsideProp(live,1).broke && bursts==1 && clouds==1 && !disables);
 assert(s_deferDisableCount==1 && s_deferDisable[0].time==.15f);
 fresh();base.refID=0x00028FA2;base.editorID="MovieSpeakers01";spec.breakEnergyKJ=1;spec.impactWorkKJ=.25f;
 assert(!DestroyRoadsideProp(live,.99f).accepted);result=DestroyRoadsideProp(live,1);assert(result.broke&&result.accepted&&result.workKJ==.25f&&!result.plant&&s_deferDisableCount==1);ProcessDeferredDisables(.16f);assert(disables==1);
 fresh();base.refID=RoadsideSafety::kCrateBase;base.editorID="CrateGenericNV";
 result=DestroyRoadsideProp(live,1,&contact);
 assert(result.broke && !result.plant && RoadsideFx::lastWood && bursts==1 && sounds==1 && disables==1);
 assert(!clouds && !filters && !s_deferDisableCount);
 fresh();base.refID=RoadsideSafety::kCrateBase;base.editorID="CrateGenericNV";fxReady=false;
 assert(!DestroyRoadsideProp(live,1,&contact).broke && bursts==1 && !disables && !clouds && !filters);
 assert(!live->disabled && !s_deferDisableCount);
 for(unsigned where=1;where<=2;++where)for(unsigned change=1;change<=9;++change){
  fresh();base.refID=RoadsideSafety::kCrateBase;base.editorID="CrateGenericNV";stage=where;mode=change;
  assert(!DestroyRoadsideProp(live,1,&contact).broke && !disables && !s_deferDisableCount);
 }
 for(unsigned where=1;where<=3;++where)for(unsigned change=1;change<=9;++change){
  fresh();spec.soundClass=1;fxReady=where!=3;stage=where;mode=change;
  result=DestroyRoadsideProp(live,1);
  assert(!result.broke && !result.workKJ && !filters && !disables && !s_deferDisableCount);
  if(where==1)assert(!bursts && !clouds);
  if(where==2)assert(!clouds);
 }
 fresh();DestroyRoadsideProp(live,1);
 live->extraDataList.present[kXData_ExtraEnableStateChildren]=true;body.filterFlags|=0x80;
 ProcessDeferredDisables(1);
 assert(!disables && !s_deferDisableCount && filters==2 && body.filterFlags==0x80);
 assert(logs.back().find("stage deferred")!=std::string::npos);
 fresh();body.filterFlags=0x40;DestroyRoadsideProp(live,1);
 live->extraDataList.present[kXData_ExtraOwnership]=true;ProcessDeferredDisables(1);
 assert(!disables && !filters && body.filterFlags==0x40);
 fresh();DestroyRoadsideProp(live,1);bodyReplaced=true;otherBody.filterFlags=0x40;
 live->persistent=true;ProcessDeferredDisables(1);
 assert(!disables && filters==1 && otherBody.filterFlags==0x40);
 fresh();hasBody=false;assert(DestroyRoadsideProp(live,1).broke);
 ProcessDeferredDisables(1);assert(disables==1 && !filters);
 fresh();DestroyRoadsideProp(live,1);base.refID=99;
 ProcessDeferredDisables(1);assert(!disables && !s_deferDisableCount);
 fresh();DestroyRoadsideProp(live,1);delete live;live=nullptr;
 ProcessDeferredDisables(1);assert(!disables && !s_deferDisableCount);
 fresh();DestroyRoadsideProp(live,1);ResetRoadsideDisables();
 assert(!s_deferDisableCount && filters==2 && !body.filterFlags);
 delete live;live=new TESObjectREFR;ProcessDeferredDisables(1);assert(!disables);
 fresh();DestroyRoadsideProp(live,1);disableReset=true;ProcessDeferredDisables(1);
 assert(disables==1 && !s_deferDisableCount && !s_propDispatching);
 fresh();live->persistent=true;
 for(int i=0;i<100;++i)DestroyRoadsideProp(live,1);
 assert(logs.size()==1);ProcessDeferredDisables(.51f);DestroyRoadsideProp(live,1);assert(logs.size()==2);
 delete live;
 puts("roadside safety PASS: non-stat veto, 28 extra-data vetoes, persistence/quest, exact base identities, no pre-veto writes");
 puts("roadside lifetime PASS: 27 callback mutations, deferred recheck, collision rollback ownership, recycled world ids, reentry, bounded logs");
}
'''.replace('EXTRAS', extras).replace('FUNCTIONS', functions)

audit = json.loads((root / 'docs/ROADSIDE_PROP_AUDIT.json').read_text())
by_edid = {c['edid']: c for c in audit['candidates']}
by_edid.update({c['edid']:c for c in json.loads((root/'docs/ROADSIDE_INTERACTIVE_PROPS.json').read_text())['candidates']})
by_edid.update({c['edid']:c for c in json.loads((root/'docs/ROADSIDE_POLE_AUDIT.json').read_text())['candidates']})
speakers = json.loads((root/'docs/MOVIE_SPEAKERS_AUDIT.json').read_text())
by_edid.update({c['edid']:c for c in speakers['candidates']})
ini = configparser.ConfigParser(interpolation=None, strict=False)
ini.optionxform = str
ini.read(root / 'config/NewVegasDrivables.ini')
profiles = re.findall(r'\{0x([0-9A-F]+), "([^"]+)"\}', (root / 'drivables/RoadsideSafety.h').read_text())
assert len(profiles) == 88
assert set(ini['Destructibles']) == {edid for _, edid in profiles}|{'MailboxDestroyed'}
assert [int(id, 16) for id, _ in profiles] == sorted(int(id, 16) for id, _ in profiles)
for id, edid in profiles:
    candidate = by_edid[edid]
    assert candidate['type'] == 'STAT' and candidate['id'] == id and not candidate['script']
for edid in ('BananaYuccaPickable', 'BananaYuccaPickableWestside', 'SCOLWoodSignStop01',
             'SCOLWoodSignStop02', 'NVWoodBarrel', 'DoorBarricade', 'JerseyBarricade01', 'UtilityPoleWSmall01NV', 'UtilityPoleWSmall02NV'):
    assert edid not in ini['Destructibles']
assert by_edid['BananaYuccaPickable']['type'] == 'ACTI'
assert by_edid['BananaYuccaPickable']['script']
assert by_edid['SCOLWoodSignStop01']['type'] == 'SCOL'
core = (root / 'Drivables.cpp').read_text()
assert 'ResetRoadsideDisables();' in core[core.index('\tvoid OnWorldReset('):]
assert by_edid['MailboxDestroyed']['type']=='CONT' and by_edid['MailboxDestroyed']['inventory_entries']==3
assert by_edid['CrateGenericNV']['type']=='STAT' and by_edid['CrateGenericNV']['inventory_entries']==0
assert len(by_edid['CrateGenericNV']['placements'])==319
assert ini['Destructibles']['UtilityPoleWSingle01NV']==ini['Destructibles']['UtilityPoleWSingle01']
assert ini['Destructibles']['UtilityPoleWSingle02NV']==ini['Destructibles']['UtilityPoleWSingle02']
for edid in ('RoadBlock01','dlc04boardwalkbarricade01','dlc04boardwalkbarricade02','dlc04boardwalkbarricade03'):
    assert ini['Destructibles'][edid]=='1.0,0.25,'+('wood' if edid=='RoadBlock01' else 'thin_metal')
assert ini['Destructibles']['MovieSpeakers01']=='1.0,0.25,thin_metal'
assert speakers['mesh']['bodies'][0]['shape']=='bhkConvexVerticesShape'
for source in speakers['sources']:
    assert source['placements'] and not source['base_script_reference']
    for ref in source['placements']:
        assert not ref['fields'] and not ref['incoming_link'] and not ref['script_reference']
        assert not int(ref['flags'],16) & 0xC20
print('roadside audit fixture PASS: 88 exact static identities; movie speakers; small barriers; native/NV single poles; crate smash; protected objects excluded', flush=True)
with tempfile.TemporaryDirectory(prefix='roadside-destruction-') as temp:
    cpp = Path(temp) / 'test.cpp'
    exe = Path(temp) / 'test'
    cpp.write_text(code)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie']):
        subprocess.run(['g++', '-std=c++17', '-I', str(root), *flags, str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
