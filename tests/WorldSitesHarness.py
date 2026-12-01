"""Exercise runtime world sites: the shipped rows, creation once per save near a loaded out-of-view spot, the switch, co-save."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/WorldSites.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
ini = (ROOT / 'config/NewVegasDrivables.ini').read_text()
match = re.search(r'^\[WorldSites\]\n(.*?)(?=^\[|\Z)', ini, re.S | re.M)
assert match, '[WorldSites] is missing from NewVegasDrivables.ini'
rows = re.findall(r'^(\w+)=(.+)$', match.group(1), re.M)
assert len(rows) == 11, rows
vehicles = sorted({value.split(',')[1] for _, value in rows})
document = (ROOT / 'drivables/ConfigDocument.cpp').read_text()
assert 'else if (section == "WorldSites") continue;' in document, 'the config reader must leave [WorldSites] to WorldSites'
drivables = (ROOT / 'Drivables.cpp').read_text()
for call in ('WorldSites::Update(s_cfgGlobal', 'WorldSites::Save(ser);', 'WorldSites::PrepareLoad();', 'WorldSites::OnPostLoad(succeeded);',
             'type == WorldSites::kRecordType', 'WorldSites::ClearPersistent(loadingSave);', 'WorldSites::OnWorldReset(loadingSave);'):
    assert call in drivables, call


def c_string(text):
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n') + '"'


fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "drivables/RideShares.h"
#include "drivables/WorldSites.h"
#include "drivables/HorseOwnershipPolicy.h"
using DWORD = unsigned long;
using UInt8 = unsigned char;
#define MAX_PATH 260
#define _TRUNCATE ((size_t)-1)
enum { kFormType_TESWorldSpace = 65, kFormType_TESObjectCONT = 27 };
constexpr UInt32 kAddr_PlaceAtMe = 0x5C4B30;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct TESForm { UInt32 refID = 0; unsigned char typeID = 0; };
struct TESWorldSpace : TESForm {};
struct ExteriorCoords { int x, y; };
struct TESObjectCELL {
	TESWorldSpace* worldSpace = nullptr; ExteriorCoords* exteriorCoords = nullptr; bool interior = false;
	bool IsInterior() const { return interior; }
};
struct TESObjectREFR : TESForm { NiVector3 position; TESForm* baseForm = nullptr; };
struct PlayerCharacter : TESObjectREFR { TESObjectCELL* parentCell = nullptr; static PlayerCharacter* GetSingleton(); };
struct GridCellArray { UInt32 gridSize = 0; TESObjectCELL** gridCells = nullptr; };
struct TES { GridCellArray* gridCellArray = nullptr; static TES* GetSingleton(); };
namespace Drivables { struct Config { bool worldSites = true; }; }
PlayerCharacter player; TES tes;
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
TES* TES::GetSingleton() { return &tes; }
std::map<std::string, TESForm*> specs;
std::map<UInt32, TESForm*> registry;
std::vector<TESObjectREFR*> created;
bool fits = true, inView = false;
int fitCalls = 0;
UInt32 nextRef = 0xFF001000;
void Log(const char*, ...) {}
TESForm* LookupForm(UInt32 id) { auto it = registry.find(id); return it == registry.end() ? nullptr : it->second; }
DWORD GetModuleFileNameA(void*, char* out, DWORD size) { return snprintf(out, size, "C:\\Games\\FNV\\FalloutNV.exe"); }
template <class... A> int _snprintf_s(char* out, size_t size, size_t, const char* fmt, A... args) { return snprintf(out, size, fmt, args...); }
std::string sites;
DWORD GetPrivateProfileSectionA(const char*, char* out, DWORD, const char*)
{
	std::string text = sites;
	for (char& c : text) if (c == '\n') c = '\0';
	memcpy(out, text.data(), text.size());
	out[text.size()] = out[text.size() + 1] = 0;
	return (DWORD)text.size();
}
template <class R, class... A> R CdeclCall(UInt32 address, PlayerCharacter* at, TESForm* base, A...)
{
	assert(address == kAddr_PlaceAtMe && at == &player);
	auto* ref = new TESObjectREFR; ref->refID = nextRef++; ref->baseForm = base; registry[ref->refID] = ref; created.push_back(ref);
	return ref;
}
namespace Drivables {
	Config profile;
	Config* ProfileForForm(UInt32 id) { auto* form = LookupForm(id); return form && form->typeID == kFormType_TESObjectCONT ? &profile : nullptr; }
	bool IsRegisteredVehicleActor(TESObjectREFR*) { return false; }
	bool IsLivingMountActor(TESObjectREFR*) { return false; }
	void NoteSeenVehicle(UInt32) {}
	bool SafeDeleteSpawnedRef(TESObjectREFR*, float = 2.0f) { return true; }
	void MoveToRef(TESObjectREFR* ref, TESObjectREFR* target, float x, float y, float z) { ref->position = {target->position.x + x, target->position.y + y, target->position.z + z}; }
	void SetAngleZ(TESObjectREFR*, float, float, float) {}
	namespace Traffic { std::vector<UInt32> forgotten; void ForgetRecycledID(UInt32 id) { forgotten.push_back(id); } }
	namespace OneBody { bool EnsureHull(TESObjectREFR*) { return true; } void Relocate(TESObjectREFR* ref, const NiVector3& at, float, float, float) { ref->position = at; } }
	namespace AiVehiclePolicy {
		enum VehicleKind { kInvalid, kHull };
		VehicleKind Classify(bool, bool hull) { return hull ? kHull : kInvalid; }
		float ReferenceYaw(float heading, VehicleKind) { return heading; }
	}
	namespace SpawnSafety { bool PointInView(const NiVector3&) { return inView; } }
	namespace VehicleDelivery {
		bool ClearGround(PlayerCharacter*, TESForm*, const Config&, NiVector3& at, float, float search, float, float* pitch, float* roll, float* plane)
		{
			fitCalls++; if (!fits) return false; at.x += search / 10; *pitch = *roll = 0; *plane = at.z; return true;
		}
		float RestZ(TESForm*, const Config&, float floor, TESObjectREFR*) { return floor + 3; }
	}
	namespace FormSpec {
		TESForm* Resolve(const std::string& spec) { auto it = specs.find(Drivables::RideShares::Trim(spec)); return it == specs.end() ? nullptr : it->second; }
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
}
struct NVSESerializationInterface {
	std::vector<unsigned char> data; size_t at = 0; unsigned type = 0, version = 0;
	bool OpenRecord(unsigned t, unsigned v) { type = t; version = v; data.clear(); return true; }
	bool WriteRecordData(const void* p, unsigned n) { auto* b = (const unsigned char*)p; data.insert(data.end(), b, b + n); return true; }
	unsigned ReadRecordData(void* p, unsigned n) { if (at + n > data.size()) return 0; memcpy(p, &data[at], n); at += n; return n; }
	bool ResolveRefID(UInt32 in, UInt32* out) { *out = in; return true; }
};
'''
checks = r'''
using namespace Drivables;
static TESWorldSpace capital, mojave;
static TESForm bases[16];
static TESObjectCELL cell; static ExteriorCoords coords;
static TESObjectCELL* gridCells[1] = {&cell};
static GridCellArray grid{1, gridCells};
static void Stand(float x, float y)
{
	player.position = {x, y, 0};
	coords = {(int)floorf(x / 4096.0f), (int)floorf(y / 4096.0f)};
}
static void Tick(Config& global) { WorldSites::Update(global, 1.0f); }
int main()
{
	capital.refID = 0x0607EA1F; capital.typeID = kFormType_TESWorldSpace;
	mojave.refID = 0x000DA726; mojave.typeID = kFormType_TESWorldSpace;
	specs["Wasteland"] = &capital; specs["WastelandNV"] = &mojave;
	const char* vehicles[] = VEHICLES;
	unsigned n = 0;
	for (const char* name : vehicles) { bases[n] = {0x01000A00 + n, kFormType_TESObjectCONT}; specs[name] = &bases[n]; registry[bases[n].refID] = &bases[n]; n++; }
	sites = SITES;
	cell.worldSpace = &capital; cell.exteriorCoords = &coords; tes.gridCellArray = &grid;
	player.parentCell = &cell;
	Config global;
	//the springvale bicycle: far, in another world, unloaded and in view all wait
	const float sx = SPRING_X, sy = SPRING_Y;
	Stand(sx + 9000, sy); Tick(global); assert(created.empty());
	cell.worldSpace = &mojave; Stand(sx, sy); Tick(global); assert(created.empty());
	cell.worldSpace = &capital;
	Stand(sx, sy); coords.x += 3; player.position = {sx, sy, 0}; Tick(global); assert(created.empty());
	Stand(sx, sy); inView = true; Tick(global); assert(created.empty());
	inView = false; global.worldSites = false; Tick(global); assert(created.empty());
	global.worldSites = true; fits = false; Tick(global); assert(created.empty() && fitCalls > 0);
	fits = true; Tick(global);
	assert(created.size() == 1 && created[0]->baseForm == specs["DrvRustyBicycle"] && Traffic::forgotten.size() == 1);
	assert(std::fabs(created[0]->position.x - (sx + WorldSites::kFitSearch / 10)) < 0.01f);
	//filled once, never again this save
	for (int i = 0; i < 5; i++) Tick(global);
	assert(created.size() == 1);
	//the co-save keeps the site filled across a load
	NVSESerializationInterface ser;
	WorldSites::Save(&ser);
	assert(ser.type == WorldSites::kRecordType);
	WorldSites::OnWorldReset(true); WorldSites::PrepareLoad();
	ser.at = 0; WorldSites::Load(&ser, ser.version, (unsigned)ser.data.size()); WorldSites::OnPostLoad(true);
	for (int i = 0; i < 5; i++) Tick(global);
	assert(created.size() == 1);
	//a new game fills it again
	WorldSites::OnWorldReset(false); Tick(global);
	assert(created.size() == 2);
	puts("world sites: shipped rows, reach, worldspace, loaded cell, view, switch, fit, once per save, co-save PASS");
}
'''
spring = next(value for name, value in rows if name == 'SpringvaleBicycle').split(',')
checks = checks.replace('VEHICLES', '{' + ', '.join(c_string(v) for v in vehicles) + '}')
checks = checks.replace('SITES', c_string(match.group(1))).replace('SPRING_X', spring[2] + 'f').replace('SPRING_Y', spring[3] + 'f')
with TemporaryDirectory(prefix='world-sites-') as directory:
    cpp = Path(directory) / 'test.cpp'
    cpp.write_text(fixture + source + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
        exe = Path(directory) / 'test'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wno-unused-parameter', '-Wno-unused-function', '-Wno-multichar', *flags,
                        '-I', str(ROOT), '-I', str(ROOT / 'drivables'), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True, env={'ASAN_OPTIONS': 'detect_leaks=0'})
