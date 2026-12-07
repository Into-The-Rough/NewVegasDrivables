#!/usr/bin/env python3
"""Exercise profile fitting drafts, persistence and current-ride menu selection."""
from pathlib import Path
import subprocess
import configparser
import json
import re
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/ConfigMenu.cpp').read_text()
runtime = (ROOT / 'Drivables.cpp').read_text()


def function(signature, text=None):
    source = text if text is not None else globals()['source']
    start = source.index(signature)
    opening = source.index('{', start)
    end, depth = opening + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include "drivables/ConfigKeys.h"
#include "camera/RideViews.h"
#include "drivables/RideControlsPolicy.h"
#include "tests/msvc_compat.h"
#include "drivables/UserSettingsDocument.h"
#include <iterator>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
using namespace Drivables;
'''+'\n'.join(re.findall(r'constexpr UInt32 k(?:CategoryCount|GlobalCategoryCount|GlobalMenuCategories|GlobalRows|VehicleCategoryCount|WeaponsCategory|SettingCount|SettingCounts\[kCategoryCount\]|VisibleVehicleRows) = [^;]+;', source))+r'''
constexpr unsigned MAX_PATH=300,MOVEFILE_REPLACE_EXISTING=1,MOVEFILE_WRITE_THROUGH=2;
template<size_t N>void strcpy_s(char (&out)[N],const char* value){std::snprintf(out,N,"%s",value);}
template<size_t N>void strcat_s(char (&out)[N],const char* value){std::strncat(out,value,N-std::strlen(out)-1);}
void strncpy_s(char* out,size_t size,const char* value,size_t){std::snprintf(out,size,"%s",value);}
void Log(const char*,...){}
std::string outputPath;
void SettingsIniPath(char* out,size_t size){std::snprintf(out,size,"%s/settings.ini",outputPath.c_str());}
void WorkshopIniPath(char* out,size_t size){std::snprintf(out,size,"%s/workshop.ini",outputPath.c_str());}
bool MoveFileExA(const char* from,const char* to,unsigned){return std::rename(from,to)==0;}
namespace Drivables::UserConfigFile{bool Replace(const char* from,const char* to){return MoveFileExA(from,to,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);}}
namespace Drivables::RideControls{unsigned UserPadLines(char*,size_t){return 0;}}
//the user layer keeps every section it was not asked to change, the file on disk is its base
namespace Drivables::UserSettings{struct Change{std::string section,key,value;bool erase;};std::vector<Change> pending;
 void Put(const char* s,const char* k,const char* v){pending.push_back({s,k,v,false});}
 void Erase(const char* s,const char* k){pending.push_back({s,k,"",true});}
 bool Owned(const char*){return false;}
 bool Flush(){char path[MAX_PATH];SettingsIniPath(path,sizeof(path));std::ifstream in(path);std::string text((std::istreambuf_iterator<char>(in)),{});
  auto d=UserSettingsDocument::Document::Parse(text);for(auto& c:pending)if(c.erase)d.Erase(c.section.c_str(),c.key.c_str());else d.Set(c.section.c_str(),c.key.c_str(),c.value);
  pending.clear();std::ofstream(path,std::ios::trunc)<<d.Text();return true;}}
Config s_shippedGlobal;bool s_shippedGlobalKnown=false;
void DeleteFileA(const char* path){std::remove(path);}
unsigned GetLastError(){return 0;}
struct ListWindow{UInt32 first=0,fitted=0xFFFFFFFF;};ListWindow s_rowWindow;
struct VehicleRow{UInt32 formID=0;bool global=false;Config authored;Config shipped;float draft[kVehicleCategoryCount][kSettingCount]={};};
std::vector<VehicleRow>s_vehicleRows(12);
std::vector<RawVehicleConfig>s_overrides;
std::vector<RawConfigKey>s_globalOverrides;
std::vector<UInt32>s_filteredRows;
UInt32 s_selectedVehicle=0,s_selectedCategory=0,s_activeSetting=0,s_vehicleScroll=0,riddenProfile=0;
SInt32 s_dragSetting=-1,s_keyCaptureSetting=-1;
float s_globalPreview[kGlobalCategoryCount][kGlobalRows]={},s_globalAuthored[kGlobalCategoryCount][kGlobalRows]={};
float s_preview[kVehicleCategoryCount][kSettingCount]={},s_authored[kVehicleCategoryCount][kSettingCount]={};
char s_status[96]={};
UInt32 GetRiddenProfile(){return riddenProfile;}
'''
fixture += source[source.index('\t\tstruct SettingDef'):source.index('\t\tbool s_open =')]
for signature in [
    'float GlobalValue(', 'void SetGlobalValue(', 'void ConfigToGlobalValues(',
    'void GlobalValuesToConfig(', 'bool GlobalValuesDiffer(', 'bool GlobalPreviewModified(',
    'bool GlobalSelected()', 'UInt32 ActiveCategoryCount()', 'bool ProfileSettingsSelected()',
    'UInt32 SettingCountIn(', 'UInt32 ActiveSettingCount()', 'const GlobalSettingDef* FindWeaponSetting(',
    'const GlobalSettingDef* FindGlobalSetting(', 'SettingDef ResolveSetting(',
    'void ConfigToValues(', 'void ValuesToConfig(', 'bool ValuesDiffer(', 'const char* ProfileSaveStatus(',
    'bool PreviewModified()', 'void LoadVehiclePreview(', 'void StoreCurrentDraft()',
    'SInt32 FilterPosition(', 'void KeepSelectionVisible()',
    '\t\tvoid SelectVehicle(UInt32 index)\n\t\t{', 'void SelectRiddenVehicle()',
    'bool ValidateCandidate(', 'bool ValidateGlobalCandidate(', 'void FormatGlobalValue(', 'bool SaveGlobalOverride(',
    'bool ManagedKey(', 'RawVehicleConfig* FindOverride(std::vector',
    'const RawVehicleConfig* FindOverride(const char*', 'void SetOverrideKey(',
    'bool SaveProfileOverride(', 'bool ApplyGlobalOverride(', 'bool ApplyOverride('
]:
    fixture += function(signature) + '\n'
fixture += r'''
namespace Runtime {
struct Entry{UInt32 formID=0;Config cfg,authored;char section[16]="VehicleVerti";};
std::vector<Entry>s_vehicles(2);
struct Session{Config cfg;bool driving=true;UInt32 vehRefID=100;}s_playerSession;
unsigned s_missileRippleCount=5;float s_missileTimer=4;
namespace Racing{bool active=false;bool Active(){return active;}}
struct Ref{}hull;
UInt32 mountedProfile=11;
UInt32 GetPlayerVehicle(){return s_playerSession.driving?s_playerSession.vehRefID:0;}
Ref* ApiResolveVehicle(UInt32 id){return id==100?&hull:nullptr;}
Config* ProfileForVehicle(Ref* ref){if(ref)for(auto& e:s_vehicles)if(e.formID==mountedProfile)return &e.cfg;return nullptr;}
void ApplyHandlingPreset(Config&){}
namespace VehicleProfiles{const std::vector<Entry>& Entries(){return s_vehicles;}}
namespace MissileFlightRuntime{void CancelRipple(){s_missileRippleCount=0;}}
namespace ConfigMenu{UInt32 GetRiddenProfile();bool CommitProfileOverride(UInt32,const Config&);}
'''
fixture += function('UInt32 ConfigMenu::GetRiddenProfile()', runtime) + '\n'
fixture += function('void ApplyRiddenProfileOverride(', runtime) + '\n'
fixture += function('bool ConfigMenu::CommitProfileOverride(', (ROOT / 'drivables/VehicleProfiles.cpp').read_text()) + '\n}\n'
ini = configparser.ConfigParser(interpolation=None, strict=False)
ini.optionxform = str
ini.read(ROOT / 'config/NewVegasDrivables.ini')
fixture += 'Config ShippedBird(){Config config;\n'
for section in ini.sections():
    if not section.startswith('Vehicle') and section != 'Destructibles':
        for key, value in ini[section].items():
            fixture += f'ApplyKey(config,{json.dumps(key)},{json.dumps(value)},false);\n'
for section in ini.sections():
    if ini[section].get('bRotorcraftPresentation') == '1':
        for key, value in ini[section].items():
            fixture += f'ApplyKey(config,{json.dumps(key)},{json.dumps(value)},true);\n'
        break
fixture += 'return config;}\n'
fixture += r'''
unsigned checks=0;void Check(bool ok,const char* text){if(!ok){std::printf("FAIL %s\n",text);std::exit(1);}++checks;}
std::string Read(const char* name){std::ifstream file(outputPath+"/"+name);return std::string((std::istreambuf_iterator<char>(file)),{});}
int main(int argc,char**argv){
 if(argc!=2)return 2;outputPath=argv[1];
 s_vehicleRows[0].global=true;
 for(UInt32 i=0;i<s_vehicleRows.size();++i){s_vehicleRows[i].formID=i;s_filteredRows.push_back(i);}
 Config& bird=s_vehicleRows[11].authored;bird.hoverBike=bird.hoverRigidFlight=bird.rotorcraftPresentation=1;
 for(auto& row:s_vehicleRows)ConfigToValues(row.authored,row.draft);
 const auto* gun=FindWeaponSetting("iVertibirdGun");const auto* payload=FindWeaponSetting("iVertibirdPayload");
 Check(gun&&payload&&gun->choiceCount==2&&payload->choiceCount==3,"profile controls retain all fittings");
 Check(std::string(gun->choices[1])=="PLASMA"&&std::string(payload->choices[1])=="ROCKET PODS"&&std::string(payload->choices[2])=="MINI-NUKES","named choices retained");
 Check(ActiveCategoryCount()==kGlobalMenuCategories,"global settings no longer have a weapons tab");
 riddenProfile=11;SelectRiddenVehicle();s_selectedCategory=kWeaponsCategory;
 Check(s_selectedVehicle==11&&s_vehicleScroll==5,"opening in a ride selects its profile and scrolls it into view");
 Check(ProfileSettingsSelected()&&ActiveCategoryCount()==8&&ActiveSettingCount()==2,"only rotorcraft expose two weapon choices on their eighth tab");
 s_preview[kWeaponsCategory][0]=1;s_preview[kWeaponsCategory][1]=2;
 Config selected=bird;ValuesToConfig(s_preview,selected);
 Check(selected.vertibirdGun==1&&selected.vertibirdPayload==2&&selected.mass==bird.mass,"weapon choices apply to the profile without changing handling");
 Check(PreviewModified()&&ValuesDiffer(s_preview,bird)&&!ValuesDiffer(s_preview,selected),"fitting edits participate in dirty and draft comparisons");
 SelectVehicle(1);
 Check(s_selectedCategory==0&&ActiveCategoryCount()==7&&!ProfileSettingsSelected(),"switching to a car clamps away the rotorcraft-only tab");
 Check(s_vehicleRows[11].draft[kWeaponsCategory][0]==1&&s_vehicleRows[11].draft[kWeaponsCategory][1]==2,"switching away preserves fitting drafts");
 SelectVehicle(11);Check(s_preview[kWeaponsCategory][1]==2,"returning restores the fitting draft");
 ConfigToValues(bird,s_preview);Check(!PreviewModified(),"restore returns fitting controls to the saved profile");
 SelectVehicle(0);Config globals;globals.vertibirdGun=1;globals.vertibirdPayload=2;
 ConfigToGlobalValues(globals,s_globalPreview);Config untouched;GlobalValuesToConfig(s_globalPreview,untouched);
 Check(untouched.vertibirdGun==0&&untouched.vertibirdPayload==0,"global Apply cannot change aircraft fittings");
 Check(SaveGlobalOverride(globals)&&Read("settings.ini").find("[Weapons]")==std::string::npos,"new global saves do not create aircraft settings");
 Check(SaveProfileOverride("VehicleVerti",selected),"production workshop writer saves fittings");
 auto saved=Read("workshop.ini");
 Check(saved.find("[VehicleVerti]")!=std::string::npos&&saved.find("iVertibirdGun=1")!=std::string::npos&&saved.find("iVertibirdPayload=2")!=std::string::npos,"fittings persist in the selected vehicle section");
 Config loaded=bird;Check(ApplyOverride("VehicleVerti",loaded)&&loaded.vertibirdGun==1&&loaded.vertibirdPayload==2,"profile loading restores selected fittings through the real key parser");
 Config car;Check(SaveProfileOverride("VehicleCar",car),"saving a different vehicle succeeds");
 saved=Read("workshop.ini");auto carStart=saved.find("[VehicleCar]");
 Check(saved.substr(carStart).find("iVertibird")==std::string::npos&&saved.find("iVertibirdPayload=2")!=std::string::npos,"saving a car preserves bird fittings without adding them to the car");
 s_globalOverrides={{"Weapons","iVertibirdGun","1"},{"Weapons","iVertibirdPayload","1"}};
 Check(!ApplyOverride(nullptr,loaded)&&!ApplyOverride("",loaded),"missing profile section cannot apply legacy defaults");
 loaded=bird;Check(ApplyOverride("OlderBird",loaded)&&loaded.vertibirdGun==1&&loaded.vertibirdPayload==1,"previous build selections are read as rotorcraft fallback");
 loaded=bird;ApplyOverride("VehicleVerti",loaded);Check(loaded.vertibirdPayload==2,"saved vehicle fitting overrides the old global fallback");
 car={};ApplyOverride("VehicleCar",car);Check(car.vertibirdGun==0&&car.vertibirdPayload==0,"legacy fittings never migrate into road vehicles");
 std::ofstream(outputPath+"/settings.ini",std::ios::app)<<"\n[Weapons]\niVertibirdGun=1\niVertibirdPayload=1\n";
 untouched={};ApplyGlobalOverride(untouched);Check(untouched.vertibirdPayload==0,"legacy fittings no longer enter the global config bank");
 Check(SaveGlobalOverride(untouched)&&Read("settings.ini").find("iVertibirdPayload=1")!=std::string::npos,"unrelated global saves preserve unmigrated legacy choices");
 Check(Read("settings.ini").find("fLateralGripScale")==std::string::npos,"a global save drops keys that match the shipped value");
 Config grip=untouched;grip.lateralGripScale=1.2f;
 Check(SaveGlobalOverride(grip)&&Read("settings.ini").find("fLateralGripScale=1.2")!=std::string::npos&&Read("settings.ini").find("iHandlingPreset")==std::string::npos,"a global save writes only the keys that differ from the shipped file");
 SelectVehicle(1);riddenProfile=0;SelectRiddenVehicle();Check(s_selectedVehicle==1,"on foot keeps previous selection");
 riddenProfile=999;SelectRiddenVehicle();Check(s_selectedVehicle==1,"unregistered mount keeps valid selection");
 riddenProfile=2;SelectRiddenVehicle();Check(s_selectedVehicle==2,"opening in a different vehicle selects its profile");
 riddenProfile=11;SelectRiddenVehicle();s_vehicleScroll=0;SelectRiddenVehicle();Check(s_vehicleScroll==5,"already-selected ride is still scrolled into view");
 char reason[128];Config shipped=ShippedBird();shipped.vertibirdGun=1;shipped.vertibirdPayload=2;
 if(!ValidateCandidate(shipped,shipped,shipped,reason,sizeof(reason)))std::printf("Shipped profile validation: %s\n",reason);
 Check(ValidateCandidate(shipped,shipped,shipped,reason,sizeof(reason)),"shipped Vertibird permits applying fittings without tuning its handling first");
 Config invalid=shipped;invalid.vertibirdPayload=3;
 Check(!ValidateCandidate(invalid,shipped,shipped,reason,sizeof(reason)),"invalid fitting cannot be saved from the profile editor");
 Config heavy=shipped;heavy.stiffF=heavy.stiffR=90000;heavy.dampF=heavy.dampR=9000;heavy.travelR=1;
 Check(ValidateCandidate(heavy,heavy,heavy,reason,sizeof(reason)),"values a profile ships outside the table still save");
 Config pushed=heavy;pushed.stiffR=95000;
 Check(!ValidateCandidate(pushed,heavy,heavy,reason,sizeof(reason)),"a rear spring moved past the profile's own value is refused");
 Config lowered=heavy;lowered.stiffF=20000;
 Check(ValidateCandidate(heavy,heavy,lowered,reason,sizeof(reason)),"a spring saved lower can still go back to the value the profile ships");
 Check(ResolveSetting(3,2,lowered,heavy,lowered).maximum==90000,"a saved value inside the table leaves the shipped value on the slider");
 Config edited=heavy;edited.dampR=12000;
 Check(ValidateCandidate(edited,heavy,edited,reason,sizeof(reason)),"a saved value outside both the table and the shipped profile still saves");
 bool rear[4]={};
 for(UInt32 c=0;c<kCategoryCount;c++)for(UInt32 i=0;i<kSettingCounts[c];i++){
  const char* key=kOverrideKeys[c][i];
  if(!std::strcmp(key,"springStiffnessR"))rear[0]=kMembers[c][i]==&Config::stiffR;
  if(!std::strcmp(key,"damperStiffnessR"))rear[1]=kMembers[c][i]==&Config::dampR;
  if(!std::strcmp(key,"springTravelR"))rear[2]=kMembers[c][i]==&Config::travelR;
  if(!std::strcmp(key,"fTireCornerStiffnessR"))rear[3]=kMembers[c][i]==&Config::tireCornerStiffnessR;
  Check(kSettings[c][i].label&&kSettings[c][i].maximum>kSettings[c][i].minimum,"every listed row has a label and a range");}
 Check(rear[0]&&rear[1]&&rear[2]&&rear[3],"rear spring, damper, travel and tyre response rows save under their own keys");
 Runtime::s_vehicles[0].formID=11;Runtime::s_vehicles[1].formID=12;
 Runtime::s_vehicles[0].cfg=Runtime::s_vehicles[0].authored=Runtime::s_playerSession.cfg=shipped;
 Runtime::s_playerSession.cfg.vertibirdGun=Runtime::s_playerSession.cfg.vertibirdPayload=0;
 Config fitting=shipped;fitting.mass=2200;
 Check(Runtime::ConfigMenu::GetRiddenProfile()==11,"runtime resolves the ridden reference through its registered profile");
 Check(Runtime::ConfigMenu::CommitProfileOverride(12,fitting)&&Runtime::s_playerSession.cfg.vertibirdGun==0&&Runtime::s_missileRippleCount==5,"editing another aircraft leaves the current ride and salvo alone");
 Check(Runtime::ConfigMenu::CommitProfileOverride(11,fitting)&&Runtime::s_playerSession.cfg.vertibirdGun==1&&Runtime::s_playerSession.cfg.vertibirdPayload==2,"Apply updates both fittings on the already-ridden bird");
 Check(Runtime::s_playerSession.cfg.mass==shipped.mass&&Runtime::s_vehicles[0].cfg.mass==2200,"live fitting update preserves active flight handling and saves future handling");
 Check(Runtime::s_missileRippleCount==0&&Runtime::s_missileTimer==4,"payload change cancels queued old rounds without clearing cooldown");
 Runtime::s_missileRippleCount=3;fitting.vertibirdGun=0;
 Runtime::ConfigMenu::CommitProfileOverride(11,fitting);
 Check(Runtime::s_missileRippleCount==3,"changing only the nose gun preserves the current payload salvo");
 Runtime::s_playerSession.driving=false;fitting.vertibirdPayload=1;
 Runtime::ConfigMenu::CommitProfileOverride(11,fitting);
 Check(Runtime::ConfigMenu::GetRiddenProfile()==0&&Runtime::s_playerSession.cfg.vertibirdPayload==2,"on-foot editing cannot mutate the stale mounted session");
 Runtime::Racing::active=true;
 Check(!Runtime::ConfigMenu::CommitProfileOverride(11,fitting),"profile Apply retains race gating");
 Runtime::Racing::active=false;
 Check(!Runtime::ConfigMenu::CommitProfileOverride(999,fitting),"missing profiles fail cleanly");
 Config& horse = s_vehicleRows[3].authored;
 horse.livingMount = 1;
 horse.camFrameAimHeight = 0.42f;
 ConfigToValues(horse, s_vehicleRows[3].draft);
 SelectVehicle(3);
 s_selectedCategory = kVehicleCameraCategory;
 Check(ActiveSettingCount() == 4, "horses show only the four camera controls read by the horse camera");
 UInt32 aimRow = 0, aimSlot = kSettingCount;
 for (UInt32 row = 0; row < ActiveSettingCount(); ++row) {
  UInt32 slot = VehicleSettingSlot(kVehicleCameraCategory, row, horse);
  Check(std::strcmp(kOverrideKeys[kVehicleCameraCategory][slot], "fCamPullback") != 0
   && std::strcmp(kOverrideKeys[kVehicleCameraCategory][slot], "fSpeedFov") != 0,
   "horses hide inert speed pullback and speed FOV rows");
  if (!std::strcmp(kOverrideKeys[kVehicleCameraCategory][slot], "fCamFrameAimHeight")) { aimRow = row; aimSlot = slot; }
 }
 Check(aimSlot < kSettingCount && aimRow == 3 && s_preview[kVehicleCameraCategory][aimSlot] == horse.camFrameAimHeight, "horse camera page maps the fourth visible row to authored aim height");
 s_preview[kVehicleCameraCategory][aimSlot] = 0.83f;
 Check(PreviewModified(), "an aim height edit marks the horse profile dirty");
 SelectVehicle(1);
 Check(ActiveSettingCount() == 3, "framed cars expose only the three camera controls read with a frame gap");
 for (UInt32 row = 0; row < ActiveSettingCount(); ++row) {
  const char* key = kOverrideKeys[kVehicleCameraCategory][VehicleSettingSlot(kVehicleCameraCategory, row, car)];
  Check(std::strcmp(key, "fCamFrameAimHeight") != 0 && std::strcmp(key, "camDistMin") != 0 && std::strcmp(key, "fCamPullback") != 0,
   "framed cars omit aim height, chase distance and speed pullback");
 }
 Check(SaveProfileOverride("VehicleCar", car), "saving a framed car succeeds");
 auto carSaved = Read("workshop.ini");
 auto carSection = carSaved.find("[VehicleCar]");
 Check(carSection != std::string::npos && carSaved.substr(carSection).find("fCamFrameAimHeight=") == std::string::npos
  && carSaved.substr(carSection).find("camDistMin=") == std::string::npos
  && carSaved.substr(carSection).find("fCamPullback=") == std::string::npos,
  "saving a framed car omits aim height, chase distance and speed pullback");
 SelectVehicle(11);
 Check(ActiveSettingCount() == 5, "VTOL aircraft keep all five vehicle camera controls");
 for (UInt32 row = 0; row < ActiveSettingCount(); ++row)
  Check(std::strcmp(kOverrideKeys[kVehicleCameraCategory][VehicleSettingSlot(kVehicleCameraCategory, row, bird)], "fCamFrameAimHeight") != 0, "aircraft omit the horse aim height control");
 SelectVehicle(3);
 Config horseDraft = horse;
 ValuesToConfig(s_preview, horseDraft);
 Check(horseDraft.camFrameAimHeight == 0.83f && horseDraft.camOffsetZ == horse.camOffsetZ, "switching rows retains the aim edit separately from camera offset");
 Check(ManagedKey("fCamFrameAimHeight") && SaveProfileOverride("VehicleHorse", horseDraft), "the workshop writer accepts the horse aim height key");
 auto horseSaved = Read("workshop.ini");
 auto horseStart = horseSaved.find("[VehicleHorse]");
 Check(horseStart != std::string::npos && horseSaved.substr(horseStart).find("fCamPullback=") == std::string::npos && horseSaved.substr(horseStart).find("fSpeedFov=") == std::string::npos, "saving a horse does not write inert vehicle pullback or speed FOV keys");
 Config reloadedHorse = horse;
 Check(ApplyOverride("VehicleHorse", reloadedHorse) && reloadedHorse.camFrameAimHeight == horseDraft.camFrameAimHeight, "workshop aim height loads into the horse profile on remount");
 Runtime::s_playerSession.cfg = horse;
 horseDraft.camDistMin = 420.0f;
 horseDraft.camOffsetZ = -45.0f;
 horseDraft.camYawFollowRate = 8.5f;
 Runtime::ApplyRiddenProfileOverride(77, 88, horseDraft);
 Check(Runtime::s_playerSession.cfg.camOffsetZ == horse.camOffsetZ && Runtime::s_playerSession.cfg.camFrameAimHeight == horse.camFrameAimHeight && Runtime::s_playerSession.cfg.camYawFollowRate == horse.camYawFollowRate, "camera overrides ignore other rides");
 Runtime::ApplyRiddenProfileOverride(77, 77, horseDraft);
 Check(Runtime::s_playerSession.cfg.camDistMin == 420.0f && Runtime::s_playerSession.cfg.camOffsetZ == -45.0f && Runtime::s_playerSession.cfg.camYawFollowRate == 8.5f && Runtime::s_playerSession.cfg.camFrameAimHeight == 0.83f, "camera overrides apply live to the ridden horse");
 Config carDraft = car;
 carDraft.camOffsetZ = -20.0f;
 carDraft.camYawFollowRate = 8.5f;
 carDraft.speedFov = 14.0f;
 Runtime::s_playerSession.cfg = car;
 Runtime::ApplyRiddenProfileOverride(78, 78, carDraft);
 Check(Runtime::s_playerSession.cfg.camOffsetZ == -20.0f && Runtime::s_playerSession.cfg.camYawFollowRate == 8.5f && Runtime::s_playerSession.cfg.speedFov == 14.0f, "camera overrides apply live to a framed car");
 Config carInertOnly = car;
 carInertOnly.camDistMin = 500.0f;
 carInertOnly.camPullback = 0.7f;
 Check(std::string(ProfileSaveStatus(true, car, carInertOnly)) == "SAVED", "hidden framed-car camera fields do not report a live change");
 Config birdCam = shipped;
 birdCam.camDistMin = 450.0f;
 birdCam.camPullback = 0.45f;
 Check(std::string(ProfileSaveStatus(true, shipped, birdCam)) == "SAVED - APPLIED TO CURRENT RIDE", "unframed aircraft distance and pullback edits report immediate apply");
 Check(std::string(ProfileSaveStatus(true, horse, horse)) == "SAVED", "saving with no changes does not claim next mount");
 Check(std::string(ProfileSaveStatus(false, horse, horseDraft)) == "SAVED - ACTIVE NEXT MOUNT", "saving another vehicle profile reports next mount even for camera edits");
 Check(std::string(ProfileSaveStatus(true, horse, horseDraft)) == "SAVED - APPLIED TO CURRENT RIDE", "saving only live camera edits on the current ride confirms immediate apply");
 Check(std::string(ProfileSaveStatus(true, car, carDraft)) == "SAVED - APPLIED TO CURRENT RIDE", "saving live vehicle camera edits on the current car confirms immediate apply");
 Config horseDeferred = horse;
 horseDeferred.mass = horse.mass + 25.0f;
 Check(std::string(ProfileSaveStatus(true, horse, horseDeferred)) == "SAVED - ACTIVE NEXT MOUNT", "saving only deferred handling edits on the current ride reports next mount");
 Config horseMixed = horseDraft;
 horseMixed.mass = horse.mass + 25.0f;
 Check(std::string(ProfileSaveStatus(true, horse, horseMixed)) == "SAVED - CAMERA LIVE. OTHER HANDLING NEXT MOUNT", "saving camera and deferred handling edits reports both live and next mount");
 Config birdWeapons = shipped;
 birdWeapons.vertibirdGun = 0;
 Check(std::string(ProfileSaveStatus(true, shipped, birdWeapons)) == "SAVED - APPLIED TO CURRENT RIDE", "saving only aircraft fittings on the ridden bird confirms immediate apply");
 Config birdMixed = birdWeapons;
 birdMixed.mass = shipped.mass + 50.0f;
 Check(std::string(ProfileSaveStatus(true, shipped, birdMixed)) == "SAVED - WEAPONS LIVE. HANDLING NEXT MOUNT", "saving aircraft fittings with handling edits reports weapons live without false camera claim");
 std::printf("HardpointMenu: %u checks passed\n",checks);
}
'''
with tempfile.TemporaryDirectory(prefix='hardpoint-menu-') as directory:
    cpp = Path(directory) / 'fixture.cpp'
    binary = Path(directory) / 'fixture'
    cpp.write_text(fixture)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-include',str(ROOT/'tests/msvc_compat.h'),'-I',str(ROOT),str(cpp),str(ROOT/'drivables/ConfigKeys.cpp'),'-o',str(binary)],check=True)
    subprocess.run([str(binary),directory],check=True)
