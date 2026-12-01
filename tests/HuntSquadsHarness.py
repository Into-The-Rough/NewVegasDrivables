"""Exercise the native hunt squad watcher: enabled leaders become squads once, enable children, reach, retries, co-save."""
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/HuntSquads.cpp').read_text()
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
ini = (ROOT / 'config/DrivablesTraffic.ini').read_text()
hunt = re.search(r'^\[HuntSquads\]\n(.*?)(?=^\[|\Z)', ini, re.S | re.M)
assert hunt, '[HuntSquads] is missing from DrivablesTraffic.ini'
rows = dict(re.findall(r'^(Drv\w+)=(.+)$', hunt.group(1), re.M))
assert rows == {'DrvHitSquadTalon': 'Fallout3.esm|03E54E', 'DrvHitSquadRegulator': 'Fallout3.esm|03E551'}, rows

encounters = (ROOT / 'drivables/Encounters.cpp').read_text()
assert 'if (TrafficGates::AdoptionHeld(HuntSquads::Owns(slot.questID))) continue;' in encounters
assert 'if (outside) AdoptTick();' in encounters and 'if (outside && !TrafficGates::SpawnHeld(nullptr)) AdoptTick();' not in encounters
adopt = encounters[encounters.index('static UInt32 AdoptSquad('):encounters.index('static void AdoptTick()')]
assert 'Riders(quest, slot, riders)' in adopt and 'BGSListForm' not in adopt, 'adoption reads riders through Riders(), owned quests from HuntSquads'
riders = encounters[encounters.index('static bool Riders('):encounters.index('static UInt32 AdoptSquad(')]
assert 'HuntSquads::Squad(slot.questID)' in riders and 'out.push_back(node->data ? node->data->refID : 0);' in riders

fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <unordered_set>
#include <string>
#include <vector>
#include "drivables/RideShares.h"
#include "drivables/HuntSquads.h"
#include "drivables/HorseOwnershipPolicy.h"
using DWORD = unsigned long;
enum { kFormType_TESNPC = 42, kFormType_TESQuest = 71 };
enum { kXData_ExtraEnableStateParent = 0x37, kXData_ExtraEnableStateChildren = 0x38 };
struct NiVector3 { float x = 0, y = 0, z = 0; };
template <class T> struct List {
	std::vector<T*> items;
	struct Iterator {
		std::vector<T*>* v; size_t i;
		explicit operator bool() const { return i < v->size(); }
		void operator++() { i++; }
		T* Get() const { return (*v)[i]; }
	};
	Iterator Begin() { return {&items, 0}; }
};
struct TESForm { UInt32 refID = 0; unsigned char typeID = 0; bool actor = false; bool IsActor() const { return actor; } };
struct BSExtraData { unsigned char type = 0; };
struct TESObjectREFR;
struct ExtraEnableStateParent : BSExtraData { TESObjectREFR* parentRef = nullptr; };
struct ExtraEnableStateChildren : BSExtraData { List<TESObjectREFR> children; };
struct ExtraDataList {
	std::vector<BSExtraData*> list;
	BSExtraData* GetByType(unsigned type) { for (auto* x : list) if (x->type == type) return x; return nullptr; }
};
struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr; NiVector3 position; ExtraDataList extraDataList; bool disabled = false, dead = false, deleted = false;
	bool GetDisabled() const { return disabled; } bool GetDead() const { return dead; } bool IsDeleted() const { return deleted; }
};
struct Actor : TESObjectREFR {};
struct TESWorldSpace;
struct TESObjectCELL {
	List<TESObjectREFR> objectList; TESWorldSpace* worldSpace = nullptr; bool interior = false; int locks = 0;
	bool IsInterior() const { return interior; } void RefLockEnter() { locks++; } void RefLockLeave() { locks--; }
};
struct TESWorldSpace { TESObjectCELL* cell = nullptr; };
struct GridCellArray { UInt32 gridSize = 0; TESObjectCELL** gridCells = nullptr; };
struct TES { GridCellArray* gridCellArray = nullptr; TESObjectCELL* currentInterior = nullptr; static TES* GetSingleton(); };
struct PlayerCharacter { TESObjectCELL* parentCell = nullptr; NiVector3 position; static PlayerCharacter* GetSingleton(); };
TES tes; PlayerCharacter player;
TES* TES::GetSingleton() { return &tes; }
PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
std::map<UInt32, TESForm*> registry;
std::map<std::string, TESForm*> specs;
TESForm* LookupForm(UInt32 id) { auto it = registry.find(id); return it == registry.end() ? nullptr : it->second; }
void Log(const char*, ...) {}
std::string section;
DWORD GetPrivateProfileSectionA(const char*, char* out, DWORD, const char*)
{
	std::string text = section;
	for (char& c : text) if (c == '\n') c = '\0';
	memcpy(out, text.data(), text.size());
	out[text.size()] = out[text.size() + 1] = 0;
	return (DWORD)text.size();
}
bool enabled = true, allowed = true, questRunning = true;
std::map<UInt32, int> spans;
namespace Drivables {
	namespace Traffic { bool Enabled() { return enabled; } bool WorldAllowed() { return allowed; } }
	namespace Encounters { bool NewSquad(UInt32 questID) { if (!questRunning) return false; spans[questID]++; return true; } }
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
static TESForm quests[2], bases[3];
static std::vector<Actor*> actors;
static std::vector<TESObjectREFR*> markers;
static Actor* Place(TESForm* base, UInt32 id, float x, bool leaderDisabled)
{
	Actor* a = new Actor; a->refID = id; a->actor = true; a->baseForm = base; a->position.x = x; a->disabled = leaderDisabled;
	registry[id] = a; actors.push_back(a); return a;
}
static TESObjectREFR* Squad(Actor* leader, std::vector<Actor*> members)
{
	auto* marker = new TESObjectREFR; marker->refID = leader->refID + 0x1000; markers.push_back(marker);
	auto* children = new ExtraEnableStateChildren; children->type = kXData_ExtraEnableStateChildren;
	marker->extraDataList.list.push_back(children);
	std::vector<Actor*> all = members; all.insert(all.begin() + (all.size() / 2), leader);
	for (Actor* a : all) {
		auto* parent = new ExtraEnableStateParent; parent->type = kXData_ExtraEnableStateParent; parent->parentRef = marker;
		a->extraDataList.list.push_back(parent); children->children.items.push_back(a);
	}
	auto* stray = new TESObjectREFR; stray->refID = marker->refID + 1; children->children.items.push_back(stray);
	return marker;
}
static void Tick(float dt = 1.0f) { Drivables::HuntSquads::Update(dt); }
int main()
{
	using namespace Drivables;
	quests[0] = {0x0147B47C, kFormType_TESQuest}; quests[1] = {0x0147B47E, kFormType_TESQuest};
	bases[0] = {0x0603E54E, kFormType_TESNPC}; bases[1] = {0x0603E551, kFormType_TESNPC}; bases[2] = {0x0603E54F, kFormType_TESNPC};
	specs["DrvHitSquadTalon"] = &quests[0]; specs["DrvHitSquadRegulator"] = &quests[1];
	specs["Fallout3.esm|03E54E"] = &bases[0]; specs["Fallout3.esm|03E551"] = &bases[1];
	section = ";comment\nDrvHitSquadTalon=Fallout3.esm|03E54E\nDrvHitSquadRegulator=Fallout3.esm|03E551\nDrvNothing=\n";
	TESWorldSpace world; TESObjectCELL persistent, near, far;
	world.cell = &persistent; near.worldSpace = far.worldSpace = &world;
	TESObjectCELL* cells[4] = {&near, &far, nullptr, nullptr};
	GridCellArray grid{2, cells}; tes.gridCellArray = &grid; player.parentCell = &near;

	HuntSquads::ReadSettings("");
	assert(HuntSquads::Owns(quests[0].refID) && HuntSquads::Owns(quests[1].refID) && !HuntSquads::Owns(0x0147B442));
	assert(HuntSquads::Squad(quests[0].refID).empty());

	Actor* talon = Place(&bases[0], 0x06001000, 500, true);
	Actor* t1 = Place(&bases[2], 0x06001001, 520, true);
	Actor* t2 = Place(&bases[2], 0x06001002, 540, true);
	Squad(talon, {t1, t2});
	near.objectList.items = {talon, t1, t2};
	//disabled leaders are not squads yet
	Tick();
	assert(spans.empty());
	talon->disabled = t1->disabled = t2->disabled = false;
	Tick();
	assert(spans[quests[0].refID] == 1);
	auto squad = HuntSquads::Squad(quests[0].refID);
	assert(squad.size() == 3 && squad[0] == talon->refID && squad[1] == t1->refID && squad[2] == t2->refID);
	for (int i = 0; i < 5; i++) Tick();
	assert(spans[quests[0].refID] == 1 && near.locks == 0 && persistent.locks == 0);

	//a two-actor squad that only the persistent cell lists, seen on the persistent poll
	Actor* reg = Place(&bases[1], 0x06002000, -800, false);
	Actor* r1 = Place(&bases[2], 0x06002001, -820, false);
	Squad(reg, {r1});
	persistent.objectList.items = {reg, r1};
	Tick();
	assert(!spans.count(quests[1].refID));
	for (int i = 0; i < 10; i++) Tick();
	assert(spans[quests[1].refID] == 1 && HuntSquads::Squad(quests[1].refID).size() == 2);

	//out of reach, dead, a quest not running yet, and worlds traffic does not run in
	Actor* farLeader = Place(&bases[0], 0x06003000, HuntSquads::kSquadReach + 500, false);
	far.objectList.items = {farLeader};
	Actor* dead = Place(&bases[0], 0x06004000, 100, false); dead->dead = true;
	near.objectList.items.push_back(dead);
	Tick();
	assert(spans[quests[0].refID] == 1);
	Actor* late = Place(&bases[0], 0x06005000, 200, false);
	near.objectList.items.push_back(late);
	questRunning = false; Tick(); assert(spans[quests[0].refID] == 1);
	allowed = false; questRunning = true; Tick(); assert(spans[quests[0].refID] == 1);
	allowed = true; Tick();
	assert(spans[quests[0].refID] == 2 && HuntSquads::Squad(quests[0].refID).size() == 1 && HuntSquads::Squad(quests[0].refID)[0] == late->refID);
	farLeader->position.x = 900; Tick();
	assert(spans[quests[0].refID] == 3);

	//the co-save keeps counted leaders and each quest's squad, a load never counts them again
	NVSESerializationInterface ser;
	HuntSquads::Save(&ser);
	assert(ser.type == HuntSquads::kRecordType && ser.version == 1);
	auto savedTalon = HuntSquads::Squad(quests[0].refID);
	HuntSquads::OnWorldReset(true);
	HuntSquads::PrepareLoad();
	assert(HuntSquads::Squad(quests[0].refID).empty());
	ser.at = 0;
	HuntSquads::Load(&ser, ser.version, (unsigned)ser.data.size());
	HuntSquads::OnPostLoad(true);
	assert(HuntSquads::Squad(quests[0].refID) == savedTalon && HuntSquads::Squad(quests[1].refID).size() == 2);
	int before = spans[quests[0].refID] + spans[quests[1].refID];
	for (int i = 0; i < 12; i++) Tick();
	assert(spans[quests[0].refID] + spans[quests[1].refID] == before);
	//a new game forgets them
	HuntSquads::OnWorldReset(false);
	assert(HuntSquads::Squad(quests[0].refID).empty());
	Tick();
	assert(spans[quests[0].refID] > 3);
	puts("hunt squads: enabled leaders once, enable children leader first, persistent cell, reach, retries, co-save PASS");
}
'''
with TemporaryDirectory(prefix='hunt-squads-') as directory:
    cpp = Path(directory) / 'test.cpp'
    cpp.write_text(fixture + source + checks)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
        exe = Path(directory) / 'test'
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wno-unused-parameter', '-Wno-unused-function', '-Wno-multichar', *flags, '-I', str(ROOT),
                        '-I', str(ROOT / 'drivables'), str(cpp), '-o', str(exe)], check=True)
        env = {'ASAN_OPTIONS': 'detect_leaks=0'}
        subprocess.run([str(exe)], check=True, env=env)
