"""Run the production rider step-aside orders against a stubbed engine."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/RiderStepsAside.cpp').read_text()

def block(text, marker):
    start = text.index(marker)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
using UInt32 = unsigned;
struct NiVector3 { float x, y, z; };
struct World {} mojave, zion;
struct Cell { bool interior = false; World* worldSpace = &mojave; bool IsInterior() { return interior; } } outside, inside, elsewhere;
struct TESPackage { UInt32 refID = 0; };
using BackUpPackage = TESPackage;
struct Process {
	UInt32 processLevel = 0;
	TESPackage* package = nullptr;
	TESPackage* GetInterruptPackage() { return package; }
	void StopInterruptPackage();
};
struct TESForm {
	UInt32 refID = 0;
	bool actor = false, deleted = false, disabled = false;
	bool IsActor() { return actor; }
	bool IsDeleted() { return deleted; }
	bool GetDisabled() { return disabled; }
};
struct TESObjectREFR : TESForm {
	TESForm* baseForm = nullptr;
	NiVector3 position = {0, 0, 0};
	Cell* parentCell = &outside;
	void* GetRefNiNode() { return this; }
};
struct Actor : TESObjectREFR {
	enum { kLifeState_Alive = 0, kLifeState_Dead = 2 };
	UInt32 lifeState = 0, sitSleep = 0;
	bool knocked = false, combat = false, isTeammate = false;
	unsigned char isTalking = 0;
	Actor* talkedToActor = nullptr;
	Process* baseProcess = nullptr;
	bool GetHasKnockedState() { return knocked; }
	bool IsInCombat(bool) { return combat; }
	UInt32 GetSitSleepState() { return sitSleep; }
	BackUpPackage* AddBackUpPackage(TESObjectREFR* target, Cell* cell, UInt32 flags);
};
struct PlayerCharacter : Actor { static PlayerCharacter* GetSingleton(); } player;

constexpr unsigned kRiders = 12, kMarkers = 64;
constexpr UInt32 kAlwaysRun = 1u << 13;
Actor riders[kRiders];
Process processes[kRiders];
TESObjectREFR markers[kMarkers];
TESPackage packages[256];
TESForm xmarker = {0x3B};
unsigned markerCount = 0, packageCount = 0, creates = 0, stops = 0, deletes = 0, world = 1, seatedID = 0, ridingID = 0, riddenID = 0, playerRideID = 0;
int resetAt = -1;
UInt32 lastFlags = 0;
TESObjectREFR* lastTarget = nullptr;
void Reset();

PlayerCharacter* PlayerCharacter::GetSingleton() { return &player; }
TESForm* LookupForm(UInt32 id)
{
	if (id == 0x3B) return &xmarker;
	if (id && id == player.refID) return &player;
	for (Actor& rider : riders) if (rider.refID == id) return &rider;
	for (unsigned i = 0; i < markerCount; i++) if (markers[i].refID == id) return &markers[i];
	return nullptr;
}
template <typename T, typename... A> T CdeclCall(UInt32 address, TESObjectREFR* at, TESForm* form, unsigned count, unsigned, unsigned, float)
{
	assert(address == 0x5C4B30 && form == &xmarker && count == 1 && markerCount < kMarkers);
	if (resetAt == 0) Reset();
	TESObjectREFR& marker = markers[markerCount++];
	marker = {};
	marker.refID = 0xFF000100 + markerCount;
	marker.baseForm = &xmarker;
	marker.position = at->position;
	marker.parentCell = at->parentCell;
	return &marker;
}
void ThisCall(UInt32 address, TESObjectREFR*, bool persists) { assert(address == 0x565480 && persists); }
void Process::StopInterruptPackage() { ++stops; package = nullptr; }
BackUpPackage* Actor::AddBackUpPackage(TESObjectREFR* target, Cell* cell, UInt32 flags)
{
	assert(!cell && target && !target->actor);
	++creates;
	lastFlags = flags;
	lastTarget = target;
	if (resetAt == 1) Reset();
	TESPackage* package = &packages[packageCount++];
	package->refID = 0xFF000900 + packageCount;
	baseProcess->package = package;
	return package;
}
namespace Drivables {
	constexpr UInt32 kAddr_PlaceAtMe = 0x5C4B30;
	UInt32 SpawnedActorWorld() { return world; }
	UInt32 RideVehicleForDriver(UInt32 id) { return id && id == ridingID ? 0x77 : 0; }
	UInt32 RideDriverForVehicle(UInt32 id) { return id && id == riddenID ? 0x78 : 0; }
	UInt32 GetPlayerVehicle() { return playerRideID; }
	namespace SeatOccupancy { bool IsSeatedOccupant(UInt32 id) { return id && id == seatedID; } }
	namespace JourneyStops {
		TESObjectREFR* Marker(UInt32 id)
		{
			TESForm* form = id ? LookupForm(id) : nullptr;
			return form && !form->actor && !form->deleted && !form->disabled ? (TESObjectREFR*)form : nullptr;
		}
	}
	bool HorseWhistleSameSpace(TESObjectREFR* a, TESObjectREFR* b)
	{
		if (!a->parentCell || !b->parentCell) return false;
		if (a->parentCell->interior) return a->parentCell == b->parentCell;
		return !b->parentCell->interior && a->parentCell->worldSpace == b->parentCell->worldSpace;
	}
	void MoveToRef(TESObjectREFR* ref, TESObjectREFR* target, float x, float y, float z)
	{
		ref->position = {target->position.x + x, target->position.y + y, target->position.z + z};
		ref->parentCell = target->parentCell;
	}
	bool SafeDeleteSpawnedRef(TESObjectREFR* ref, float = 2.0f)
	{
		assert(!ref->actor && ref->baseForm == &xmarker && !ref->deleted);
		ref->deleted = true;
		++deletes;
		return true;
	}
}
void Log(const char* format, ...) { assert(!strncmp(format, "steps aside: ", 13)); }
'''

checks = r'''
using namespace Drivables;
const NiVector3 kVerge = {400, 0, 0};
void Reset() { RiderStepsAside::Reset(); }
void Fresh()
{
	RiderStepsAside::Reset();
	for (unsigned i = 0; i < kRiders; i++) {
		riders[i] = {};
		processes[i] = {};
		riders[i].refID = 0xFF000010 + i;
		riders[i].actor = true;
		riders[i].baseProcess = &processes[i];
	}
	player = {};
	markerCount = packageCount = creates = stops = deletes = seatedID = ridingID = riddenID = playerRideID = 0;
	resetAt = -1;
	lastFlags = ~0u;
	lastTarget = nullptr;
	world = 1;
}
unsigned Live() { unsigned count = 0; for (unsigned i = 0; i < markerCount; i++) count += !markers[i].deleted; return count; }
void Step(float seconds) { for (long n = lround(seconds * 10); n > 0; n--) RiderStepsAside::Update(.1f); }
Actor& Ask(unsigned i = 0, NiVector3 verge = kVerge) { RiderStepsAside::Ask(riders[i].refID, verge); RiderStepsAside::Update(.001f); return riders[i]; }

int main()
{
	Fresh();
	for (int i = 0; i < 20; i++) Ask();
	Step(.5f);
	for (int i = 0; i < 20; i++) Ask();
	assert(creates == 1 && markerCount == 1 && processes[0].package);
	assert(lastTarget == &markers[0] && markers[0].position.x == 400 && markers[0].position.y == 0);
	assert(!(lastFlags & kAlwaysRun) && lastFlags == 0);

	for (int gate = 0; gate < 17; gate++) {
		Fresh();
		Actor& r = riders[0];
		NiVector3 verge = kVerge;
		switch (gate) {
		case 0: r.lifeState = Actor::kLifeState_Dead; break;
		case 1: r.combat = true; break;
		case 2: r.sitSleep = 3; break;
		case 3: seatedID = r.refID; break;
		case 4: ridingID = r.refID; break;
		case 5: r.knocked = true; break;
		case 6: r.isTalking = 1; break;
		case 7: r.talkedToActor = &player; break;
		case 8: verge = {1600, 0, 0}; break;
		case 9: r.parentCell = &elsewhere; elsewhere.worldSpace = &zion; break;
		case 10: r.disabled = true; break;
		case 11: r.deleted = true; break;
		case 12: r.parentCell = &inside; inside.interior = true; break;
		case 13: r.isTeammate = true; break;
		case 14: player.refID = r.refID; player.actor = true; player.baseProcess = r.baseProcess; r.refID = 0; break;
		case 15: riddenID = r.refID; break;
		case 16: playerRideID = r.refID; break;
		}
		RiderStepsAside::Ask(gate == 14 ? player.refID : r.refID, verge);
		RiderStepsAside::Update(.001f);
		assert(!creates && !markerCount);
	}
	Fresh();
	Ask(0, {1499, 0, 0});
	assert(creates == 1);
	Fresh();
	Ask(0, {50, 0, 0});
	assert(!creates);

	Fresh();
	Ask();
	Step(1);
	riders[0].position = {380, 10, 0};
	Step(.1f);
	assert(stops == 1 && !processes[0].package && Live() == 1);
	Ask();
	Step(29.5f);
	Ask();
	assert(creates == 1 && Live() == 1);
	Step(.6f);
	assert(Live() == 0 && deletes == 1);
	riders[0].position = {0, 0, 0};
	Ask();
	assert(creates == 2 && markerCount == 2 && Live() == 1);

	Fresh();
	Ask();
	Step(19.8f);
	assert(processes[0].package && !stops);
	Step(.3f);
	assert(!processes[0].package && stops == 1);
	Step(29.5f);
	Ask();
	assert(creates == 1);
	Step(.6f);
	Ask();
	assert(creates == 2);

	Fresh();
	Ask();
	TESPackage foreign;
	processes[0].package = &foreign;
	Step(.1f);
	assert(!stops && processes[0].package == &foreign);
	Ask();
	assert(creates == 1);

	for (int gate = 0; gate < 5; gate++) {
		Fresh();
		Ask();
		if (gate == 0) riders[0].combat = true;
		if (gate == 1) riders[0].lifeState = Actor::kLifeState_Dead;
		if (gate == 2) riders[0].sitSleep = 3;
		if (gate == 3) riders[0].deleted = true;
		if (gate == 4) riders[0].isTeammate = true;
		Step(.1f);
		assert(stops == (gate == 3 ? 0u : 1u));
		Step(30.1f);
		assert(Live() == 0);
	}

	Fresh();
	for (unsigned i = 0; i < kRiders; i++) Ask(i);
	assert(creates == 8 && markerCount == 8);
	for (unsigned i = 8; i < kRiders; i++) assert(!processes[i].package);
	Step(20.1f);
	for (unsigned i = 0; i < kRiders; i++) Ask(i);
	assert(creates == 8);
	Step(30.1f);
	assert(Live() == 0);
	for (unsigned i = 8; i < kRiders; i++) Ask(i);
	assert(creates == 12 && Live() == 4);

	Fresh();
	Ask();
	world = 2;
	processes[0].package = nullptr;
	Step(.1f);
	assert(!deletes && !stops);
	Ask();
	assert(creates == 2);

	Fresh();
	resetAt = 0;
	Ask();
	assert(!creates && deletes == 1 && Live() == 0);
	Fresh();
	resetAt = 1;
	Ask();
	assert(creates == 1 && stops == 1 && !processes[0].package && deletes == 1 && Live() == 0);
	Step(.1f);
	Ask();
	assert(creates == 2);

	Fresh();
	Ask(0, {NAN, 0, 0});
	RiderStepsAside::Update(NAN);
	RiderStepsAside::Update(-1);
	assert(!creates);
	//the long form sends a rider from beyond a step's reach and walks him for the patience it was given
	Fresh();
	assert(!RiderStepsAside::Ask(riders[0].refID, NiVector3{3000, 0, 0}) && !RiderStepsAside::Walking(riders[0].refID));
	assert(RiderStepsAside::Ask(riders[0].refID, NiVector3{3000, 0, 0}, 4000, 60) && RiderStepsAside::Walking(riders[0].refID));
	assert(!RiderStepsAside::Ask(riders[0].refID, NiVector3{3000, 0, 0}, 4000, 60));
	RiderStepsAside::Update(.001f);
	Step(30);
	assert(RiderStepsAside::Walking(riders[0].refID));
	Step(31);
	assert(!RiderStepsAside::Walking(riders[0].refID));
	puts("steps aside: one walking order per rider, unfit and far riders left, arrival, patience, cooldown, long orders, table bound and resets passed");
}
'''

production = block(source, 'namespace Drivables::RiderStepsAside {') + '\n'
with tempfile.TemporaryDirectory(prefix='steps-aside-') as tmp:
    cpp, exe = Path(tmp) / 'steps.cpp', Path(tmp) / 'steps'
    cpp.write_text(fixture + production + checks)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-no-pie', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
