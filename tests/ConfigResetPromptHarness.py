"""The F10 reset panel: the policy alone, then its wiring on the global settings page."""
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
    return re.sub(r"\s+", "", menu[start:end])

for wiring in ["UInt32SettingsPromptCount(){returnGlobalSelected()?kSettingsPromptCount:kSettingsPromptCount-1;}",
               "shape.prompts=SettingsPromptCount();",
               '{"back","DEL","RESET",!Busy()},',
               "if(!global)prompts[promptCount-1]=prompts[kSettingsPromptCount-1];",
               "case3:if(GlobalSelected())OpenResetPrompt();",
               "case4:RequestClose(via);break;",
               "elseif(s_resetPrompt.open)UpdateResetPromptInput(togglePressed);",
               "DrawResetPrompt(draw,canvas,display);DrawClosePrompt(draw,canvas,display);",
               "focus.closePrompt=s_closePrompt.open||s_resetPrompt.open||s_insanePromptOpen||GarageManage::IsOpen();",
               "s_closePrompt.Reset();s_resetPrompt.Reset();"]:
    assert wiring in flat, wiring
assert "GlobalSelected()&&s_keyCaptureSetting<0&&(KeyPressed(kKeyDelete)||PadButtonPressed(kXboxMask_BACK)))OpenResetPrompt();" in flat
assert block("\t\tvoid OpenResetPrompt()") == "voidOpenResetPrompt(){if(!Busy())s_resetPrompt.Open();}"
settings = block("\t\tvoid ResetAllSettings()")
# every player layer goes back to shipped: global rows through the normal apply, the traffic keys, pad buttons
for step in ["if(Busy()||!s_shippedGlobalKnown)",
             "for(constUserSettings::Key&key:UserSettings::kTrafficKeys)UserSettings::Erase(key.section,key.key);",
             "TravellerSettings::Queue(travellers);",
             "Traffic::SetDensity((UInt32)UserSettings::ReadInt(UserSettings::kTrafficDensity))",
             "JourneyContent::SetEnabled(journeys)",
             "RideControls::ClearUserPadOverrides((RideControls::Ride)ride);",
             "RideControls::SaveUserPadOverrides()",
             "ConfigToGlobalValues(s_shippedGlobal,s_globalPreview);",
             "if(s_vehicleRows[i].global)queued=QueueRowApply(i);"]:
    assert step in settings, step
assert settings.index("UserSettings::Flush()") < settings.index("UserSettings::ReadInt(UserSettings::kTravellersEnabled)")
tips = block("\t\tvoid ResetAllTips()")
assert "Hints::Reset();if(!Hints::Enabled())Hints::SetEnabled(true);" in tips
resolve = block("\t\tvoid ResolveReset(")
assert "if(chosen==ResetPromptPolicy::Choice::Settings)ResetAllSettings();elseif(chosen==ResetPromptPolicy::Choice::Tips)ResetAllTips();" in resolve
update = block("\t\tvoid UpdateResetPromptInput(")
assert "if(back||togglePressed){if(back)ConsumeBack();ResolveReset(ResetPromptPolicy::Choice::Cancel);return;}" in update
project = (root / "DrivablesNVSE.vcxproj").read_text()
assert 'ClCompile Include="drivables\\ConfigResetPrompt.cpp"' in project

fixture = r'''
#include <cassert>
#include <cstdio>
#include "drivables/ResetPromptPolicy.h"
using namespace Drivables::ResetPromptPolicy;
int main()
{
	State s;
	assert(s.Choose(Choice::Settings) == Choice::Count);
	s.Open();
	assert(s.open && s.focus == Choice::Cancel);
	s.Move(1);
	assert(s.focus == Choice::Settings);
	s.Move(-1);
	s.Move(-1);
	assert(s.focus == Choice::Tips);
	s.Move(0);
	assert(s.focus == Choice::Tips);
	assert(s.Choose(Choice::Count) == Choice::Count && s.open);
	assert(s.Choose(Choice::Tips) == Choice::Tips && !s.open);
	assert(s.Choose(Choice::Tips) == Choice::Count);
	s.Open();
	assert(s.Choose(Choice::Cancel) == Choice::Cancel && !s.open);
	s.Open();
	s.Reset();
	assert(!s.open && s.focus == Choice::Cancel);
	puts("reset prompt: opens on cancel, wraps, one choice per open, cancel and reset close it");
	return 0;
}
'''
with TemporaryDirectory() as temp:
    source = Path(temp) / "reset.cpp"
    source.write_text(fixture)
    binary = Path(temp) / "reset"
    subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Werror", "-I", str(root), str(source), "-o", str(binary)], check=True)
    result = subprocess.run([str(binary)], check=True, capture_output=True, text=True)
    print(result.stdout.strip())
print("reset prompt: settings, keys, pad buttons and traffic options back to shipped, tips on and reset PASS")
