"""Exercise the census kinds table: built-in rows, the shipped ini, first-match order and worldspace-limited kinds."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/CensusKinds.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
header = (ROOT / 'drivables/CensusKinds.h').read_text()
ini = (ROOT / 'config/DrivablesTraffic.ini').read_text()


def section(name):
    match = re.search(r'^\[' + re.escape(name) + r'\]\n(.*?)(?=^\[|\Z)', ini, re.S | re.M)
    return match.group(1) if match else ''


def c_string(text):
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


shipped_kinds = section('CensusKinds')
shipped_worlds = section('CensusKindWorlds')
civilian_line = re.search(r'^sCivilianKinds=(.*)$', ini, re.M)
assert civilian_line, 'sCivilianKinds is missing from [Census]'
shipped_civilian = civilian_line.group(1).strip()

fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
typedef unsigned long UInt32;
using DWORD = unsigned long;
enum { kFormType_TESFaction = 8, kFormType_TESWorldSpace = 65 };
struct TESForm { UInt32 refID = 0; unsigned char typeID = 0; };
struct Actor { std::set<UInt32> factions; };
#include "drivables/CensusKinds.h"
#include "drivables/RideShares.h"
std::map<std::string, TESForm> forms;
std::map<std::string, std::string> sections;
std::string civilianKinds;
std::vector<std::string> logs;
void Log(const char* fmt, ...) { logs.push_back(fmt); }
TESForm* LookupForm(UInt32 id) { for (auto& [spec, form] : forms) if (form.refID == id) return &form; return nullptr; }
template <typename R> R ThisCall(UInt32, Actor* actor, TESForm* faction) { return actor->factions.count(faction->refID) != 0; }
DWORD GetPrivateProfileSectionA(const char* name, char* out, DWORD size, const char*)
{
	auto it = sections.find(name);
	if (it == sections.end()) { out[0] = out[1] = 0; return 0; }
	std::string text = it->second;
	for (char& c : text) if (c == '\n') c = '\0';
	if (text.size() + 2 > size) text.resize(size - 2);
	memcpy(out, text.data(), text.size());
	out[text.size()] = out[text.size() + 1] = 0;
	return (DWORD)text.size();
}
DWORD GetPrivateProfileStringA(const char*, const char* key, const char* fallback, char* out, DWORD size, const char*)
{
	return snprintf(out, size, "%s", strcmp(key, "sCivilianKinds") == 0 && !civilianKinds.empty() ? civilianKinds.c_str() : fallback);
}
namespace Drivables::FormSpec {
	TESForm* Resolve(const std::string& spec) { auto it = forms.find(spec); return it == forms.end() ? nullptr : &it->second; }
	void Split(const char* list, std::vector<std::string>& out)
	{
		out.clear();
		std::string text = list ? list : "", item;
		for (size_t i = 0; i <= text.size(); i++) {
			if (i == text.size() || text[i] == ',') { item = Drivables::RideShares::Trim(item); if (!item.empty()) out.push_back(item); item.clear(); }
			else item += text[i];
		}
	}
}
'''
checks = r'''
static void Faction(const char* spec, UInt32 id) { forms[spec] = {id, kFormType_TESFaction}; }
static void World(const char* spec, UInt32 id) { forms[spec] = {id, kFormType_TESWorldSpace}; }
static int Kind(std::set<UInt32> factions, UInt32 world)
{
	Actor actor;
	actor.factions = factions;
	return Drivables::CensusKinds::Of(&actor, world);
}
static int Named(const char* name)
{
	for (int i = 0; i < Drivables::CensusKinds::Count(); i++)
		if (!strcmp(Drivables::CensusKinds::Name(i), name)) return i;
	return -2;
}
int main()
{
	using namespace Drivables;
	const char* mojave[] = {"NCR", "Legion", "Khans", "Fiends", "Jackals", "Vipers", "PowderGangers", "Scorpions", "GunRunners", "Civilian"};
	const UInt32 mojaveFaction[] = {0x000A46E7, 0x000EE68A, 0x000E78C5, 0x000EF323, 0x00168992, 0x0015F16E, 0x00101F42, 0x000F7A4E, 0x000E6050, 0x00152E91};
	const char* mojaveSpec[] = {"000A46E7", "000EE68A", "000E78C5", "000EF323", "00168992", "0015F16E", "00101F42", "000F7A4E", "000E6050", "00152E91"};
	const int kMojaveRows = 10, civilianRow = 9;
	for (int i = 0; i < kMojaveRows; i++) Faction(mojaveSpec[i], mojaveFaction[i]);
	for (const char* spec : {"0016ACA6", "001789EE", "000FED1D", "0013F8B6", "0013F89B", "00065374", "000302C8"}) Faction(spec, (UInt32)strtoul(spec, nullptr, 16));
	const UInt32 civilianTalk = 0x0013F89B, jackal = 0x00168992, scorpion = 0x000F7A4E, gunRunner = 0x000E6050;
	Faction("00021476", 0x00021476);
	World("Wasteland", 0x0607EA1F);
	World("WastelandNV", 0x000DA726);
	const UInt32 mojaveWorld = 0x000DA726, capital = 0x0607EA1F, raider = 0x00021476, powder = 0x00101F42;

	//no section: the built-in rows, the mojave kinds with the civilian catch-all last
	sections.clear();
	civilianKinds.clear();
	CensusKinds::ReadSettings("");
	assert(CensusKinds::Count() == kMojaveRows);
	for (int i = 0; i < kMojaveRows; i++) {
		assert(!strcmp(CensusKinds::Name(i), mojave[i]));
		assert(CensusKinds::Civilian(i) == (i == civilianRow));
		assert(Kind({mojaveFaction[i]}, mojaveWorld) == i);
	}
	//gang members carry the civilian dialogue faction, their own row names them
	assert(Kind({jackal, civilianTalk}, mojaveWorld) == Named("Jackals") && Kind({scorpion, civilianTalk}, mojaveWorld) == Named("Scorpions"));
	assert(Kind({gunRunner, 0x00152E91}, mojaveWorld) == Named("GunRunners") && Kind({civilianTalk}, mojaveWorld) == civilianRow);
	assert(Kind({raider}, capital) == CensusKinds::kUnrecognised);
	assert(!strcmp(CensusKinds::Name(-1), "unrecognised") && !CensusKinds::Civilian(-1) && !CensusKinds::Civilian(99));

	//the shipped ini: the same mojave rows, the civilian catch-all below every gang and faction row
	sections["CensusKinds"] = SHIPPED_KINDS;
	sections["CensusKindWorlds"] = SHIPPED_WORLDS;
	civilianKinds = SHIPPED_CIVILIAN;
	CensusKinds::ReadSettings("");
	assert(CensusKinds::Count() >= kMojaveRows);
	for (int i = 0; i < kMojaveRows - 1; i++) {
		assert(!strcmp(CensusKinds::Name(i), mojave[i]));
		assert(Kind({mojaveFaction[i]}, mojaveWorld) == i);
	}
	assert(Named("Civilian") == CensusKinds::Count() - 1 && CensusKinds::Civilian(Named("Civilian")));
	assert(Kind({0x00152E91}, mojaveWorld) == Named("Civilian") && Kind({civilianTalk}, mojaveWorld) == Named("Civilian"));
	assert(Kind({jackal, civilianTalk}, mojaveWorld) == Named("Jackals") && Kind({scorpion, civilianTalk}, mojaveWorld) == Named("Scorpions"));
	assert(Kind({gunRunner, 0x00152E91}, mojaveWorld) == Named("GunRunners") && !CensusKinds::Civilian(Named("GunRunners")));
	assert(Kind({powder, raider}, mojaveWorld) == Named("PowderGangers") && Kind({powder, raider}, capital) == Named("PowderGangers"));
	int raiders = Named("Raiders");
	if (raiders >= 0) {
		assert(raiders > Named("PowderGangers"));
		assert(Kind({raider}, capital) == raiders);
		assert(Kind({raider}, mojaveWorld) == CensusKinds::kUnrecognised);
		assert(!CensusKinds::Civilian(raiders));
		assert(Kind({0x00065374}, capital) == Named("Civilian") && Kind({0x000302C8}, mojaveWorld) == Named("Civilian"));
	}

	//first match wins, a world-limited row falls through, comments, repeats and malformed rows are skipped
	sections["CensusKinds"] = ";comment=ignored\nGang=00101F42\nnot a row\nRaiders=00021476\ngang=00021476\nGhosts=Missing.esm|000123\n";
	sections["CensusKindWorlds"] = "Raiders=Wasteland\nNobody=Wasteland\n";
	civilianKinds = "Ghosts, Strangers";
	logs.clear();
	CensusKinds::ReadSettings("");
	assert(CensusKinds::Count() == 3 && Named("Gang") == 0 && Named("Raiders") == 1 && Named("Ghosts") == 2);
	assert(Kind({powder, raider}, capital) == 0);
	assert(Kind({raider}, capital) == 1 && Kind({raider}, mojaveWorld) == CensusKinds::kUnrecognised);
	assert(Kind({0x123}, capital) == CensusKinds::kUnrecognised && CensusKinds::Civilian(2));
	assert(!CensusKinds::Civilian(0) && !CensusKinds::Civilian(1));
	assert(!logs.empty());
	puts("census kinds: built-in mojave rows, shipped ini order, first match, worldspace limits and malformed rows PASS");
}
'''
checks = checks.replace('SHIPPED_KINDS', c_string(shipped_kinds)).replace('SHIPPED_WORLDS', c_string(shipped_worlds))
checks = checks.replace('SHIPPED_CIVILIAN', c_string(shipped_civilian))
with TemporaryDirectory(prefix='census-kinds-') as directory:
    cpp = Path(directory) / 'test.cpp'
    cpp.write_text(fixture + source + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
        exe = Path(directory) / 'test'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)],
                       check=True)
        subprocess.run([str(exe)], check=True)
