"""Exercise the console setter and saved ownership adapter against the real policy."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def function(path, signature):
    source = (ROOT / path).read_text()
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end] + '\n'


fixture = r'''
#include "drivables/HorseOwnershipPolicy.h"
#include "drivables/HorseAffinity.h"
#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct ParamInfo; struct Script; struct ScriptLocals;
struct TESObjectREFR {
 unsigned refID = 0;
 bool actor = true, horse = true, deleted = false, disabled = false, dead = false;
 bool IsActor() const { return actor; }
 bool IsDeleted() const { return deleted; }
 bool GetDisabled() const { return disabled; }
 bool GetDead() const { return dead; }
};
using Actor = TESObjectREFR;
std::map<unsigned, TESObjectREFR> forms;
constexpr unsigned kVehicleHorse = 7;
unsigned VehicleTypeForRef(unsigned id) { return forms.count(id) && forms.at(id).horse ? kVehicleHorse : 0; }
bool consoleVisible = true, consoleAvailable = true, extractOkay = true;
float requested = 0;
std::function<void()> onExtract, onPrint;
std::vector<std::string> output;
bool ConsoleVisible() { return consoleVisible; }
struct ConsoleManager {} console;
template<class T> T CdeclCall(unsigned address, bool create) {
 assert(address == 0x71B160 && !create);
 return consoleAvailable ? &console : nullptr;
}
void ThisCall(unsigned address, ConsoleManager* target, const char* format, va_list args) {
 assert(address == 0x71D0A0 && target == &console);
 char text[256]; vsnprintf(text, sizeof(text), format, args); output.emplace_back(text);
 if (onPrint) onPrint();
}
void Log(const char*, ...) {}
'''
sdk = (ROOT / 'nvse/CommandTable.h').read_text()
fixture += '\n'.join(line for line in sdk.splitlines() if line.startswith(
    ('#define COMMAND_ARGS\t', '#define EXTRACT_ARGS_EX\t'))) + '\n'
fixture += r'''
struct NVSEScriptInterface {
 bool ExtractArgsEx(ParamInfo*, UInt8*, UInt32*, Script*, ScriptLocals*, float* value) {
  if (onExtract) onExtract();
  *value = requested; return extractOkay;
 }
} script;
auto* s_script = &script;
namespace Drivables::HorseOwnership {
HorseOwnershipPolicy::State s_state;
TESObjectREFR* ResolveHorse(unsigned id) {
 auto i = forms.find(id);
 return i != forms.end() && i->second.actor && i->second.horse ? &i->second : nullptr;
}
'''
production = function('drivables/HorseOwnership.cpp', 'bool SetBondForDebug(')
production += function('drivables/HorseOwnership.cpp', 'HorseAffinity::View AffinityView(')
production += r'''
}
namespace Drivables::HorseAffinity {
bool SetForDebug(unsigned horse, float percent) { return HorseOwnership::SetBondForDebug(horse, percent); }
View Get(unsigned horse) { return HorseOwnership::AffinityView(horse); }
}
namespace Drivables {
'''
for name in ('static UInt32 ActorID(', 'static UInt32 HorseID(', 'static void AffinityConsole(',
             'bool Cmd_DrvSetHorseBond_Execute('):
    production += function('commands/ModderCommands.cpp', name)

tests = r'''
}
using namespace Drivables;
using namespace HorseAffinityPolicy;
using HorseOwnership::s_state;
unsigned checks = 0;
void Check(bool value) { ++checks; assert(value); }
struct Wire {
 std::vector<std::uint8_t> bytes; size_t cursor = 0;
 void Write8(std::uint8_t v) { bytes.push_back(v); }
 void Write32(std::uint32_t v) { for (unsigned n=0;n<4;++n) Write8(v>>(n*8)); }
 std::uint8_t Read8() { return bytes.at(cursor++); }
 std::uint32_t Read32() { std::uint32_t v=0; for(unsigned n=0;n<4;++n)v|=std::uint32_t(Read8())<<(n*8); return v; }
 bool ResolveRefID(std::uint32_t id, std::uint32_t& out) { out=id+10; return true; }
};
Wire Save() { Wire wire; HorseOwnershipPolicy::WriteRecordBody(wire,s_state); return wire; }
double Set(TESObjectREFR* ref, float value) {
 requested=value; double result=-1;
 Check(Cmd_DrvSetHorseBond_Execute(nullptr,nullptr,ref,nullptr,nullptr,nullptr,&result,nullptr));
 return result;
}
int main() {
 forms[1].refID=1; forms[2].refID=2; forms[3].refID=3;
 s_state.RegisterStable(1,0,HorseOwnershipPolicy::kOwned);
 s_state.RegisterStable(2,0,HorseOwnershipPolicy::kOwned);
 s_state.SetActiveHorse(2);
 s_state.SetCustomName(1,"Dusty");
 s_state.SetCommand(1,HorseOwnershipPolicy::kCommandWait);
 s_state.AdvanceClock(100*kSecond);
 auto entry=*s_state.Find(1);
 entry.affinity.rewardAt=200*kSecond; entry.affinity.socialAt=130*kSecond;
 entry.affinity.recoveryAt=1000*kSecond; entry.affinity.progress=123456;
 Check(s_state.SetAffinity(1,entry.experience,entry.affinity));
 for(float percent : {0.f,10.f,25.f,50.f,80.f,100.f,49.f,24.99f}) {
  Check(Set(&forms[1],percent)==1);
  auto* changed=s_state.Find(1);
  Check(changed->experience.bond==unsigned(std::lround(double(percent)*100)));
  Check(changed->affinity.stage==StageAt(changed->experience.bond));
  Check(changed->affinity.progress==0 && Valid(changed->experience,changed->affinity,s_state.Clock()));
  Check(changed->affinity.rewardAt==200*kSecond && changed->affinity.socialAt==130*kSecond
   && changed->affinity.recoveryAt==1000*kSecond);
  Check(changed->experience.speed==entry.experience.speed && changed->experience.nerve==entry.experience.nerve
   && changed->experience.endurance==entry.experience.endurance);
  Check(changed->command==HorseOwnershipPolicy::kCommandWait && std::string(changed->customName)=="Dusty");
  Check(s_state.Find(2)->experience.bond==0);
 }
 Check(output.back().find("24.99% (Familiar)")!=std::string::npos);
 const auto before=Save().bytes;
 for(float invalid : {-1.f,100.01f,NAN,INFINITY,-INFINITY}) Check(Set(&forms[1],invalid)==0 && Save().bytes==before);
 Check(Set(nullptr,50)==0 && Save().bytes==before);
 Check(Set(&forms[3],50)==0 && Save().bytes==before);
 forms[1].actor=false; Check(Set(&forms[1],50)==0); forms[1].actor=true;
 forms[1].horse=false; Check(Set(&forms[1],50)==0); forms[1].horse=true;
 forms[1].deleted=true; Check(Set(&forms[1],50)==0); forms[1].deleted=false;
 forms[1].disabled=true; Check(Set(&forms[1],50)==0); forms[1].disabled=false;
 forms[1].dead=true; Check(Set(&forms[1],50)==0); forms[1].dead=false;
 extractOkay=false; Check(Set(&forms[1],50)==0); extractOkay=true;
 s_script=nullptr; Check(Set(&forms[1],50)==0); s_script=&script;
 consoleVisible=false; auto lines=output.size();
 Check(Set(&forms[1],50)==0 && output.size()==lines); consoleVisible=true;
 Check(Save().bytes==before);
 onExtract=[] { forms[1].deleted=true; };
 Check(Set(&forms[1],50)==0 && Save().bytes==before); onExtract={}; forms[1].deleted=false;
 Check(Set(&forms[1],80)==1);
 auto wire=Save(); HorseOwnershipPolicy::State loaded; HorseOwnershipPolicy::LoadState load;
 load.CallbackStarted();
 auto read=HorseOwnershipPolicy::ReadRecordBody(wire,load,loaded,6,wire.bytes.size(),4096);
 Check(read.status==HorseOwnershipPolicy::kRecordLoaded && loaded.Find(11)->experience.bond==8000);
 Check(loaded.Find(11)->affinity.stage==Close && loaded.Find(11)->affinity.rewardAt==200*kSecond);
 Check(loaded.Find(12)->experience.bond==0);
 consoleAvailable=false; Check(Set(&forms[1],25)==1); consoleAvailable=true;
 onPrint=[] { s_state.Clear(); forms.erase(1); };
 Check(Set(&forms[1],50)==1 && !s_state.Size());
 printf("affinity debug: %u checks passed\n",checks);
}
'''
with TemporaryDirectory(prefix='horse-affinity-debug-') as tmp:
    cpp, exe = Path(tmp) / 'debug.cpp', Path(tmp) / 'debug'
    cpp.write_text(fixture + production + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
