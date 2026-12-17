"""Exercise build-mode logging and bulk recording without the game."""
from pathlib import Path
import re
import subprocess
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
main = (ROOT / "main.cpp").read_text()
registration = main[main.index("nvse->SetOpcodeBase(kPluginOpcodeBase);"):main.index("Drivables::ViewAudit::Init(nvse);")]
for mode in range(3):
    for rail in (0, 1):
        expanded = subprocess.check_output(
            ["g++", "-E", "-P", "-x", "c++", f"-DDRIVABLES_BUILD_MODE={mode}", f"-DDRIVABLES_RAIL={rail}", "-"],
            input=registration, text=True)
        calls = re.findall(r"Drivables::Register(\w+)Commands\s*\(", expanded)
        for group in ("Drv", "Seat", "Garage"):
            assert calls.count(group) == 1, (mode, rail, group, calls)
        assert calls.count("Train") == rail, (mode, rail, calls)
        for group in ("Ramp", "Dirt", "TestDrive", "Tow", "Passenger", "Journey"):
            assert calls.count(group) == int(mode != 2), (mode, rail, group, calls)

logging = main[main.index("static FILE* g_log"):main.index("static PluginHandle")]
opening = main[main.index("\tLogRotation rotation;", main.index("bool NVSEPlugin_Load")):main.index("\tg_pluginHandle = nvse->GetPluginHandle();")]
notices = (ROOT / "drivables/TrafficNotices.cpp").read_text()
notices = notices[notices.index("namespace Drivables::TrafficNotices"):]
stub = r'''
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cassert>
#include <string>
#include "src/BuildMode.h"
#include "src/Version.h"
#include "drivables/Log.h"
using DWORD = unsigned;
using ULONGLONG = unsigned long long;
static ULONGLONG ticks=0;
ULONGLONG GetTickCount64() { return ticks; }
constexpr DWORD INVALID_FILE_ATTRIBUTES=~0u, ERROR_FILE_NOT_FOUND=2;
static unsigned rotations=0;
DWORD GetFileAttributesA(const char*) { ++rotations; return INVALID_FILE_ATTRIBUTES; }
DWORD GetLastError() { return ERROR_FILE_NOT_FOUND; }
bool DeleteFileA(const char*) { assert(false); return false; }
bool MoveFileA(const char*,const char*) { assert(false); return false; }
template<size_t N> void strcpy_s(char(&to)[N],const char* from){std::snprintf(to,N,"%s",from);}
template<size_t N,class... A> void sprintf_s(char(&to)[N],const char* fmt,A... args){std::snprintf(to,N,fmt,args...);}
namespace Drivables::HordeDiagnostics { bool Suppress(const char*) { return false; } }
namespace Drivables::UserSettings { void CarryOldNames() {} }
#define PLUGIN_VERSION 1
static void LinkStamp(char (&stamp)[24]) { std::snprintf(stamp,sizeof(stamp),"stub"); }
'''
for mode, name in enumerate(("developer", "tester", "production")):
    with tempfile.TemporaryDirectory(prefix="drivables-mode-") as directory:
        work = Path(directory)
        log = work / "new_vegas_drivables.log"
        log.write_text("existing log\n")
        exercise = "\nint main(){\n {\n" + opening + r'''
 Log("ordinary event %d",42);
 LogRaw("raw event\n",10);
 }
 Log("play event %d",7);
 LogRaw("raw play\n",9);
 { LogEvent event; Log("load event %d",3); }
 g_logSettleUntil=100;ticks=50;LogGate();Log("settle event %d",5);
 ticks=200;LogGate();Log("late event %d",9);
 assert(rotations==1&&g_logFile);
 assert(Drivables::BuildMode::Logging ? g_log==g_logFile : !g_log);
 fclose(g_logFile);g_log=g_logFile=nullptr;
}
'''
        cpp = work / "log.cpp"
        cpp.write_text(stub + logging + exercise)
        exe = work / "log"
        subprocess.run(["g++", "-std=c++17", "-O2", f"-DDRIVABLES_BUILD_MODE={mode}",
                        "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], cwd=work, check=True)
        text = log.read_text()
        assert f"({name})" in text and "ordinary event 42" in text and "raw event" in text and "log rotation: ready, retaining 32 previous runs; linked stub" in text
        assert "load event 3" in text, "a load, save or reload is logged in every mode"
        assert "settle event 5" in text, "the settle time after a load is logged in every mode"
        assert ("late event 9" in text) == (mode != 2), "production stops when the settle time ends"
        assert ("play event 7" in text) == (mode != 2) and ("raw play" in text) == (mode != 2), "production keeps play out of its log"
        cpp.write_text(r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "src/BuildMode.h"
struct NiVector3 { float x=0,y=0,z=0; };
struct TESForm { const char* name; };
struct TESObjectREFR { TESForm* baseForm=nullptr; NiVector3 position; };
unsigned playerReads=0;
struct PlayerCharacter : TESObjectREFR {
 static PlayerCharacter* GetSingleton() { ++playerReads; static PlayerCharacter pc; return &pc; }
};
std::vector<std::string> messages;
namespace Drivables {
 const char* FormFullName(TESForm* form) { return form->name; }
 void PlayerMessage(const char* text) { messages.emplace_back(text); }
}
''' + notices + r'''
int main() {
 using namespace Drivables::TrafficNotices;
 TESForm horse{"Horse"}, person{"Rider"};
 TESObjectREFR vehicle{&horse,{0,100,0}}, rider{&person,{}};
 auto emit = [&]() {
  Spawned(vehicle.position,&vehicle,&rider);
  Ended(&vehicle,&rider,"despawned");
  Journey(vehicle.position,"cannot start here");
 };
 Configure(false); emit(); assert(messages.empty()&&!playerReads);
 Configure(true); emit();
#if DRIVABLES_BUILD_MODE == 2
 assert(messages.empty()&&!playerReads);
#else
 assert(messages.size()==3&&playerReads==3);
 assert(messages[0]=="Rider spawned on Horse 100 units north");
 assert(messages[1]=="Rider on Horse despawned 100 units north");
 assert(messages[2]=="Journey: cannot start here, 100 units north");
#endif
 auto count=messages.size();
 Configure(false); emit(); assert(messages.size()==count);
}
''')
        subprocess.run(["g++", "-std=c++17", "-O2", f"-DDRIVABLES_BUILD_MODE={mode}",
                        "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], cwd=work, check=True)
        cpp.write_text(r'''
#include <cassert>
void Log(const char*,...) {}
#include "drivables/HorseHoofTraceContact.cpp"
int main(){
 using namespace HorseHoofTraceContact;
 Begin();Row row;row.result=kDust;
 for(unsigned i=0;i<100;++i)Add(row);
#if DRIVABLES_BUILD_MODE == 0
 assert(s_count==100);
#else
 assert(!s_count&&!s_active);
#endif
 End("ride ended");
}
''')
        subprocess.run(["g++", "-std=c++17", "-O2", f"-DDRIVABLES_BUILD_MODE={mode}",
                        "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], cwd=work, check=True)
        assert bool(list(work.glob("*.csv"))) == (mode == 0)
        syms = subprocess.check_output(["nm", "-S", str(exe)], text=True)
        assert ("s_rows" in syms) == (mode == 0), "hoof trace array must not survive outside developer mode"
        cam = (ROOT / "camera/CameraLookDiagnostics.cpp").read_text()
        cam = re.sub(r'^#include "[^"]+"\n', '', cam, flags=re.M)
        if mode != 0:
            cpp.write_text('#include <cstdint>\n#include "camera/CameraLookDiagnostics.h"\n' + cam +
                           '\nint main(){ Drivables::CameraLookDiagnostics::End(); }\n')
            subprocess.run(["g++", "-std=c++17", "-O2", f"-DDRIVABLES_BUILD_MODE={mode}",
                            "-I", str(ROOT), str(cpp), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], cwd=work, check=True)
            cam_syms = subprocess.check_output(["nm", "-S", str(exe)], text=True)
            assert "s_rows" not in cam_syms, "camera trace array must not survive outside developer mode"

ns = {"ms": "http://schemas.microsoft.com/developer/msbuild/2003"}
project = ET.parse(ROOT / "DrivablesNVSE.vcxproj")
for event in project.findall(".//ms:PostBuildEvent/ms:Command", ns):
    #every deploy starts the next load as a new player, in every mode, after the running game guard
    reset, = [line for line in event.text.splitlines() if "player reset:" in line]
    assert reset.startswith("for %%f in (") and "DrivablesMode" not in reset
    assert event.text.index("game running, deploy skipped") < event.text.index(reset)
assert "bFixSavedSearchPackages" in (ROOT / "drivables/PackageLoadWatch.cpp").read_text()
print("PASS modes: developer/tester logs and optional traffic notices, production logs events and the settle time after a load only and shows no traffic notices, bulk recorders off, developer-only reset")
