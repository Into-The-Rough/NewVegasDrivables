"""Exercise per-worldspace traffic profiles: the shipped Wasteland profile, world changes, idle profiles and reloads."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/WorldProfiles.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
ini = (ROOT / 'config/DrivablesTraffic.ini').read_text()


def section(name):
    match = re.search(r'^\[' + re.escape(name) + r'\]\n(.*?)(?=^\[|\Z)', ini, re.S | re.M)
    assert match, f'[{name}] is missing from DrivablesTraffic.ini'
    return {k.strip(): v.strip() for k, v in re.findall(r'^([^;=\n][^=\n]*)=(.*)$', match.group(1), re.M)}


wasteland = section('World.Wasteland')
assert wasteland.get('sRiders') and wasteland.get('sRideShares'), wasteland
riders = [spec.strip() for spec in wasteland['sRiders'].split(',') if spec.strip()]
shares = wasteland['sRideShares']
shipped_shares = dict(pair.split(':') for pair in shares.split(','))
assert float(shipped_shares['Horse']) < float(shipped_shares['Bicycle']) / 10, 'horses stay rare in the Capital Wasteland'
fuel_min, fuel_max = float(wasteland['fFactionFuelMin']), float(wasteland['fFactionFuelMax'])
assert 0 <= fuel_min <= fuel_max <= 0.15, 'Capital Wasteland faction rides start nearly dry'


def c_string(text):
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"') + '"'


fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "drivables/RideShares.h"
using DWORD = unsigned long;
#include <strings.h>
#define _strnicmp strncasecmp
enum { kFormType_TESNPC = 42, kFormType_TESLevCharacter = 44, kFormType_TESWorldSpace = 65, kFormType_TESFaction = 8 };
struct TESForm { UInt32 refID = 0; unsigned char typeID = 0; };
struct TESWorldSpace : TESForm {};
struct TESObjectCELL { TESWorldSpace* worldSpace = nullptr; };
struct PlayerCharacter { TESObjectCELL* parentCell = nullptr; static PlayerCharacter* GetSingleton(); };
PlayerCharacter player;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
std::map<std::string, TESForm> forms;
std::map<std::string, std::map<std::string, std::string>> ini;
const Drivables::RideShares::Table* pushed = nullptr;
int pushes = 0;
void Log(const char*, ...) {}
TESForm* LookupForm(UInt32 id) { for (auto& [spec, form] : forms) if (form.refID == id) return &form; return nullptr; }
DWORD GetPrivateProfileSectionNamesA(char* out, DWORD size, const char*)
{
	std::string text;
	for (auto& [name, keys] : ini) text += name + std::string(1, '\0');
	memcpy(out, text.data(), text.size());
	out[text.size()] = 0;
	return (DWORD)text.size();
}
DWORD GetPrivateProfileStringA(const char* sectionName, const char* key, const char* fallback, char* out, DWORD size, const char*)
{
	auto s = ini.find(sectionName);
	const char* value = fallback;
	if (s != ini.end() && s->second.count(key)) value = s->second[key].c_str();
	return snprintf(out, size, "%s", value);
}
namespace Drivables::RideShares {
	void SetWorldTable(const Table* table) { pushed = table; pushes++; }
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
static double Share(const Drivables::RideShares::Table* table, const char* group)
{
	return table ? Drivables::RideShares::ShareOf(*table, group) : -1;
}
int main()
{
	using namespace Drivables;
	TESWorldSpace mojave, capital;
	mojave.refID = 0x000DA726; mojave.typeID = kFormType_TESWorldSpace;
	capital.refID = 0x0607EA1F; capital.typeID = kFormType_TESWorldSpace;
	forms["Wasteland"] = capital;
	forms["WastelandNV"] = mojave;
	unsigned id = 0x06100000;
	for (const char* spec : SHIPPED_RIDERS) forms[spec] = {id++, kFormType_TESLevCharacter};
	forms["Lonely.esm|000001"] = {0x07000001, kFormType_TESFaction};
	TESObjectCELL inMojave{&mojave}, inCapital{&capital}, interior{nullptr};
	ini.clear();
	ini["Traffic"]["sRideShares"] = "Bicycle:90,Horse:8,Comedy:2,Wheelchair:0.5";
	ini["World.Wasteland"]["sRiders"] = SHIPPED_RIDER_LIST;
	ini["World.Wasteland"]["sRideShares"] = SHIPPED_SHARES;
	ini["World.Wasteland"]["fFactionFuelMin"] = SHIPPED_FUEL_MIN;
	ini["World.Wasteland"]["fFactionFuelMax"] = SHIPPED_FUEL_MAX;
	ini["World.Nowhere"]["sRiders"] = "Fallout3.esm|02E2A4";
	ini["World.WastelandNV"]["sRiders"] = "Lonely.esm|000001";

	WorldProfiles::ReadSettings("");
	assert(pushed == nullptr && pushes == 1);
	//the mojave profile names only a faction, so it has no riders and keeps the global ride shares
	player.parentCell = &inMojave;
	WorldProfiles::Update();
	assert(pushed == nullptr && !WorldProfiles::PickRider() && WorldProfiles::FactionFuelShare() < 0);
	//the capital wasteland pushes its own shares and draws its riders
	player.parentCell = &inCapital;
	WorldProfiles::Update();
	assert(pushed && Share(pushed, "Bicycle") == SHIPPED_BICYCLE && Share(pushed, "Horse") == SHIPPED_HORSE);
	for (int i = 0; i < 50; i++) {
		TESForm* rider = WorldProfiles::PickRider();
		assert(rider && rider->typeID == kFormType_TESLevCharacter);
	}
	for (int i = 0; i < 200; i++) {
		float share = WorldProfiles::FactionFuelShare();
		assert(share >= (float)FUEL_MIN - 1e-6f && share <= (float)FUEL_MAX + 1e-6f);
	}
	int before = pushes;
	WorldProfiles::Update();
	assert(pushes == before);
	//an interior keeps the last worldspace, nothing spawns there
	player.parentCell = &interior;
	WorldProfiles::Update();
	assert(pushed && pushes == before);
	player.parentCell = &inMojave;
	WorldProfiles::Update();
	assert(pushed == nullptr && !WorldProfiles::PickRider());
	//a reload drops the pushed table before the profiles it points into are rebuilt, the next update pushes again
	player.parentCell = &inCapital;
	WorldProfiles::Update();
	assert(pushed);
	WorldProfiles::ReadSettings("");
	assert(pushed == nullptr && !WorldProfiles::PickRider());
	WorldProfiles::Update();
	assert(pushed && WorldProfiles::PickRider());
	//without TTW the capital wasteland is not loaded and its profile stays idle
	forms.erase("Wasteland");
	WorldProfiles::ReadSettings("");
	WorldProfiles::Update();
	assert(pushed == nullptr && !WorldProfiles::PickRider());
	puts("world profiles: shipped Wasteland riders and shares, world changes, interiors, reloads and idle profiles PASS");
}
'''
checks = checks.replace('SHIPPED_RIDERS', '{' + ', '.join(c_string(r) for r in riders) + '}')
checks = checks.replace('SHIPPED_RIDER_LIST', c_string(wasteland['sRiders'])).replace('SHIPPED_SHARES', c_string(shares))
checks = checks.replace('SHIPPED_FUEL_MIN', c_string(wasteland['fFactionFuelMin'])).replace('SHIPPED_FUEL_MAX', c_string(wasteland['fFactionFuelMax']))
checks = checks.replace('FUEL_MIN', repr(fuel_min)).replace('FUEL_MAX', repr(fuel_max))
checks = checks.replace('SHIPPED_BICYCLE', repr(float(shipped_shares['Bicycle']))).replace('SHIPPED_HORSE', repr(float(shipped_shares['Horse'])))
with TemporaryDirectory(prefix='world-profiles-') as directory:
    cpp = Path(directory) / 'test.cpp'
    cpp.write_text(fixture + source + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
        exe = Path(directory) / 'test'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Wno-unused-parameter', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)],
                       check=True)
        subprocess.run([str(exe)], check=True)
