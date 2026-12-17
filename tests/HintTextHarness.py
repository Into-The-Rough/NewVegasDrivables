"""Exercise production HUD and Tips formatting with remapped and unbound inputs."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
hints = (root / 'drivables/Hints.cpp').read_text()
controls = (root / 'drivables/RideControls.cpp').read_text()
parts = (root / 'drivables/HungParts.cpp').read_text()


def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


code = r'''
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include "drivables/Hints.h"
#include "drivables/HintsPolicy.h"
#include "drivables/MountNoun.h"
using UInt8 = uint8_t;
using UInt32 = uint32_t;
constexpr size_t _TRUNCATE = size_t(-1);
constexpr unsigned MAX_CONTROL_BIND = 28;
template<size_t N> void strcpy_s(char (&out)[N], const char* text) {
 assert(strlen(text)<N); strcpy(out,text);
}
template<size_t N> void strncpy_s(char (&out)[N], const char* text, size_t) {
 snprintf(out,N,"%s",text);
}
void strncpy_s(char* out,size_t size,const char* text,size_t) {snprintf(out,size,"%s",text);}
struct OSInputGlobals {
 uint8_t keyBinds[28],mouseBinds[28],controllerBinds[28];
 static OSInputGlobals* GetSingleton();
};
OSInputGlobals input;
OSInputGlobals* OSInputGlobals::GetSingleton(){return &input;}
namespace Drivables::ConfigMenu { unsigned ToggleKey(){return 68;} }
namespace Drivables::RideControls {
Binding keys[kActionCount];
Binding KeyBinding(Action action){return action<Action::Count?keys[(unsigned)action]:Binding{};}
Mode s_mode;
Ride s_ride = Ride::Car;
uint64_t s_absent;
bool custom;
Layout s_layout, s_kitLayout;
Layout BuildLayout(Ride ride,Mode mode){
 Layout layout=DefaultLayout(ride,mode);
 if(custom && ride==Ride::Car && mode==Mode::WeaponDrawn) {
  Put(layout,Action::Fire,PadButton(kPadLB));
  Put(layout,Action::Aim,PadButton(kPadRB));
 }
 return layout;
}
bool PadUsedLast(){return true;}
bool mouseAim;
uint8_t heldButton;
bool ControlKeyHeld(unsigned control){return control==kAimBlock && mouseAim;}
bool PadHeldAction(Action action){return heldButton==ActionPadCode(s_layout,action,input.controllerBinds) && s_layout.present[(unsigned)action];}
'''
for marker in ['static Layout RideLayout(', 'uint8_t PadCode(', 'uint8_t KitPadCode(', 'void TipPadCodes(']:
    code += block(controls, marker) + '\n'
code += r'''
}
namespace Drivables::HungParts {
UInt32 GetPlayerVehicle(){return 1;}
bool Armed(UInt32){return true;}
''' + block(parts,'bool FreeLook(') + r'''
}
namespace Drivables::Hints {
using namespace HintsPolicy;
static Ride s_ride = Ride::OnFoot;
static char s_mountNoun[24] = "horse", s_mountHorn[24] = "";
static uint8_t s_mountAbilities = 0;
static void ScanName(UInt32 scan,char (&out)[48]) {
 if(scan)snprintf(out,sizeof out,"KEY %u",scan);else strcpy_s(out,"UNBOUND");
}
'''
for marker in ['static void MouseName(', 'static void BoundControl(', 'static bool Label(', 'static bool Format(', 'static uint64_t KitBindingsAvailable(', 'static bool Build(', 'unsigned TipsFor(', 'void TipText(']:
    code += block(hints, marker) + '\n'
code += r'''
}
using namespace Drivables;
using namespace HintsPolicy;
namespace RC = RideControls;
std::string Flatten(const Hints::Card& card) {
 std::string text;
 for(unsigned i=0;i<card.count;i++) {
  if(card.segments[i].key)text+='[';
  text+=card.segments[i].text;
  if(card.segments[i].key)text+=']';
 }
 return text;
}
int main(){
 memset(input.keyBinds,0xFF,sizeof input.keyBinds);
 memset(input.mouseBinds,0xFF,sizeof input.mouseBinds);
 memset(input.controllerBinds,0xFF,sizeof input.controllerBinds);
 for(unsigned i=0;i<28;i++)input.keyBinds[i]=uint8_t(30+i);
 input.controllerBinds[RC::kActivate]=RC::kPadY;
 input.controllerBinds[RC::kJump]=RC::kPadA;
 input.controllerBinds[RC::kAttack]=RC::kPadRT;
 input.controllerBinds[RC::kAimBlock]=RC::kPadLT;
 input.controllerBinds[RC::kReadyItem]=RC::kPadX;
 input.controllerBinds[RC::kCrouch]=RC::kPadL3;
 input.controllerBinds[RC::kTogglePOV]=RC::kPadLB;
 input.controllerBinds[RC::kMenuMode]=RC::kPadB;
 for(unsigned i=0;i<RC::kActionCount;i++)RC::keys[i]=RC::DefaultKey((Action)i);
 char tip[512];
 Hints::s_ride=Ride::Car;
 for(bool remap : {false,true}) {
  RC::custom=remap;
  for(auto mode : {RC::Mode::Riding,RC::Mode::WeaponDrawn}) {
   RC::s_mode=mode;
   RC::s_layout=RC::RideLayout();
   RC::heldButton=RC::kPadLT;
   assert(!HungParts::FreeLook(1));
   RC::mouseAim=true;
   assert(HungParts::FreeLook(1) && !HungParts::FreeLook(2));
   RC::mouseAim=false;
   RC::heldButton=remap?RC::kPadRB:RC::kPadLB;
   assert(HungParts::FreeLook(1)==(mode==RC::Mode::WeaponDrawn));
   for(const char* id : {"kit.guns","kit.flames","kit.cannon"}) {
    int i=Find(id);
    Frame frame{};
    frame.ride=Ride::Car;
    frame.states=Bit(kHints[i].state);
    frame.pad=true;
    frame.kitAvailable=Hints::KitBindingsAvailable();
    Runtime runtime{};
    Hints::Card card;
    assert(Eligible(runtime,Progress{},Settings{},frame,i));
    assert(Hints::Build(i,1,false,card));
    auto text=Flatten(card);
    assert(text.find("[X]")!=std::string::npos);
    assert(text.find(remap?"[LB]":"[RB]")!=std::string::npos);
    if(strcmp(id,"kit.flames")) assert(text.find(remap?"Hold [RB]":"Hold [LB]")!=std::string::npos);
    input.controllerBinds[RC::kReadyItem]=0xFF;
    frame.kitAvailable=Hints::KitBindingsAvailable();
    assert(!Available(runtime,frame,i) && !Hints::Build(i,1,false,card));
    input.controllerBinds[RC::kReadyItem]=RC::kPadX;
   }
  }
 }
 RC::custom=false;
 Hints::s_ride=Ride::OnFoot;
 Hints::TipText(Find("foot.stimpak"),Ride::OnFoot,tip,sizeof tip,true);
 assert(strstr(tip,"[Y]") && !strstr(tip,"KEY "));
 Hints::TipText(Find("car.service"),Ride::Car,tip,sizeof tip,true);
 assert(strstr(tip,"[Y]") && !strstr(tip,"KEY "));
 Hints::TipText(Find("plane.look.boarding"),Ride::Plane,tip,sizeof tip,true);
 assert(strstr(tip,"right stick") && !strstr(tip,"KEY ") && !strstr(tip,"UNBOUND"));
 unsigned cockpit=Find("plane.look.cockpit");
 uint8_t savedAim=input.keyBinds[RC::kAimBlock];
 input.keyBinds[RC::kAimBlock]=61;
 Hints::TipText(cockpit,Ride::Plane,tip,sizeof tip,false);
 assert(strstr(tip,"Hold [KEY 61]") && strstr(tip,"move the mouse"));
 input.keyBinds[RC::kAimBlock]=0xFF;input.mouseBinds[RC::kAimBlock]=1;
 Hints::TipText(cockpit,Ride::Plane,tip,sizeof tip,false);
 assert(strstr(tip,"Hold [RMB]") && strstr(tip,"cockpit"));
 Hints::TipText(cockpit,Ride::Plane,tip,sizeof tip,true);
 assert(strstr(tip,"right stick") && strstr(tip,"cockpit") && !strstr(tip,"RMB") && !strstr(tip,"UNBOUND"));
 input.keyBinds[RC::kAimBlock]=savedAim;input.mouseBinds[RC::kAimBlock]=0xFF;
 Hints::TipText(Find("vb.gun"),Ride::Vertibird,tip,sizeof tip,true);
 assert(strstr(tip,"[RT]"));
 Hints::TipText(Find("vb.gun"),Ride::Vertibird,tip,sizeof tip,false);
 assert(strstr(tip,"[KEY 34]"));
 input.keyBinds[RC::kAttack]=0xFF;input.mouseBinds[RC::kAttack]=0;
 Hints::TipText(Find("vb.gun"),Ride::Vertibird,tip,sizeof tip,false);
 assert(strstr(tip,"[LMB]"));
 Hints::TipText(Find("any.recover"),Ride::Car,tip,sizeof tip,true);
 assert(strstr(tip,"Hold [BACK]") && !strstr(tip,"Hold Hold"));
 Hints::TipText(Find("any.fire"),Ride::Car,tip,sizeof tip,true);
 assert(strstr(tip,"Hold [X]"));
 Hints::TipText(Find("loader.boom"),Ride::Industrial,tip,sizeof tip,true);
 assert(strstr(tip,"[LEFT STICK LEFT]") && strstr(tip,"[LEFT STICK RIGHT]"));
 {
  uint8_t codes[RC::kActionCount]={};
  RC::TipPadCodes(Ride::Car,codes);
  codes[(unsigned)Action::WeaponToggle]=RC::kPadX;
  codes[(unsigned)Action::Fire]=RC::kPadY;
  Hints::Card card;
  assert(Hints::Format(Find("kit.flames"),Ride::Car,true,codes,"mount",card));
  auto text=Flatten(card);
  assert(text.find("[X]")!=std::string::npos && text.find("hold [Y]")!=std::string::npos);
 }
 Hints::TipText(Find("bike.sprint"),Ride::Bicycle,tip,sizeof tip,true);
 assert(strstr(tip,"[RB]"));
 Hints::TipText(Find("any.recover"),Ride::Hoverbike,tip,sizeof tip,true);
 assert(strstr(tip,"No controller binding.") && strstr(tip,"[UNBOUND]") && !strstr(tip,"KEY "));
 input.controllerBinds[RC::kActivate]=0xFF;
 Hints::TipText(Find("foot.stimpak"),Ride::OnFoot,tip,sizeof tip,true);
 assert(strstr(tip,"No controller binding.") && !strstr(tip,"KEY "));
 input.controllerBinds[RC::kActivate]=RC::kPadY;
 unsigned commands=Find("horse.commands");
 Hints::TipText(commands,Ride::OnFoot,tip,sizeof tip,false);
 assert(!strcmp(tip,"Tap [KEY 35] to ride your mount. Hold [KEY 35] for commands."));
 Hints::TipText(commands,Ride::OnFoot,tip,sizeof tip,true);
 assert(!strcmp(tip,"Tap [Y] to ride your mount. Hold [Y] for commands."));
 Hints::s_ride=Ride::Horse;strcpy_s(Hints::s_mountNoun,"brahmin");
 auto offered=[](const char* id){
  unsigned list[kHintCount];
  unsigned n=Hints::TipsFor(Ride::Horse,list,kHintCount);
  for(unsigned i=0;i<n;i++) if(int(list[i])==Find(id))return true;
  return false;
 };
 Hints::s_mountAbilities=kNeedHornClip|kNeedBond;
 strcpy_s(Hints::s_mountHorn,"Moo");
 assert(offered("mount.horn") && offered("mount.bond"));
 for(auto id:{"horse.jump","horse.gait","horse.pace","horse.pat","horse.rear","horse.kick","horse.bond"})assert(!offered(id));
 Hints::TipText(Find("mount.horn"),Ride::Horse,tip,sizeof tip,false);
 assert(strstr(tip,"Moo"));
 Hints::s_mountAbilities|=kNeedJump;
 assert(offered("horse.jump") && !offered("horse.kick"));
 strcpy_s(Hints::s_mountHorn,"Head butt");
 Hints::TipText(Find("mount.horn"),Ride::Horse,tip,sizeof tip,true);
 assert(strstr(tip,"Head butt"));
 Hints::s_mountAbilities=kNeedCare|kNeedKick|kNeedRear|kNeedJump|kNeedGaitLadder|kNeedBond;
 assert(offered("horse.kick") && offered("horse.pat") && offered("horse.bond") && offered("horse.gait"));
 assert(!offered("mount.horn") && !offered("mount.bond"));
 Hints::TipText(commands,Ride::OnFoot,tip,sizeof tip,true);
 assert(!strcmp(tip,"Tap [Y] to ride your brahmin. Hold [Y] for commands."));
 Hints::s_ride=Ride::OnFoot;
 input.keyBinds[RC::kActivate]=0x12;input.controllerBinds[RC::kActivate]=RC::kPadA;
 Hints::TipText(commands,Ride::OnFoot,tip,sizeof tip,false);
 assert(strstr(tip,"Tap [KEY 18]") && strstr(tip,"Hold [KEY 18]"));
 Hints::TipText(commands,Ride::OnFoot,tip,sizeof tip,true);
 assert(strstr(tip,"Tap [A]") && strstr(tip,"Hold [A]"));
 RC::keys[(unsigned)Action::Exit]=RC::FromKey(0x21);
 Hints::TipText(commands,Ride::OnFoot,tip,sizeof tip,false);
 assert(strstr(tip,"[KEY 18]") && !strstr(tip,"KEY 33")); //the ride's exit key never stands in for activate
 RC::keys[(unsigned)Action::Exit]=RC::DefaultKey(Action::Exit);
 input.keyBinds[RC::kActivate]=0xFF;input.mouseBinds[RC::kActivate]=2;
 Hints::TipText(commands,Ride::OnFoot,tip,sizeof tip,false);
 assert(strstr(tip,"Tap [MMB]"));
 input.mouseBinds[RC::kActivate]=0xFF;
 Hints::TipText(commands,Ride::OnFoot,tip,sizeof tip,false);
 assert(strstr(tip,"No keyboard/mouse binding.") && strstr(tip,"[UNBOUND]"));
 input.controllerBinds[RC::kActivate]=0xFF;
 Hints::TipText(commands,Ride::OnFoot,tip,sizeof tip,true);
 assert(strstr(tip,"No controller binding."));
 input.keyBinds[RC::kActivate]=35;input.controllerBinds[RC::kActivate]=RC::kPadY;
 for(unsigned i=0;i<kHintCount;i++) {
  const Hint& hint=kHints[i];
  Ride ride=hint.scope<RC::kRideCount?(Ride)hint.scope:hint.scope==kAircraft?Ride::Plane:hint.scope==kRacing?Ride::Bicycle:Ride::Car;
  Ride context=hint.state==State::AfterRide?Ride::OnFoot:ride;
  for(bool pad:{false,true}) {
   uint8_t codes[RC::kActionCount]={};
   if(pad)RC::TipPadCodes(context,codes);
   Hints::Card card;
   assert(Hints::Format(i,context,pad,codes,"mount",card));
   Hints::Card mount;
   assert(Hints::Format(i,context,pad,codes,"brahmin",mount));
   std::string named=Flatten(mount);
   assert(named.find('{')==std::string::npos);
   if(strstr(hint.text,"{mount}"))assert(named.find("brahmin")!=std::string::npos);
   if(strstr(hint.text,"{@Horn}")&&context==Ride::Horse){
    Hints::Card horn;
    assert(Hints::Format(i,context,pad,codes,"bighorner",horn,"Head butt"));
    assert(Flatten(horn).find("Head butt")!=std::string::npos&&Flatten(mount).find("Kick or call")!=std::string::npos);
   }
   assert(card.count<=Hints::Card::kSegments);
   std::string rendered=Flatten(card);
   assert(rendered.find('{')==std::string::npos);
   assert(!pad || rendered.find("KEY ")==std::string::npos);
   if(!card.available)rendered=(pad?"No controller binding. ":"No keyboard/mouse binding. ")+rendered;
   assert(rendered.size()<sizeof tip);
   Hints::TipText(i,ride,tip,sizeof tip,pad);
   assert(rendered==tip);
  }
 }
 printf("PASS %u HUD/Tips formats, remaps, cockpit keyboard/controller variants, directions, hold and unbound labels\n",2*kHintCount);
}
'''
with tempfile.TemporaryDirectory(prefix='drivables-hint-text-') as temporary:
    source = Path(temporary) / 'main.cpp'
    binary = Path(temporary) / 'check'
    source.write_text(code)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-I', str(root), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
