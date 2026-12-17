"""Replay production hoverbike key bindings, including an unbound game Run control."""
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/RideControls.cpp').read_text()


def block(marker, source=source):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


snapshot = source[source.index('\tstruct Snapshot'):source.index('\tstatic void Evaluate(bool edges);')]
functions = '\n'.join(block(marker) for marker in [
    'static bool KeyDown(', 'static bool MouseDown(', 'static bool KeySideHeld(', 'static UInt8 KeySideKey(',
    'static bool PadSideHeld(', 'static bool ViewControlOwned()\n', 'static void Evaluate(bool edges)\n',
    'void CancelCameraInput()', 'static uint64_t MountAbsent(', 'static Layout RideLayout(', 'void SetContext(', 'bool KeyboardHeld(', 'bool PadHeldAction(', 'bool Held('])
core = (root / 'Drivables.cpp').read_text()
reload_mounted = block('if (deferMountedProfile)', block('void OnReloadConfig()', core))

code = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "drivables/ConfigKeys.h"
#include "drivables/RideKeyBindings.h"
#include "drivables/RideViewPolicy.h"
#include "drivables/MountAbility.h"
constexpr unsigned MAX_CONTROL_BIND=28;
struct XINPUT_GAMEPAD_EX {};
struct PlayerCharacter {float killCamTimer=0;static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}};
void Log(const char*,...) {}
using namespace Drivables;
namespace Drivables::BoardShortcut { void Reset(){} }
namespace Drivables::DrivingHUD { void Refresh(const Config&){} }
namespace Drivables::RideControls {
bool inputOpen=true;
bool InputOpen(){return inputOpen;}
UInt32 GetTickCount(){return 1000;}
UInt32 RideCameraInputOwner(){return 0;}
Layout BuildLayout(Ride ride,Mode mode){return DefaultLayout(ride,mode);}
''' + snapshot + functions + r'''
}
using namespace Drivables::RideControls;
Config* registeredBike;
int GetPlayerVehicle(){return 1;}
int ApiResolveVehicle(int id){return id;}
Config* ProfileForVehicle(int){return registeredBike;}
void ReloadMounted(Config& s_cfg, const Config& s_cfgGlobal){
 const bool deferMountedProfile=true;
 const Config mounted=s_cfg;
 s_cfg=s_cfgGlobal;
 ''' + reload_mounted + r'''
}
void TestMountedHorn(){
 Config bike,profile,global;
 bike.topSpeed=301;profile.topSpeed=749;
 registeredBike=&profile;
 s_now={};
 auto horn=[&](unsigned scan){
  SetContext(Ride::Motorbike,Mode::Riding,bike,global);
  s_now.keys[scan]=0x80;Evaluate(true);
  bool held=Held(Action::Horn);
  s_now.keys[scan]=0;Evaluate(true);
  return held;
 };
 assert(horn(19));
 assert(ApplyKey(global,"iKeyHorn","75",false));
 profile.keyHorn=global.keyHorn;
 ReloadMounted(bike,global);
 assert(!horn(19) && horn(75) && bike.topSpeed==301);
 assert(ApplyKey(profile,"iKeyHorn","65",true));
 ReloadMounted(bike,global);
 assert(!horn(75) && horn(65));
 registeredBike=nullptr;
 ReloadMounted(bike,global);
 assert(!horn(65) && horn(75));
 assert(ApplyKey(global,"iKeyHorn","0",false));
 ReloadMounted(bike,global);
 assert(!horn(19) && !horn(75) && bike.topSpeed==301);
 puts("mounted motorbike: R to NumPad 4, vehicle override, global fallback, unbind and deferred handling PASS");
}
void TestEveryEditableRideKey(){
 Config defaults,global,mounted;
 defaults.livingMount=defaults.horseAppearance=defaults.mountRiderPhaseCarry=true;
 defaults.jumpVelocity=1;
 registeredBike=nullptr;
 unsigned cases=0;
 for(const auto& key:RideKeyBindings::kKeyActions){
  unsigned oldScan=defaults.*key.member;
  unsigned newScan=oldScan==60 ? 61 : 60;
  unsigned supported=0;
  for(unsigned ride=0;ride<kRideCount;++ride){
   for(Mode mode:{Mode::Riding,Mode::WeaponDrawn}){
    Ride vehicle=static_cast<Ride>(ride);
    if(!DefaultLayout(vehicle,mode).present[(unsigned)key.action]) continue;
    ++supported;
    global=defaults;
    mounted=defaults;
    s_now={};
    auto held=[&](unsigned scan){
     SetContext(vehicle,mode,mounted,global);
     s_now.keys[scan]=0x80;Evaluate(true);
     bool active=KeyboardHeld(key.action);
     s_now.keys[scan]=0;Evaluate(true);
     return active;
    };
    assert(held(oldScan));
    global.*key.member=newScan;
    ReloadMounted(mounted,global);
    assert(!held(oldScan) && held(newScan));
    global.*key.member=0;
    ReloadMounted(mounted,global);
    assert(!held(oldScan) && !held(newScan));
   }
  }
  assert(supported>0);
  cases+=supported;
 }
 printf("keyboard reload: %zu editable ride actions across %u supported ride/mode cases, old key, new key and unbind PASS\n",
        sizeof(RideKeyBindings::kKeyActions)/sizeof(RideKeyBindings::kKeyActions[0]),cases);
}
int main(){
 TestMountedHorn();
 TestEveryEditableRideKey();
 Config bike,global;
 assert(ApplyKey(bike,"iKeyBoost","42",false));
 memset(s_now.keyBinds,0xFF,sizeof(s_now.keyBinds));
 memset(s_now.mouseBinds,0xFF,sizeof(s_now.mouseBinds));
 memset(s_now.padBinds,0xFF,sizeof(s_now.padBinds));
 SetContext(Ride::Hoverbike,Mode::Riding,bike,global);
 s_now.keys[42]=0x80;Evaluate(true);
 assert(KeyboardHeld(Action::Boost)&&Held(Action::Boost));
 s_now.keys[42]=0;Evaluate(true);assert(!Held(Action::Boost));
 s_now.keyBinds[kRun]=54;s_now.keys[54]=0x80;Evaluate(true);
 assert(!Held(Action::Boost));
 assert(ApplyKey(bike,"iKeyBoost","54",false));
 SetContext(Ride::Hoverbike,Mode::Riding,bike,global);Evaluate(true);
 assert(KeyboardHeld(Action::Boost));
 inputOpen=false;Evaluate(true);assert(!Held(Action::Boost));
 inputOpen=true;
 assert(ApplyKey(bike,"iKeyBoost","0",false));
 SetContext(Ride::Hoverbike,Mode::Riding,bike,global);Evaluate(true);
 assert(!KeyboardHeld(Action::Boost));
 s_now.pad.buttons=0x0200;Evaluate(true);
 assert(PadHeldAction(Action::Boost)&&Held(Action::Boost));
 s_now.pad.buttons=0;s_now.keys[54]=0;Evaluate(true);
 assert(ApplyKey(bike,"iKeyBoost","42",false));
 SetContext(Ride::Hoverbike,Mode::WeaponDrawn,bike,global);
 s_now.keys[42]=0x80;Evaluate(true);assert(KeyboardHeld(Action::Boost));
 SetContext(Ride::OnFoot,Mode::Riding,bike,global);Evaluate(true);
 assert(!Held(Action::Boost));
 puts("boost binding: saved Shift, unbound/remapped Run, live rebind, menu gate, explicit unbind, controller, weapon mode and on-foot scope PASS");
 struct KeyCase {Action action;const char* ini;unsigned scan;};
 const KeyCase keys[]={
  {Action::Boost,"iKeyBoost",42},{Action::Handbrake,"iKeyHandbrake",56},
  {Action::Horn,"iKeyHorn",19},
  {Action::Lights,"iKeyLights",38},{Action::RadioPower,"iKeyRadioToggle",36},
  {Action::RadioNext,"iKeyRadioNext",37},{Action::LookBack,"iKeyLookBack",46},
  {Action::Ignition,"iKeyIgnition",47},{Action::WeaponToggle,"iKeyWeaponToggle",34},
  {Action::TrimToggle,"iKeyTrimToggle",55},{Action::TrimUp,"iKeyTrimUp",72},
  {Action::TrimDown,"iKeyTrimDown",80},{Action::TrimIn,"iKeyTrimIn",75},
  {Action::TrimOut,"iKeyTrimOut",77},{Action::TrimReset,"iKeyTrimReset",76}
 };
 for(auto mode:{Mode::Riding,Mode::WeaponDrawn})for(auto key:keys){
  bike=Config{};global=Config{};s_now={};
  memset(s_now.keyBinds,0xFF,sizeof(s_now.keyBinds));
  memset(s_now.mouseBinds,0xFF,sizeof(s_now.mouseBinds));
  memset(s_now.padBinds,0xFF,sizeof(s_now.padBinds));
  SetContext(Ride::Hoverbike,mode,bike,global);
  assert(!s_layout.present[(unsigned)Action::Recover]);
  s_now.keys[key.scan]=0x80;Evaluate(true);
  assert(KeyboardHeld(key.action));
  s_now.keys[key.scan]=0;Evaluate(true);assert(!Held(key.action));
  assert(ApplyKey(bike,key.ini,"65",false)&&ApplyKey(global,key.ini,"65",false));
  SetContext(Ride::Hoverbike,mode,bike,global);
  s_now.keys[key.scan]=0x80;Evaluate(true);assert(!KeyboardHeld(key.action));
  s_now.keys[key.scan]=0;s_now.keys[65]=0x80;Evaluate(true);assert(KeyboardHeld(key.action));
  inputOpen=false;Evaluate(true);assert(!Held(key.action));inputOpen=true;
  assert(ApplyKey(bike,key.ini,"0",false)&&ApplyKey(global,key.ini,"0",false));
  SetContext(Ride::Hoverbike,mode,bike,global);Evaluate(true);assert(!KeyboardHeld(key.action));
 }
 struct GameCase {Action action;unsigned control,scan;};
 for(auto mode:{Mode::Riding,Mode::WeaponDrawn}){
  bike=Config{};global=Config{};s_now={};
  memset(s_now.keyBinds,0xFF,sizeof(s_now.keyBinds));
  memset(s_now.mouseBinds,0xFF,sizeof(s_now.mouseBinds));
  const GameCase gameKeys[]={{Action::MoveForward,kForward,17},{Action::MoveBack,kBackward,31},
   {Action::MoveLeft,kLeft,30},{Action::MoveRight,kRight,32},{Action::Jump,kJump,57},
   {Action::Exit,kActivate,18},{Action::Reload,kReadyItem,19},{Action::Map,kMenuMode,15}};
  SetContext(Ride::Hoverbike,mode,bike,global);
  for(auto key:gameKeys){
   s_now.keyBinds[key.control]=key.scan;s_now.keys[key.scan]=0x80;Evaluate(true);
   assert(KeyboardHeld(key.action));
   s_now.keys[key.scan]=0;Evaluate(true);assert(!KeyboardHeld(key.action));
   s_now.keyBinds[key.control]=65;s_now.keys[65]=0x80;Evaluate(true);assert(KeyboardHeld(key.action));
   s_now.keys[65]=0;s_now.keyBinds[key.control]=0xFF;Evaluate(true);assert(!KeyboardHeld(key.action));
  }
  s_now.mouseBinds[kAttack]=0;s_now.mouse[0]=0x80;Evaluate(true);assert(KeyboardHeld(Action::Fire));
  s_now.mouse[0]=0;Evaluate(true);assert(!KeyboardHeld(Action::Fire));
  if(mode==Mode::WeaponDrawn){
   s_now.mouseBinds[kAimBlock]=1;s_now.mouse[1]=0x80;Evaluate(true);assert(KeyboardHeld(Action::Aim));
   s_now.mouse[1]=0;Evaluate(true);assert(!KeyboardHeld(Action::Aim));
  }
 }
 puts("hoverbike keys: 15 dedicated bindings, eight game bindings, fire/aim, both weapon modes, rebind/unbind, recovery exclusion and menu gate PASS");
 for(auto mode:{Mode::Riding,Mode::WeaponDrawn}){
  bike=Config{};global=Config{};s_now={};
  memset(s_now.keyBinds,0xFF,sizeof(s_now.keyBinds));
  memset(s_now.mouseBinds,0xFF,sizeof(s_now.mouseBinds));
  memset(s_now.padBinds,0xFF,sizeof(s_now.padBinds));
  bike.livingMount=bike.horseAppearance=true;
  SetContext(Ride::Horse,mode,bike,global);Evaluate(true);
  bool drawn=mode==Mode::WeaponDrawn;
  unsigned boost=drawn?kPadL3:kPadRB,kick=drawn?kPadRight:kPadL3;
  s_now.pad.buttons=PadMask(boost);Evaluate(true);
  assert(PadHeldAction(Action::Boost)&&Held(Action::Boost)&&!Held(Action::Horn));
  s_now.pad.buttons=0;Evaluate(true);assert(!Held(Action::Boost));
  s_now.pad.buttons=PadMask(kick);Evaluate(true);
  assert(Held(Action::Horn)&&!Held(Action::Boost));
  s_now.pad.buttons=0;Evaluate(true);
  s_now.pad.buttons=PadMask(kPadRB);Evaluate(true);
  assert(Held(Action::Boost)!=drawn&&Held(Action::Fire)==drawn);
  s_now.pad.buttons=0;Evaluate(true);
  unsigned onBoost=0;
  for(unsigned i=0;i<kActionCount;i++)if(s_layout.present[i]&&ResolvePad(s_layout.pad[i],s_now.padBinds)==boost)onBoost++;
  assert(onBoost==1);
 }
 puts("horse pad boost: RB holstered, L3 drawn with the kick on D-pad right, RB fires drawn, one action per button PASS");
}
'''
work = root / 'build/boost-binding'
work.mkdir(parents=True, exist_ok=True)
cpp = work / 'binding.cpp'
cpp.write_text(code)
for name, flags in [('binding', ['-O2']), ('binding-san', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
    exe = work / name
    subprocess.run(['g++', '-std=c++17', *flags, '-I.', '-include', 'tests/msvc_compat.h',
                    str(cpp), 'drivables/ConfigKeys.cpp', '-o', str(exe)], cwd=root, check=True)
    subprocess.run([str(exe)], cwd=root, check=True)
