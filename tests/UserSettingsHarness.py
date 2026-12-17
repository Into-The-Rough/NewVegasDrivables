"""Run the production user settings layer on stub file APIs: read order, changed keys only, kept sections, one migration."""
from pathlib import Path
from tempfile import TemporaryDirectory
import hashlib
import re
import subprocess

root = Path(__file__).resolve().parents[1]
src = lambda name: (root / name).read_text()

# static: every F10 traffic key goes through the user layer, never into the shipped file or a working-directory path
for name in ["drivables/TravellerSettings.cpp", "drivables/JourneyContent.cpp"]:
    text = src(name)
    assert "WritePrivateProfileStringA" not in text, name
    assert "DrivablesTraffic.ini\"" not in text, name
traffic = src("drivables/Traffic.cpp")
density = traffic[traffic.index("bool SetDensity("):traffic.index("static void ReadSettings()")]
assert "WritePrivateProfile" not in density and "UserSettings::Set(UserSettings::kTrafficDensity" in density
assert "UserSettings::ReadInt(UserSettings::kTrafficDensity)" in traffic
journeys = src("drivables/JourneyContent.cpp")
assert 'kSettings' not in journeys and "UserSettings::ReadInt(UserSettings::kJourneys)" in journeys
assert "voidInit(){Reload();}" in re.sub(r"\s+", "", src("drivables/TravellerSettings.cpp"))
menu = src("drivables/ConfigMenu.cpp")
save = menu[menu.index("bool SaveGlobalOverride(const Config& config)"):menu.index("std::string Trim(const std::string& value)")]
assert "ofstream" not in save and "UserSettings::Flush()" in save
assert "s_shippedGlobalKnown&&!strcmp(value,shipped))UserSettings::Erase(" in re.sub(r"\s+", "", save)
apply = menu[menu.index("bool ApplyGlobalOverride(Config& config)"):]
assert apply.index("s_shippedGlobal = config;") < apply.index("for (auto& raw : s_globalOverrides)")
assert "UserSettings::Owned(section.c_str())" in menu
rules = src("drivables/PopulationRules.h")
normal = re.search(r"kNormal\s*=\s*(\d+)", rules).group(1)
header = re.sub(r"\s+", "", src("drivables/UserSettings.h"))
assert f'kTrafficDensity={{"Traffic","iDensity",kTrafficFile,"{normal}"}}' in header
defaults = src("drivables/TravellerSettings.h")
defaults = re.sub(r"\s+", "", defaults)
assert "boolenabled=true,civilian=true,ncr=true,legion=true;" in defaults and "floatchance=15;" in defaults
for name, fallback in [("kTravellersEnabled", "1"), ("kTravellersCivilian", "1"), ("kTravellersNCR", "1"), ("kTravellersLegion", "1"),
                       ("kTravellersChance", "15"), ("kJourneys", "1")]:
    assert re.search(name + r'=\{"[A-Za-z]+","[A-Za-z]+",kTrafficFile,"' + fallback + r'"\}', header), name
project = src("DrivablesNVSE.vcxproj")
assert 'ClCompile Include="drivables\\UserSettings.cpp"' in project
for event in re.findall(r"<PostBuildEvent>.*?</PostBuildEvent>", project, re.S):
    reset, = [line for line in event.splitlines() if "player reset:" in line]
    for name in ("NewVegasDrivables_*.ini", "DrivablesNVSE_*.ini", "DrivablesHorde.ini", "DrivablesRacing.ini"):
        assert "\\overwrite\\config\\" + name in reset, name

windows = r'''
#pragma once
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <fstream>
#include <sstream>
#include <strings.h>
using DWORD = unsigned long;
constexpr unsigned MAX_PATH = 260, MOVEFILE_REPLACE_EXISTING = 1;
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int strcat_s(char* d, size_t n, const char* s) { if (strlen(d) + strlen(s) + 1 > n) return 1; strcat(d, s); return 0; }
template <size_t N> int strcat_s(char (&d)[N], const char* s) { return strcat_s(d, N, s); }
//the game folder is a literal file name prefix, backslashes and all, in the working directory
inline DWORD GetModuleFileNameA(void*, char* out, DWORD size) { snprintf(out, size, "game\\FalloutNV.exe"); return (DWORD)strlen(out); }
inline DWORD GetLastError() { return 5; }
extern bool failMove;
inline bool MoveFileExA(const char* from, const char* to, unsigned flags) { return !failMove && flags == MOVEFILE_REPLACE_EXISTING && rename(from, to) == 0; }
inline bool DeleteFileA(const char* path) { return remove(path) == 0; }
constexpr int TRUE = 1;
inline bool CopyFileA(const char* from, const char* to, int failIfExists)
{
	if (failIfExists && std::ifstream(to)) return false;
	std::ifstream in(from, std::ios::binary);
	if (!in) return false;
	std::ofstream out(to, std::ios::binary);
	out << in.rdbuf();
	return true;
}
template <size_t N, class... A> int sprintf_s(char (&d)[N], const char* f, A... a) { return snprintf(d, N, f, a...); }
inline DWORD GetPrivateProfileStringA(const char* section, const char* key, const char* fallback, char* out, DWORD size, const char* path)
{
	std::ifstream file(path);
	std::string line, active;
	while (std::getline(file, line)) {
		while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
		if (line.empty() || line[0] == ';') continue;
		if (line[0] == '[') { active = line.substr(1, line.find(']') - 1); continue; }
		size_t eq = line.find('=');
		if (eq != std::string::npos && !strcasecmp(active.c_str(), section) && !strcasecmp(line.substr(0, eq).c_str(), key)) {
			snprintf(out, size, "%s", line.substr(eq + 1).c_str());
			return (DWORD)strlen(out);
		}
	}
	snprintf(out, size, "%s", fallback);
	return (DWORD)strlen(out);
}
'''

program = r'''
#include <cassert>
#include <cstdio>
#include <string>
#include <fstream>
#include <sstream>
#include "drivables/UserSettings.h"
#include "drivables/UserSettingsDocument.h"
bool failMove = false;
unsigned logs = 0;
void Log(const char*, ...) { ++logs; }
using namespace Drivables;
static std::string Slurp(const char* path) { std::ifstream f(path); std::stringstream s; s << f.rdbuf(); return s.str(); }
static void Put(const char* path, const std::string& text) { std::ofstream(path, std::ios::trunc) << text; }
const char* kUser = "game\\Data\\config\\NewVegasDrivables_settings.ini";
const char* kShipped = "game\\Data\\config\\DrivablesTraffic.ini";
int main(int, char** argv)
{
	std::string phase = argv[1];
	using UserSettingsDocument::Document;
	if (phase == "first") {
		//the old build wrote the player's choices into the shipped file, chance stayed at its default
		Document user = Document::Parse(Slurp(kUser));
		assert(user.Find("Pad", "Car.Horn") && !user.Find("Migration", "bTrafficKeys"));
		assert(UserSettings::ReadInt(UserSettings::kTravellersEnabled) == 0);
		user = Document::Parse(Slurp(kUser));
		assert(*user.Find("MountedTravellers", "bEnabled") == "0" && *user.Find("Traffic", "iDensity") == "2");
		assert(!user.Find("MountedTravellers", "fHorseGroupChance") && *user.Find("Migration", "bTrafficKeys") == "1");
		assert(!user.Find("Journeys", "bJourneys"));
		assert(*user.Find("Pad", "Car.Horn") == "X" && *user.Find("Handling", "fLateralGripScale") == "1.2");
		assert(user.Find("Mystery", "sKeep") && user.header.size() == 1);
		//read order: user file, then the shipped file, then the compiled default
		assert(UserSettings::ReadInt(UserSettings::kJourneys) == 1);
		assert(UserSettings::ReadFloat(UserSettings::kTravellersChance) == 15.0f);
		assert(UserSettings::ReadInt(UserSettings::kTravellersNCR) == 0);
		assert(UserSettings::ReadInt(UserSettings::kTravellersLegion) == 1);
		//a value equal to the shipped layer leaves the user file, a different one is the only key written
		UserSettings::Set(UserSettings::kJourneys, "1");
		UserSettings::Set(UserSettings::kTravellersChance, "25");
		UserSettings::Set(UserSettings::kTravellersNCR, "0");
		assert(UserSettings::Dirty());
		//the pad page writes its own section between the mark and the flush
		std::string text = Slurp(kUser);
		text.replace(text.find("Car.Horn=X"), 10, "Car.Horn=Y");
		Put(kUser, text);
		failMove = true;
		assert(!UserSettings::Flush() && UserSettings::Dirty());
		failMove = false;
		assert(UserSettings::Flush() && !UserSettings::Dirty() && UserSettings::Flush());
		user = Document::Parse(Slurp(kUser));
		assert(!user.Find("Journeys", "bJourneys") && *user.Find("MountedTravellers", "fHorseGroupChance") == "25");
		assert(!user.Find("MountedTravellers", "bNCRHorses") && *user.Find("Pad", "Car.Horn") == "Y");
		assert(user.Find("Mystery", "sKeep") && *user.Find("Migration", "bTrafficKeys") == "1");
		assert(UserSettings::ReadInt(UserSettings::kJourneys) == 1 && UserSettings::ReadFloat(UserSettings::kTravellersChance) == 25.0f);
		UserSettings::Set(UserSettings::kTravellersEnabled, "1");
		assert(UserSettings::Flush());
		assert(*Document::Parse(Slurp(kUser)).Find("MountedTravellers", "bEnabled") == "1");
		UserSettings::Put("Handling", "fLateralGripScale", "1.3");
		UserSettings::Erase("Display", "bGone");
		assert(UserSettings::Flush());
		user = Document::Parse(Slurp(kUser));
		assert(*user.Find("Handling", "fLateralGripScale") == "1.3" && !user.Find("Display", "bGone"));
		assert(UserSettings::Owned("traffic") && UserSettings::Owned("Migration") && !UserSettings::Owned("Pad"));
		assert(!UserSettings::PotatoMode() && UserSettings::Owned("Performance"));
		assert(UserSettings::SetPotatoMode(true) && UserSettings::PotatoMode());
		std::ifstream leftover("game\\Data\\config\\NewVegasDrivables_settings.ini.tmp");
		assert(!leftover.is_open());
	}
	else if (phase == "second") {
		//one migration only: the marker holds even though the shipped file still says off
		assert(UserSettings::ReadInt(UserSettings::kTravellersEnabled) == 1);
		assert(UserSettings::ReadInt(UserSettings::kTrafficDensity) == 2);
		assert(UserSettings::PotatoMode());
		std::string before = Slurp(kUser);
		failMove = true;
		assert(!UserSettings::SetPotatoMode(false) && !UserSettings::PotatoMode() && Slurp(kUser) == before);
		failMove = false;
		assert(UserSettings::Flush());
		Document expected = Document::Parse(before);
		expected.Erase("Performance", "bPotatoMode");
		assert(Document::Parse(Slurp(kUser)).Text() == expected.Text());
		assert(!Document::Parse(Slurp(kUser)).Find("Performance", "bPotatoMode"));
		assert(!UserSettings::Dirty());
	}
	else if (phase == "fresh") {
		//no user file and an untouched shipped file: nothing is copied, only the marker is written
		assert(UserSettings::ReadInt(UserSettings::kTrafficDensity) == 1);
		Document user = Document::Parse(Slurp(kUser));
		assert(user.Find("Migration", "bTrafficKeys") && !user.Find("Traffic", "iDensity") && user.header.size() == 1);
		assert(UserSettings::ReadInt(UserSettings::kTravellersCivilian) == 1);
	}
	else if (phase == "document") {
		Document d = Document::Parse(";top\n[A]\n;note\nx = 1 \r\nX=2\n[a]\ny=3\n[Empty]\n;only\n");
		assert(d.sections.size() == 2 && *d.Find("A", "x") == "2" && *d.Find("a", "Y") == "3");
		assert(d.Text() == ";top\n\n[A]\n;note\nx=2\ny=3\n");
		assert(UserSettingsDocument::SameValue("10", "10.0") && !UserSettingsDocument::SameValue("10", "1"));
		assert(UserSettingsDocument::SameValue("abc", "ABC") && !UserSettingsDocument::SameValue("", "0"));
	}
	puts(("user settings " + phase + " PASS").c_str());
}
'''

with TemporaryDirectory() as temp:
    work = Path(temp)
    (work / "stub").mkdir()
    (work / "stub" / "Windows.h").write_text(windows)
    cpp = work / "user-settings.cpp"
    cpp.write_text(program)
    exe = work / "user-settings"
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Wextra", "-fsanitize=address,undefined", "-I", str(work / "stub"),
                    "-I", str(root), str(cpp), str(root / "drivables/UserSettings.cpp"), "-o", str(exe)], check=True)
    user = work / "game\\Data\\config\\NewVegasDrivables_settings.ini"
    shipped = work / "game\\Data\\config\\DrivablesTraffic.ini"
    shipped_text = (root / "config/DrivablesTraffic.ini").read_text()
    shipped_text = shipped_text.replace("bEnabled=1", "bEnabled=0").replace("iDensity=1", "iDensity=2")
    shipped_text = shipped_text.replace("bNCRHorses=1", "bNCRHorses=0").replace("fHorseGroupChance=15", "fHorseGroupChance=15.0")
    shipped.write_text(shipped_text)
    user.write_text(";written by New Vegas Drivables native settings, safe to delete\n\n[Handling]\nfLateralGripScale=1.2\n\n"
                    "[Display]\nbGone=1\n\n[Pad]\nCar.Horn=X\n\n[Mystery]\nsKeep=1\n")
    before = hashlib.md5(shipped.read_bytes()).hexdigest()
    for phase in ["document", "first", "second"]:
        subprocess.run([str(exe), phase], cwd=work, check=True)
    assert hashlib.md5(shipped.read_bytes()).hexdigest() == before, "the shipped file changed"
    user.unlink()
    shipped.write_text((root / "config/DrivablesTraffic.ini").read_text())
    subprocess.run([str(exe), "fresh"], cwd=work, check=True)
print("PASS user settings: user over shipped over default, changed keys only, pad and unknown sections kept, one migration, shipped file untouched, never reset by a build")
