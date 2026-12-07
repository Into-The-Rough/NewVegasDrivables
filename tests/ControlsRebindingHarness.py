"""Exercise the Controls cells, device routing and shared keyboard capture without starting the game."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
menu = (root / 'drivables/ConfigMenu.cpp').read_text()


def function(signature):
    start = menu.index(signature)
    brace = menu.index('{', start)
    depth = 1
    for end in range(brace + 1, len(menu)):
        depth += (menu[end] == '{') - (menu[end] == '}')
        if depth == 0:
            return menu[start:end + 1]
    raise ValueError(signature)


settings = re.findall(r'kGlobalKey, &Config::(\w+), "Keys", "(\w+)"', menu)
assert settings and len({member for member, _ in settings}) == len(settings)
program = r'''
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include "tests/msvc_compat.h"
template<size_t N> void strcpy_s(char (&out)[N], const char* s) { std::snprintf(out,N,"%s",s); }
template<size_t N,class... A> void sprintf_s(char (&out)[N], const char* s, A... args) { std::snprintf(out,N,s,args...); }
#include "drivables/ControlsKeysPage.h"
#include "drivables/BoardShortcut.h"
using namespace Drivables;
using namespace RideControls;
using ControlsKeysPage::Cell;
static float mouseX;
namespace Drivables::NativeUI {
  bool Hovered(const Rect&) { return false; }
  bool Clicked(const Rect& r) { return r.Contains(mouseX, 22); }
  ImU32 Hud(float) { return 0; }
  void Highlight(ImDrawList*,const Canvas&,float,float,float,float,bool) {}
  float TextFit(ImDrawList*,const Canvas&,Face,float,float,float,float,ImU32,const char*,Align) { return 0; }
}
void ImDrawList::AddRectFilled(const ImVec2&,const ImVec2&,ImU32,float,ImDrawFlags) {}
namespace Drivables::RideControls {
  unsigned PadRows(Ride ride,PadRow* rows,unsigned capacity) {
    unsigned count=0;
    for(unsigned i=0;i<kActionCount && count<capacity;++i)
      if(PadEligible(ride,(Action)i)) rows[count++]={(Action)i,{},0,false};
    return count;
  }
}
struct Definition { struct { int minimum; } setting; int kind; UInt32 Config::*uintMember; };
using GlobalSettingDef=Definition;
constexpr int kGlobalKey=1,kKeysCategory=0,kSectionSettings=1,kSectionControls=2;
Definition kGlobalSettings[][40]={{''' + ','.join(
    '{{%d},kGlobalKey,&Config::%s}' % (member == 'keyConfigMenu', member) for member, _ in settings
) + '''}};
''' + f'UInt32 kGlobalSettingCounts[]={{{len(settings)}}};\n' + r'''
enum class Via { Keyboard, Mouse, Pad };
constexpr UInt32 kPadRowCapacity=kActionCount,kKeyBackspace=14;
UInt32 s_padRide=(UInt32)Ride::Car,s_padRow=0,s_padView=0,s_section=kSectionControls,s_selectedCategory=0,s_activeSetting=0;
SInt32 s_keyCaptureSetting=-1,s_padCapture=-1,s_dragSetting=-1;
MenuNav::Zone s_zone=MenuNav::Zone::List;
char s_status[128]{};
float s_globalPreview[1][40]{};
BoardShortcut::Capture s_boardCapture;
UInt32 s_toggleKey=0x44;
static int pressed=-1,bound=-1;
static bool back=false,padGlyphs=false;
bool KeyPressed(UInt32 code){return (int)code==pressed;}
bool Nav(MenuNav::Action){return back;}
void ConsumeBack(){}
bool Busy(){return s_keyCaptureSetting>=0 || s_padCapture>=0;}
bool GlobalSelected(){return s_section==kSectionSettings;}
void EnterSection(UInt32 section){s_section=section;}
bool PadGlyphs(){return padGlyphs;}
void BeginPadCapture(UInt32 row){s_padCapture=row;}
void BindPadRow(UInt8 code){bound=code;s_padCapture=-1;}
void RequestClose(Via){}
namespace Hints { bool Enabled(){return true;} void SetEnabled(bool){} void Reset(){} }
namespace Drivables::RideControls { unsigned MenuChord(){return 0;} void ClearUserPadOverrides(Ride){} bool SaveUserPadOverrides(){return true;} }
''' + '\n'.join(function(sig) for sig in (
    'UInt32 CurrentPadRows(', 'SInt32 RideKeyRow(', 'void UnbindSetting(', 'void BeginKeyCapture(',
    'void EditRideBinding(', 'UInt32 ControlsPromptCount()', 'void ControlsPrompt(', 'void UpdateKeyCapture()'
)) + r'''
int main(){
  PadRow rows[kPadRowCapacity]{};
  for (unsigned r=0;r<kRideCount;++r) {
    bool seen[kActionCount]{};
    auto ride=(Ride)r;
    unsigned count=ControlsKeysPage::Rows(ride,rows,kPadRowCapacity);
    for(unsigned i=0;i<count;++i){
      auto action=rows[i].action;
      assert(!seen[(unsigned)action]);
      seen[(unsigned)action]=true;
      assert(ControlsKeysPage::HasPadCell(action)==PadEligible(ride,action));
      if(DefaultKey(action).source==Source::Key && action!=Action::Footwork) assert(RideKeyRow(action)>=0);
    }
    auto riding=DefaultLayout(ride,Mode::Riding),drawn=DefaultLayout(ride,Mode::WeaponDrawn);
    for(unsigned i=0;i<kActionCount;++i) assert(seen[i]==(riding.present[i]||drawn.present[i]));
  }
  unsigned count=CurrentPadRows(rows);
  while(s_padRow<count && rows[s_padRow].action!=Action::Horn) ++s_padRow;
  assert(s_padRow<count);
  auto row=rows[s_padRow];
  auto click=[&](float x){
    mouseX=x;
    return ControlsKeysPage::DrawRow(nullptr,{},0,22,1100,Ride::Car,row,"H",false,false,false);
  };
  assert(click(12)==Cell::Action && click(339)==Cell::Action && click(340)==Cell::Keyboard);
  assert(click(769)==Cell::Keyboard && click(770)==Cell::Pad && click(1100)==Cell::None);
  s_padRide=(UInt32)Ride::OnFoot;
  count=CurrentPadRows(rows);s_padRow=0;
  while(s_padRow<count && rows[s_padRow].action!=Action::UseSkateboard) ++s_padRow;
  assert(s_padRow<count);
  ControlsPrompt(0,Via::Keyboard);assert(s_section==kSectionControls && s_boardCapture.active && s_boardCapture.keyboard);
  s_padCapture=-1;ControlsPrompt(0,Via::Pad);assert(s_boardCapture.active && !s_boardCapture.keyboard);
  s_padCapture=-1;s_padRide=(UInt32)Ride::Car;count=CurrentPadRows(rows);s_padRow=0;
  while(s_padRow<count && rows[s_padRow].action!=Action::Horn) ++s_padRow;
  auto horn=RideKeyRow(Action::Horn);
  assert(kGlobalSettings[0][horn].uintMember==&Config::keyHorn);
  ControlsPrompt(0,Via::Keyboard);
  assert(s_section==kSectionSettings && s_keyCaptureSetting==horn && s_padCapture==-1);
  pressed=35;UpdateKeyCapture();assert(s_keyCaptureSetting==-1 && s_globalPreview[0][horn]==35);
  s_section=kSectionControls;ControlsPrompt(0,Via::Mouse);
  back=true;UpdateKeyCapture();back=false;
  assert(s_keyCaptureSetting==-1 && s_globalPreview[0][horn]==35);
  s_section=kSectionControls;ControlsPrompt(0,Via::Pad);
  assert(s_padCapture==(int)s_padRow && s_section==kSectionControls);s_padCapture=-1;
  ControlsPrompt(1,Via::Pad);
  assert(bound==kPadNone && s_globalPreview[0][horn]==35);bound=-1;
  ControlsPrompt(1,Via::Keyboard);
  assert(s_globalPreview[0][horn]==0 && bound==-1);
  s_section=kSectionControls; EditRideBinding(Action::MoveForward,false,false);
  assert(s_section==kSectionControls && s_keyCaptureSetting==-1 && strstr(s_status,"GAME'S CONTROLS"));
  EditRideBinding(Action::TrimReset,true,false); assert(s_padCapture==-1 && s_keyCaptureSetting==-1);
  EditRideBinding(Action::TrimReset,false,false);
  assert(s_keyCaptureSetting==RideKeyRow(Action::TrimReset));
  for(unsigned row=0;row<kGlobalSettingCounts[kKeysCategory];++row){
    for(int scan=1;scan<256;++scan){
      s_globalPreview[kKeysCategory][row]=35;
      BeginKeyCapture(row);
      pressed=scan;
      back=scan==1;
      UpdateKeyCapture();
      unsigned expected=scan;
      if(back) expected=35;
      if(scan==kKeyBackspace) expected=kGlobalSettings[kKeysCategory][row].setting.minimum ? 35 : 0;
      assert(s_keyCaptureSetting==-1 && s_globalPreview[kKeysCategory][row]==expected);
    }
  }
}
'''
with tempfile.TemporaryDirectory() as directory:
    cpp = Path(directory) / 'controls.cpp'
    cpp.write_text(program)
    exe = cpp.with_suffix('')
    subprocess.run(['g++', '-std=c++17', '-O1', '-I', str(root), str(cpp), str(root/'drivables/BoardShortcut.cpp'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('PASS controls row hit targets, keyboard/pad capture, cancel, unbind and ride coverage')
