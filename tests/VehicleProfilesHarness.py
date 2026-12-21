"""Exercise the current profile owner with engine and external service boundaries stubbed."""
from pathlib import Path
import argparse
import subprocess

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--native', action='store_true')
args = parser.parse_args()
WORK = ROOT / 'build/vehicle_profiles_contract' / ('native' if args.native else 'host')
WORK.mkdir(parents=True, exist_ok=True)

fixture = r'''
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <new>
#include <sstream>
#include <string>
#include <vector>
#include "drivables/VehicleProfiles.h"
#include "drivables/MountAbility.h"
#include "drivables/VehicleProfilesAccess.h"
#include "drivables/VehicleAddonRegistry.h"
#include "drivables/VehicleAddonPolicy.h"
#include "drivables/VehicleAddonDefaults.h"
#include "drivables/ConfigDocument.h"
#include "drivables/ConfigMenu.h"
#include "drivables/VehicleSettingsIdentity.h"
#include "drivables/ProfileConfig.h"
#ifndef _WIN32
#define __cdecl
#define _strnicmp strncasecmp
template<size_t N> void strcpy_s(char(&out)[N],const char* text){assert(strlen(text)<N);strcpy(out,text);}
void strcpy_s(char* out,size_t capacity,const char* text){assert(strlen(text)<capacity);strcpy(out,text);}
template<size_t N> void strcat_s(char(&out)[N],const char* text){assert(strlen(out)+strlen(text)<N);strcat(out,text);}
#endif
void Log(const char*,...) {}
class TESForm {
public:
 UInt32 refID=0;UInt8 typeID=0;bool actor=false;const char* name="";
 bool IsActor()const{return actor;}
 bool GetIsReference()const{return actor;}
 const char* GetName()const{return name;}
 const char* GetEditorID()const{return name;}
 bool IsBoundObject()const{return true;}
};
class TESObjectREFR:public TESForm {public:TESForm* baseForm=nullptr;};
const char* FormFullName(TESForm* form){return form ? form->GetName() : "";}
static std::map<UInt32,TESForm> forms;
TESForm* LookupForm(UInt32 id){auto found=forms.find(id);return found==forms.end()?nullptr:&found->second;}
enum {kFormType_TESObjectCONT=1,kFormType_TESIdleForm,kFormType_TESObjectWEAP,kFormType_TESKey,kFormType_BGSMovableStatic,kFormType_TESObjectSTAT};
#include "tests/PluginFilesFixture.h"
namespace VehicleAudio {
 bool ParseProfileFile(const char*,ParseResult&){return true;}
 void SetLogger(void(*)(const char*)){}
 void LoadRegistry(const char*){}
}
namespace VehicleImpact {void SetLogger(void(*)(const char*)){}void LoadImpactConfig(const char*){}}
namespace Drivables {
std::string input;
static unsigned debugSetting=~0u,traceSetting=~0u,freeCustomSetting=~0u;
static const char* kitPriceSetting=nullptr;
namespace CameraLookDiagnostics {bool traced=false;unsigned calls=0;void SetEnabled(bool enabled){traced=enabled;++calls;}}
unsigned GetPrivateProfileIntA(const char* section,const char* key,unsigned fallback,const char* path){
 if(!strcmp(section,"DEFAULT")){
  assert(!strcmp(key,"bFreeCustomisation"));
  assert(std::string(path)=="D:\\Game\\Data\\config\\NewVegasDrivablesKits.ini");
  return freeCustomSetting==~0u ? fallback : freeCustomSetting;
 }
 assert(!strcmp(section,"Debug")&&(!strcmp(key,"bSpawnDebug")||!strcmp(key,"bCameraLookTrace")));
 assert(std::string(path)=="D:\\Game\\Data\\config\\NewVegasDrivables_debug.ini");
 if(!strcmp(key,"bCameraLookTrace")){assert(fallback==0);return traceSetting==~0u ? fallback : traceSetting;}
 return debugSetting==~0u ? fallback : debugSetting;
}
unsigned GetPrivateProfileStringA(const char* section,const char* key,const char* fallback,char* out,unsigned size,const char* path){
 assert(!strcmp(section,"DEFAULT")&&!strcmp(key,"fPriceMultiplier"));
 assert(std::string(path)=="D:\\Game\\Data\\config\\NewVegasDrivablesKits.ini");
 const char* value=kitPriceSetting ? kitPriceSetting : fallback;
 std::snprintf(out,size,"%s",value ? value : "");
 return (unsigned)std::strlen(out);
}
struct InputFile:std::istringstream{InputFile(const char*):std::istringstream(input){}bool is_open()const{return true;}};
constexpr unsigned MAX_PATH=260,kMaxAiSessions=8;
void GetModuleFileNameA(void*,char* path,unsigned){strcpy(path,"D:\\Game\\FalloutNV.exe");}
void ClearDestructibles(){}
void LoadDestructibles(const std::vector<RawConfigKey>&,UInt32&){}
namespace HorseAppearance {void RegisterBase(UInt32,bool){}void FinishBaseRegistration(){}}
namespace BodyDeformation {void SetEnabled(bool){}}
namespace PlaneDamage {void SetEnabled(bool){}}
namespace WorldDistribution {void Bind(UInt8){}}
namespace CowboyLasso {void Bind(UInt8){}}
namespace IndustrialDiscovery {void Bind(UInt8,UInt8,UInt8){}}
namespace WildHorses {void Bind(UInt8){}}
namespace VehicleAwards {void Bind(UInt32){}}
namespace RoadsideSigns {void Bind(UInt8){}}
namespace RoadsideMailbox {void Bind(UInt8){}}
namespace VehicleAddonParts {bool Init(){return true;}}
namespace CarAnimAssets {void Initialize(){}}
namespace OneBody {UInt32 profile=0;UInt32 ProfileFormForRef(TESObjectREFR*){return profile;}}
namespace ArenaVehicleAccess {const char* Refusal(UInt32 id){return id==0x03000101 ? "arena only" : nullptr;}}
namespace Racing {
 bool active=false;bool Active(){return active;}
 enum VehicleKind {InvalidVehicle,Horses};
 VehicleKind VehicleForBase(UInt32 id){return id==0x02000456 ? Horses : InvalidVehicle;}
}
void ApplyRiddenProfileOverride(UInt32,UInt32,const Config&){}
namespace ConfigMenu {
 void ReloadOverrides(){}
 bool ApplyGlobalOverride(Config&){return false;}
 bool ApplyOverride(const char*,Config&){return false;}
 UInt32 GetRiddenProfile(){return 0;}
}
namespace VehicleAddons {
 std::vector<Profile> fixtureProfiles;
 const std::vector<Profile>& Load(const std::string&,const Config&,const ResolveForm&,
  const std::function<bool(const std::string&)>&,const std::vector<UInt32>&,const std::vector<VehicleAudio::Profile>&){return fixtureProfiles;}
}
}
'''
checks = r'''
static void Form(UInt32 id){forms[id].refID=id;forms[id].typeID=kFormType_TESObjectCONT;}
int main(){
 using namespace Drivables;
 Config selected,global;UInt32 cap=0;
 const std::string legacy="VehicleLegacySectionLongerThanSixteen";
 input="[Global]\niConfigVersion=22\n[Camera]\nsSteadyRiderRides=Bicycle\nsSteadyCameraRides=Car,Motorbike\nfCamRollMax=7\nfSlowmoJump=0.25\n["+legacy+"]\nsForm=New Vegas Drivables.esm|123\nbOneBody=1\nsPrompt=Drive Legacy\n[VehicleMount]\nsForm=Other.esp|456\nbLivingMount=1\n";
 Form(0x01000123);Form(0x02000456);
 for(unsigned i=0;i<48;++i){
  VehicleAddons::Profile p;
  p.id="author_pack:vehicle_with_long_stable_identity_"+std::to_string(i);
  p.formID=((i%2?4u:3u)<<24)| (0x100+i/2);
  p.authored.qualifiedForms=true;p.authored.oneBody=true;p.authored.mass=1000.0f+i;
  p.authored.liveryCount=1;p.authored.liveryLows[0]=p.formID+0x1000;
  p.authored.proxyLow=p.formID+0x2000;strcpy_s(p.authored.promptText,"Drive Addon");
  if(i%2){p.authored.camRollMax=3;p.ownDefaults={"fCamRollMax"};}
  VehicleAddons::fixtureProfiles.push_back(p);Form(p.formID);Form(p.authored.liveryLows[0]);
 }
 VehicleProfiles::Load(selected,global,cap,[](UInt8 id){assert(id==1);});
 assert(VehicleProfiles::Entries().size()==50&&ConfigMenu::GetProfileCount()==50);
 forms.at(0x01000123).name="DrvCar";
 forms.at(0x02000456).name="DrvMountBase";
 forms.at(0x03000100).name="PackCar";
 forms.at(0x03001100).name="PackLivery";
 forms.at(0x03000101).name="ArenaOnly";
 char editorID[64]{};
 auto choices=[&](UInt32 race){
  std::vector<std::string> names;
  UInt32 cursor=0;
  while((cursor=NVD_NextVehicleEditorID(cursor,race,editorID,sizeof(editorID)))) names.emplace_back(editorID);
  return names;
 };
 assert((choices(0)==std::vector<std::string>{"DrvCar","DrvMountBase","PackCar","PackLivery"}));
 assert((choices(1)==std::vector<std::string>{"DrvMountBase"}));
 assert(!NVD_NextVehicleEditorID(0,0,editorID,6));
 assert(!NVD_NextVehicleEditorID(0,0,nullptr,64));
 assert(!NVD_NextVehicleEditorID(~0u,0,editorID,64));
 const auto stable=VehicleSettingsIdentity::StableID("New Vegas Drivables.esm",0x123);
 assert(stable==VehicleSettingsIdentity::Resolve(legacy));
 TESObjectREFR ref;ref.baseForm=LookupForm(0x01000123);
 assert(stable==SectionForVehicle(&ref));assert(std::string(PromptForSection(stable.c_str()))=="Drive Legacy");
 assert(BuiltinVehicleLow(0x01000123)==0x123&&!BuiltinVehicleLow(0x03000123));
 assert(SharedVehicleForm(0x123)==0x01000123&&!SharedVehicleForm(0));
 assert(!ProfileForForm(0x05000100)&&!ProfileForForm(0));
 for(const auto& p:VehicleAddons::fixtureProfiles){
  const auto* config=ProfileForForm(p.formID);assert(config&&config->mass==p.authored.mass);
  assert(global.steadyCameraRides==6&&config->steadyCameraRides==6&&global.steadyRiderRides==8&&config->steadyRiderRides==8);
  assert(global.camRollMax==7&&config->camRollMax==(p.ownDefaults.empty()?7:3)&&config->slowmoJump==0.25f);
  assert(ProfileForForm(p.authored.liveryLows[0])==config);
  assert(!ProfileForForm(p.authored.proxyLow));
  assert(VehicleProfiles::HullProfileForBase(p.formID)==p.formID);
  assert(VehicleProfiles::HullProfileForBase(p.authored.liveryLows[0])==p.formID);
  assert(VehicleProfiles::HullProfileForBase(p.authored.proxyLow)==p.formID);
  ref.baseForm=LookupForm(p.authored.liveryLows[0]);
  assert(ProfileForVehicle(&ref)==config&&p.id==SectionForVehicle(&ref));
  assert(IsRegisteredVehicleBase(ref.baseForm));
  OneBody::profile=p.formID;ref.baseForm=LookupForm(0x01000123);
  assert(ProfileForVehicle(&ref)==config&&p.id==SectionForVehicle(&ref));OneBody::profile=0;
 }
 assert(!ProfileForVehicle(nullptr)&&!*SectionForVehicle(nullptr));
 assert(!IsWorkerVehicleBase(nullptr)&&!IsRegisteredVehicleBase(nullptr));
 assert(!IsRegisteredVehicleActor(nullptr)&&!IsLivingMountActor(nullptr));
 ref.baseForm=LookupForm(0x02000456);ref.actor=true;
 assert(IsLivingMountActor(&ref)&&!IsRegisteredVehicleActor(&ref));
 ref.baseForm=LookupForm(0x01000123);assert(IsRegisteredVehicleActor(&ref)&&!IsLivingMountActor(&ref));
 for(UInt32 i=0;i<ConfigMenu::GetProfileCount();++i){
  ConfigMenu::VehicleProfile menu;assert(ConfigMenu::GetProfile(i,menu));
  assert(std::string(menu.section)==VehicleProfiles::Entries()[i].section);
  assert(menu.formID==VehicleProfiles::Entries()[i].formID);
 }
 ConfigMenu::VehicleProfile missing;assert(!ConfigMenu::GetProfile(50,missing));
 VehicleProfiles::CaptureWorkerBases();const auto published=VehicleProfiles::BaseForms();
 assert(published.size()==97&&VehicleProfiles::WorkerBaseCount()==published.size());
 const auto* publishedStorage=s_vehicleFormsBackup.data();
 for(UInt32 id:published){TESForm base;base.refID=id;assert(IsWorkerVehicleBase(&base));}
 const auto generation=VehicleProfiles::LifetimeGeneration();VehicleProfiles::Clear();
 assert(VehicleProfiles::LifetimeGeneration()>generation&&VehicleProfiles::Entries().empty());
 assert(!ProfileForForm(0x01000123)&&!VehicleProfiles::HullProfileForBase(0x01000123));
 assert(VehicleProfiles::WorkerBaseCount()==published.size());
 input="[VehicleReplacement]\nsForm=Other.esp|999\n";Form(0x02000999);
 VehicleProfiles::Load(selected,global,cap,[](UInt8 id){assert(id==1);});
 assert(ProfileForForm(0x01000123)&&!ProfileForForm(0x02000999));
 ref.baseForm=LookupForm(0x01000123);assert(stable==SectionForVehicle(&ref));
 VehicleProfiles::CaptureWorkerBases();
 assert(s_vehicleFormsBackup.data()==publishedStorage&&s_vehicleFormsBackup==published);
 VehicleProfiles::Clear();assert(choices(0).empty());s_vehicleForms.push_back(0x02000999);VehicleProfiles::CaptureWorkerBases();
 assert(s_vehicleFormsBackup.data()==publishedStorage&&s_vehicleFormsBackup==published);
 TESForm extra;extra.refID=0x02000999;assert(!IsWorkerVehicleBase(&extra));
 std::vector<UInt32>().swap(s_vehicleForms);VehicleProfiles::RecoverBaseForms();
 assert(VehicleProfiles::BaseForms()==published);
 selected.spawnDebug=false;debugSetting=1;
 VehicleProfiles::Load(selected,global,cap,[](UInt8 id){assert(id==1);});
 assert(selected.spawnDebug&&global.spawnDebug);
 debugSetting=0;
 VehicleProfiles::Load(selected,global,cap,[](UInt8 id){assert(id==1);});
 assert(!selected.spawnDebug&&!global.spawnDebug);
 debugSetting=2;
 VehicleProfiles::Load(selected,global,cap,[](UInt8 id){assert(id==1);});
 assert(!global.spawnDebug);
 //the camera trace is off unless the debug file says 1, and every load says which
 assert(CameraLookDiagnostics::calls&&!CameraLookDiagnostics::traced);
 traceSetting=1;VehicleProfiles::Load(selected,global,cap,[](UInt8 id){assert(id==1);});assert(CameraLookDiagnostics::traced);
 traceSetting=2;VehicleProfiles::Load(selected,global,cap,[](UInt8 id){assert(id==1);});assert(!CameraLookDiagnostics::traced);
 traceSetting=0;VehicleProfiles::Load(selected,global,cap,[](UInt8 id){assert(id==1);});assert(!CameraLookDiagnostics::traced);
 s_builtinModLoaded=false;assert(!BuiltinVehicleLow(0x01000123)&&!SharedVehicleForm(0x123));
 puts("profile owner PASS: production load/index/lookups, 97 immutable worker bases, full forms/liveries/proxies, stable sections and reload");
}
'''
source = (ROOT / 'drivables/VehicleProfiles.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
assert source.count('std::ifstream file(iniPath);') == 1
source = source.replace('std::ifstream file(iniPath);', 'InputFile file(iniPath);')
cpp = WORK / 'owner.cpp'
cpp.write_text(fixture + source + checks)
sources = [cpp] + [ROOT / 'drivables' / name for name in ('ConfigKeys.cpp', 'ConfigDocument.cpp', 'ProfileConfig.cpp', 'VehicleSettingsIdentity.cpp')]
def win(path):
 return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
modes = [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]
if args.native:
 modes = [('win32',['/O2','/fp:precise']),('rtc',['/Od','/RTC1'])]
for mode, flags in modes:
 exe=WORK/(mode+('.exe' if args.native else ''))
 if args.native:
  bat=WORK/(mode+'.bat')
  command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),*[win(s) for s in sources],'/Fe:'+win(exe)])
  bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
  subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=WORK,check=True)
 else:
  subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),'-include',str(ROOT/'tests/msvc_compat.h'),*[str(s) for s in sources],'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
 print(mode+': passed',flush=True)
