"""Drive the F10 close prompt: the policy alone, then the production close, apply and discard paths with stubbed rows."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
menu = (root / "drivables/ConfigMenu.cpp").read_text()
flat = re.sub(r"\s+", "", menu)

def block(signature):
    start = menu.index(signature)
    end = menu.index("{", start) + 1
    depth = 1
    while depth:
        depth += (menu[end] == "{") - (menu[end] == "}")
        end += 1
    return menu[start:end]

# every close the player asks for goes through the prompt, forced closes stay direct
for wiring in ["if(togglePressed){RequestClose(Via::Shortcut);return;}",
               "elseRequestClose(Via::Shortcut);return;",
               "caseGaragePage::Action::Close:RequestClose(Via::Mouse);break;",
               "if(index+1==ControlsPromptCount()){RequestClose(via);return;}",
               "case4:RequestClose(via);break;",
               "if(clicked==4)RequestClose(Via::Mouse);",
               "case5:RequestClose(Via::Mouse);break;",
               "case1:RequestClose(Via::Mouse);break;",
               "if(togglePressed)RequestClose(Via::Shortcut);elseif(back){ConsumeBack();ShowroomPage::Close();}",
               "ConsumeBack();RequestClose(Via::Shortcut);",
               "if(s_closePrompt.Active())UpdateClosePromptInput(togglePressed);elseif(s_resetPrompt.open)UpdateResetPromptInput(togglePressed);elseif(s_choiceOpen)UpdateChoiceInput(input,togglePressed);",
               "boolmodal=s_horseNameOpen||ShowroomPage::IsOpen()||s_closePrompt.open||s_resetPrompt.open||s_insanePromptOpen||GarageManage::IsOpen();",
               "DrawShowroomPage(draw,canvas,display,fade);DrawInsanePrompt(draw,canvas,display);DrawGarageManage(draw,canvas,display);DrawResetPrompt(draw,canvas,display);DrawClosePrompt(draw,canvas,display);",
               "DrawRaceSetup(draw,canvas,display);DrawClosePrompt(draw,canvas,display);",
               "StepCloseApply();if(!s_applyPending)return;",
               "voidClose(){s_closePrompt.Reset();"]:
    assert wiring in flat, wiring
assert "SetLive(!modal&&!Busy());if(s_vehicleRows.empty())" in flat
assert "SetLive(" not in block("void DrawHeader("), "header must inherit the modal input gate"

start = menu.index("\t\tenum class Via : UInt8")
end = menu.index("\t\tvoid SettingsPrompt(")
assert "CloseVia(" not in menu[:start] + menu[end:], "a player close skips the prompt"
assert flat.count("RequestClose(") == 11
# rows that share a profile take a save unless they were edited apart from it
loop = re.sub(r"\s+", "", menu[menu.index("for (UInt32 index = 0; index < s_vehicleRows.size(); index++) {\n\t\t\tVehicleRow& row = s_vehicleRows[index];\n\t\t\tif (row.formID != formID) continue;"):])
loop = loop[:loop.index("strncpy_s(s_status,ProfileSaveStatus(")]
assert "editedAfterQueue=ValuesDiffer(row.draft,config)&&ValuesDiffer(row.draft,row.authored);" in loop and "break;" not in loop
apply = re.sub(r"\s+", "", block("\t\tvoid ApplyCurrent()"))
assert apply == "voidApplyCurrent(){StoreCurrentDraft();QueueRowApply(s_selectedVehicle);}"

production = menu[start:end]

fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "drivables/ClosePromptPolicy.h"
using namespace Drivables;
using UInt8 = unsigned char; using UInt32 = unsigned;
#define _TRUNCATE ((size_t)-1)
template <size_t N> void strncpy_s(char (&d)[N], const char* s, size_t) { snprintf(d, N, "%s", s); }
template <size_t N> void strcpy_s(char (&d)[N], const char* s) { snprintf(d, N, "%s", s); }
struct ImDrawList {}; struct ImVec2 {}; struct Canvas {};
namespace MenuNav {
 enum class Action { Accept, Back };
 struct Binding { UInt8 key; };
 const Binding& Bound(Action) { static Binding enter{ 0x1C }; return enter; }
}
struct NavFrame { int horizontal = 0; bool accept = false, back = false, pad = false;
 int Horizontal() const { return horizontal; } bool FromPad(MenuNav::Action) const { return pad; } } s_nav;
bool Nav(MenuNav::Action action) { return action == MenuNav::Action::Back ? s_nav.back : s_nav.accept; }
unsigned consumed = 0, closes = 0, stored = 0;
void ConsumeBack() { ++consumed; }
bool s_blockMouseRelease = false, s_blockPadRelease = false, s_quietClose = false, s_tuningOpen = false;
UInt8 s_blockKeyRelease = 0;
char s_status[96] = {};
ClosePromptPolicy::State s_closePrompt;
void Close() { ++closes; s_closePrompt.Reset(); }
struct Row { bool global = false, modified = false, fails = false, refuses = false; };
std::vector<Row> s_vehicleRows;
struct Race { unsigned value = 0; } s_racePreview, s_raceSaved, s_pendingRace;
bool raceFails = false;
bool s_applyPending = false, s_raceApplyPending = false;
UInt32 s_pendingRow = 0;
std::vector<int> order;
bool RowModified(const Row& row) { return row.modified; }
bool RaceModified() { return s_racePreview.value != s_raceSaved.value; }
void StoreCurrentDraft() { ++stored; }
bool UnappliedChanges() { StoreCurrentDraft(); for (auto& r : s_vehicleRows) if (r.modified) return true; return RaceModified(); }
bool QueueRowApply(UInt32 index)
{
 if (s_vehicleRows[index].refuses) { strncpy_s(s_status, "MASS TOO LOW", _TRUNCATE); return false; }
 s_pendingRow = index; s_applyPending = true; strncpy_s(s_status, "SAVING...", _TRUNCATE); return true;
}
enum { kSectionGarage, kSectionSettings, kSectionRacing };
UInt32 shown = 99, selected = 99;
void ShowSection(UInt32 section) { shown = section; s_status[0] = 0; s_tuningOpen = false; }
void SelectVehicle(UInt32 index) { selected = index; }
namespace ConfigClosePrompt {
 ClosePromptPolicy::Choice click = ClosePromptPolicy::Choice::Count;
 ClosePromptPolicy::Choice Draw(ImDrawList*, const Canvas&, const ImVec2&, ClosePromptPolicy::Choice) { return click; }
}
'''

tests = r'''
//ProcessPending's apply step: a save clears its change unless the row is set to fail, the global save rebuilds every row
void Frame()
{
 StepCloseApply();
 if (s_raceApplyPending) {
  order.push_back(-1); s_raceApplyPending = false;
  if (raceFails) strncpy_s(s_status, "SAVE FAILED - SEE DRIVABLES LOG", _TRUNCATE); else s_raceSaved = s_racePreview;
  return;
 }
 if (!s_applyPending) return;
 s_applyPending = false; order.push_back((int)s_pendingRow);
 Row& row = s_vehicleRows[s_pendingRow];
 if (row.fails) { strncpy_s(s_status, "SAVE FAILED - SEE DRIVABLES LOG", _TRUNCATE); return; }
 if (row.global) for (auto& r : s_vehicleRows) r.modified = false; else row.modified = false;
}
void Reset(std::vector<Row> rows, bool race)
{
 s_vehicleRows = rows; s_racePreview.value = race; s_raceSaved.value = 0; raceFails = false;
 s_closePrompt.Reset(); s_applyPending = s_raceApplyPending = false; order.clear(); closes = 0;
 s_blockMouseRelease = s_blockPadRelease = s_quietClose = false; s_blockKeyRelease = 0; s_nav = {};
 shown = selected = 99; s_status[0] = 0;
}
int main()
{
 using namespace ClosePromptPolicy;
 State p;
 assert(p.Request(false) == Outcome::Close && !p.open);
 assert(p.Request(true) == Outcome::Prompt && p.open && p.focus == Choice::Apply);
 p.Move(-1); assert(p.focus == Choice::Cancel); p.Move(1); p.Move(1); assert(p.focus == Choice::Discard); p.Move(0);
 assert(p.Request(true) == Outcome::Stay && !p.open);
 assert(p.Choose(Choice::Apply) == Outcome::None && p.Applied(false) == Outcome::None);
 p.Request(true); assert(p.Choose(Choice::Count) == Outcome::None && p.open);
 assert(p.Choose(Choice::Cancel) == Outcome::Stay && !p.Active());
 p.Request(true); assert(p.Choose(Choice::Discard) == Outcome::Close && !p.Active());
 p.Request(true); assert(p.Choose(Choice::Apply) == Outcome::Apply && p.applying && !p.open && p.Active());
 assert(p.Request(true) == Outcome::None && p.Request(false) == Outcome::None);
 assert(p.Applied(true) == Outcome::Stay && !p.Active());
 p.Request(true); p.Choose(Choice::Apply); assert(p.Applied(false) == Outcome::Close);

 //nothing unapplied closes at once, holding back the closing press
 Reset({ {true}, {}, {} }, false);
 RequestClose(Via::Mouse); assert(closes == 1 && s_blockMouseRelease && !s_closePrompt.open);
 //unapplied: the prompt asks, back and the menu key cancel it without closing
 Reset({ {true, true}, {} }, false);
 RequestClose(Via::Shortcut); assert(!closes && s_closePrompt.open);
 s_nav.back = true; UpdateClosePromptInput(false); assert(!closes && !s_closePrompt.open && consumed == 1);
 s_nav = {}; RequestClose(Via::Shortcut); UpdateClosePromptInput(true); assert(!closes && !s_closePrompt.open && consumed == 1);
 //discard from the keyboard closes and keeps Enter from the game
 RequestClose(Via::Shortcut); s_nav.horizontal = 1; UpdateClosePromptInput(false);
 assert(s_closePrompt.focus == Choice::Discard && !closes);
 s_nav = {}; s_nav.accept = true; UpdateClosePromptInput(false);
 assert(closes == 1 && s_blockKeyRelease == 0x1C && order.empty());
 //a click on a button resolves as the mouse
 Reset({ {true, true} }, false); RequestClose(Via::Shortcut);
 ConfigClosePrompt::click = Choice::Discard; DrawClosePrompt(nullptr, Canvas{}, ImVec2{});
 ConfigClosePrompt::click = Choice::Count;
 assert(closes == 1 && s_blockMouseRelease);
 //apply saves race settings, then garage rows, then the global row last, one a frame, then closes quietly
 Reset({ {true, true}, {false, false}, {false, true}, {false, true} }, true);
 RequestClose(Via::Shortcut); s_nav.accept = true; s_nav.pad = true; UpdateClosePromptInput(false);
 assert(s_closePrompt.applying && !closes);
 s_nav = {}; s_nav.back = true; UpdateClosePromptInput(false); assert(s_closePrompt.applying && consumed == 1);
 for (int i = 0; i < 10 && !closes; i++) Frame();
 assert((order == std::vector<int>{ -1, 2, 3, 0 }) && closes == 1 && s_blockPadRelease && s_quietClose);
 //a failed save stops the close on that row with its message
 Reset({ {true, true}, {false, true, true}, {false, true} }, false);
 RequestClose(Via::Shortcut); s_nav.accept = true; UpdateClosePromptInput(false);
 for (int i = 0; i < 10; i++) Frame();
 assert((order == std::vector<int>{ 1 }) && !closes && !s_closePrompt.Active());
 assert(shown == kSectionGarage && selected == 1 && s_tuningOpen && !strcmp(s_status, "SAVE FAILED - SEE DRIVABLES LOG"));
 assert(s_vehicleRows[0].modified && s_vehicleRows[2].modified);
 //a refused candidate stops before any save and shows its reason
 Reset({ {true, true}, {false, true, false, true} }, false);
 RequestClose(Via::Shortcut); s_nav.accept = true; UpdateClosePromptInput(false); Frame();
 assert(order.empty() && !closes && !s_closePrompt.Active() && shown == kSectionGarage && !strcmp(s_status, "MASS TOO LOW"));
 //the global row failing keeps the settings page up
 Reset({ {true, true, true} }, false);
 RequestClose(Via::Shortcut); s_nav.accept = true; UpdateClosePromptInput(false);
 for (int i = 0; i < 5; i++) Frame();
 assert((order == std::vector<int>{ 0 }) && !closes && shown == kSectionSettings);
 //a race save failure keeps the racing page up
 Reset({ {true} }, true); raceFails = true;
 RequestClose(Via::Shortcut); s_nav.accept = true; UpdateClosePromptInput(false);
 for (int i = 0; i < 5; i++) Frame();
 assert((order == std::vector<int>{ -1 }) && !closes && shown == kSectionRacing);
 //a forced close drops the prompt and any close in flight
 Reset({ {true, true} }, false); RequestClose(Via::Shortcut); Close(); assert(!s_closePrompt.Active());
 puts("close prompt: policy, direct close, cancel by back and menu key, discard by key and click, ordered apply, stops on failure PASS");
}
'''

with TemporaryDirectory() as temp:
    cpp = Path(temp) / "close-prompt.cpp"
    cpp.write_text(fixture + production + tests)
    exe = Path(temp) / "close-prompt"
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-fsanitize=address,undefined", "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
