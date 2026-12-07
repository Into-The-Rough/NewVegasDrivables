"""Exercise the production parked-rider watch: a rider is only kept beside a ride it can get back on,
dead horses, wrecked hulls and deleted or disabled refs are forgotten, and the cooldown retry still
runs for a rideable pair."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
brain = (root / 'drivables/RiderBrain.cpp').read_text()


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


constants = '\n'.join(line for line in brain.splitlines()
                      if re.match(r'\s*constexpr (float|UInt32) k', line))
state = brain[brain.index('\t\tstruct Parked {'):brain.index('\t\tstatic bool s_residentsResolved')]

fixture = r'''
#include <cassert>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct TESObjectCELL {};
struct TESForm { UInt32 refID = 0; bool actor = false; bool IsActor() { return actor; } };
struct TESObjectREFR : TESForm {
	TESObjectCELL* parentCell = nullptr; NiVector3 position; bool deleted = false, disabled = false;
	bool IsDeleted() { return deleted; } bool GetDisabled() const { return disabled; }
};
struct Actor : TESObjectREFR { bool dead = false; bool GetDead() { return dead; } };
namespace Drivables {
	std::map<UInt32, TESObjectREFR*> forms;
	std::map<UInt32, bool> wrecked;
	std::vector<std::string> mounts;
	bool mountWorks = false;
	TESForm* LookupForm(UInt32 id) { auto it = forms.find(id); return it == forms.end() ? nullptr : it->second; }
	template <class... A> void Log(const char*, A...) {}
	bool AiVehicleAlive(TESObjectREFR* v) { return v && v->parentCell && !wrecked[v->refID]; }
	std::map<UInt32, bool> retained;
	std::map<UInt32, bool> barred, journeyRide, cab;
	std::map<UInt32, UInt32> ridden, driving, journeyRider;
	namespace VehicleAccess { bool IsRetained(UInt32 id) { return retained[id]; }
		bool NpcMayUse(TESObjectREFR* v, Actor*) { return !barred[v->refID]; } }
	enum RideState : UInt32 { kState_None = 0, kState_Wander = 3 };
	UInt32 RideStateForVehicle(UInt32 id) { return ridden[id]; }
	UInt32 RideVehicleForDriver(UInt32 id) { return driving[id]; }
	namespace RiderJourneys { bool Owns(UInt32 id) { return journeyRide[id]; } UInt32 RideOf(UInt32 id) { return journeyRider[id]; } }
	namespace RiderWhistle { unsigned calls = 0; void Call(unsigned, unsigned) { ++calls; } }
	namespace MountedTravellers { bool OwnsPair(UInt32, UInt32) { return false; } }
	struct Config { bool exposed = true; };
	bool HasExposedRider(const Config& c) { return c.exposed; }
	static Config astride, closed{false};
	bool IsLivingMountActor(TESObjectREFR* v) { return v->actor; }
	Config* ProfileForVehicle(TESObjectREFR* v) { return cab[v->refID] ? &closed : &astride; }
	struct Listed { UInt32 id, partner; bool vehicle; };
	std::vector<Listed> books;
	namespace TrafficLeftovers { UInt32 List(bool vehicles, UInt32* ids, UInt32* partners, UInt32 capacity) {
		UInt32 n = 0; for (auto& e : books) { if (n == capacity) break; if (e.vehicle != vehicles) continue; ids[n] = e.id; partners[n++] = e.partner; } return n; } }
	std::map<UInt32, float> remountFloor, hullHealth;
	namespace Traffic { float RemountFloor(UInt32 id) { return remountFloor[id]; } }
	namespace OneBody {
		bool IsHull(UInt32 id) { return hullHealth.count(id) != 0; }
		float Health(UInt32 id) { return hullHealth[id]; }
		float MaxHealth(UInt32) { return 100; }
	}
	namespace RiderBrain {
'''

body = r'''
		static TESObjectREFR* AsRef(TESForm* form) { return (TESObjectREFR*)form; }
		static bool fighting = false;
		static bool Fighting(Actor*) { return fighting; }
		enum { kMenuType_Dialog };
		static bool MENU_VISIBILITY[1];
		static float lastReach = 0;
		static bool TryMount(Actor* npc, TESObjectREFR* veh, const char*, float reach, bool = false)
		{
			lastReach = reach;
			mounts.push_back(std::to_string(npc->refID) + ">" + std::to_string(veh->refID));
			return mountWorks;
		}
'''

tests = r'''
	}
}
using namespace Drivables;
static TESObjectCELL cell; static Actor npc; static Actor horse;
static void Fresh() {
	RiderBrain::s_parkedCount = 0; forms.clear(); wrecked.clear(); retained.clear(); mounts.clear(); mountWorks = false;
	barred.clear(); journeyRide.clear(); cab.clear(); ridden.clear(); driving.clear(); journeyRider.clear(); books.clear();
	remountFloor.clear(); hullHealth.clear(); RiderBrain::fighting = false;
	npc = {}; npc.refID = 0xFF000001; npc.actor = true; npc.parentCell = &cell;
	horse = {}; horse.refID = 0xFF000002; horse.actor = true; horse.parentCell = &cell; horse.position.x = 300;
	forms[npc.refID] = &npc; forms[horse.refID] = &horse;
	RiderBrain::NoteParked(npc.refID, horse.refID);
}
static void Tick() { RiderBrain::UpdateParked(); }
int main() {
	// a rideable pair keeps its watch and retries after the cooldown
	Fresh(); Tick(); Tick(); Tick();
	assert(RiderBrain::IsParked(npc.refID, horse.refID) && mounts.empty());
	Tick(); assert(mounts.size() == 1 && RiderBrain::IsParked(npc.refID, horse.refID));
	mountWorks = true; Tick(); Tick(); Tick(); Tick();
	assert(!RiderBrain::IsParked(npc.refID, horse.refID));

	// a rider thrown far from its ride walks back from anywhere short of forgetting it, looking every tick
	Fresh(); horse.position.x = 4000; Tick(); Tick(); Tick(); Tick();
	assert(mounts.size() == 1 && RiderBrain::lastReach == RiderBrain::kForgetDistance);
	Tick(); assert(mounts.size() == 2 && RiderBrain::IsParked(npc.refID, horse.refID));

	// a rider who stepped off to fight is never tried mid-fight, the first tick after it tries at once
	Fresh(); RiderBrain::fighting = true; Tick(); Tick(); Tick(); Tick(); Tick(); Tick();
	assert(RiderBrain::IsParked(npc.refID, horse.refID) && mounts.empty());
	RiderBrain::fighting = false; mountWorks = true; Tick();
	assert(mounts.size() == 1 && !RiderBrain::IsParked(npc.refID, horse.refID));

	// nobody rides off while the player is in a conversation, the wait starts again when it ends
	Fresh(); mountWorks = true; RiderBrain::MENU_VISIBILITY[RiderBrain::kMenuType_Dialog] = true;
	Tick(); Tick(); Tick(); Tick(); Tick(); Tick();
	assert(RiderBrain::IsParked(npc.refID, horse.refID) && mounts.empty());
	RiderBrain::MENU_VISIBILITY[RiderBrain::kMenuType_Dialog] = false; Tick(); Tick(); Tick();
	assert(RiderBrain::IsParked(npc.refID, horse.refID) && mounts.empty());
	Tick(); assert(mounts.size() == 1 && !RiderBrain::IsParked(npc.refID, horse.refID));

	// a dead horse, a wrecked hull, a deleted or a disabled ride ends the watch at once
	Fresh(); horse.dead = true; wrecked[horse.refID] = true; Tick();
	assert(!RiderBrain::IsParked(npc.refID, horse.refID) && mounts.empty());
	Fresh(); horse.deleted = true; Tick(); assert(!RiderBrain::IsParked(npc.refID, horse.refID));
	Fresh(); horse.disabled = true; Tick(); assert(!RiderBrain::IsParked(npc.refID, horse.refID));
	Fresh(); horse.parentCell = nullptr; Tick(); assert(!RiderBrain::IsParked(npc.refID, horse.refID));

	// a ride the player took is never retried by the rider it was taken from
	Fresh(); retained[horse.refID] = true; Tick(); Tick(); Tick(); Tick();
	assert(!RiderBrain::IsParked(npc.refID, horse.refID) && mounts.empty());

	// a hull a hostile rider bailed out of is never remounted below its floor, above it the watch stays
	Fresh(); remountFloor[horse.refID] = 0.25f; hullHealth[horse.refID] = 20; Tick();
	assert(!RiderBrain::IsParked(npc.refID, horse.refID) && mounts.empty());
	Fresh(); remountFloor[horse.refID] = 0.25f; hullHealth[horse.refID] = 60; Tick();
	assert(RiderBrain::IsParked(npc.refID, horse.refID));

	// the rider's own death or a long walk away still forgets it
	Fresh(); npc.dead = true; Tick(); assert(!RiderBrain::IsParked(npc.refID, horse.refID));
	Fresh(); horse.position.x = 7000; Tick(); assert(!RiderBrain::IsParked(npc.refID, horse.refID));

	// the player starting to mount the ride ends every watch on it, other pairs keep theirs
	Fresh(); Actor other; other.refID = 0xFF000003; other.actor = true; other.parentCell = &cell; forms[other.refID] = &other;
	Actor mare; mare.refID = 0xFF000004; mare.actor = true; mare.parentCell = &cell; forms[mare.refID] = &mare;
	RiderBrain::NoteParked(other.refID, mare.refID);
	RiderBrain::ForgetVehicle(horse.refID);
	assert(!RiderBrain::IsParked(npc.refID, horse.refID) && RiderBrain::IsParked(other.refID, mare.refID));
	Tick(); Tick(); Tick(); Tick();
	for (auto& m : mounts) assert(m.find(std::to_string(horse.refID)) == std::string::npos);
	RiderBrain::ForgetVehicle(0); assert(RiderBrain::IsParked(other.refID, mare.refID));

	// with its own ride gone a rider goes for the nearest ride left free on the road
	Fresh(); TESObjectREFR bike, far; bike.refID = 0xFF000010; bike.parentCell = &cell; bike.position.x = 900;
	far.refID = 0xFF000011; far.parentCell = &cell; far.position.x = 1400; forms[bike.refID] = &bike; forms[far.refID] = &far;
	books = {{far.refID, 0, true}, {bike.refID, 0, true}}; horse.disabled = true; Tick();
	assert(RiderBrain::IsParked(npc.refID, bike.refID));
	// never one out of reach, one being ridden, one somebody waits beside, one it may not use, a journey's or a cab
	auto refused = [&]() { Fresh(); forms[bike.refID] = &bike; books = {{bike.refID, 0, true}}; horse.disabled = true; };
	refused(); bike.position.x = 1600; Tick(); assert(!RiderBrain::IsParked(npc.refID, bike.refID)); bike.position.x = 900;
	refused(); ridden[bike.refID] = kState_Wander; Tick(); assert(!RiderBrain::IsParked(npc.refID, bike.refID));
	refused(); barred[bike.refID] = true; Tick(); assert(!RiderBrain::IsParked(npc.refID, bike.refID));
	refused(); journeyRide[bike.refID] = true; Tick(); assert(!RiderBrain::IsParked(npc.refID, bike.refID));
	refused(); cab[bike.refID] = true; Tick(); assert(!RiderBrain::IsParked(npc.refID, bike.refID));
	refused(); forms[other.refID] = &other; other.position.x = 1000; books = {{bike.refID, other.refID, true}}; Tick();
	assert(!RiderBrain::IsParked(npc.refID, bike.refID));
	other.dead = true; refused(); forms[other.refID] = &other; books = {{bike.refID, other.refID, true}}; Tick();
	assert(RiderBrain::IsParked(npc.refID, bike.refID)); other.dead = false;
	// a rider the books hold who stands on foot unwatched goes back to its own ride, or with that gone to a free one
	Fresh(); RiderBrain::s_parkedCount = 0; books = {{npc.refID, horse.refID, false}}; RiderBrain::AdoptOnFoot();
	assert(RiderBrain::IsParked(npc.refID, horse.refID));
	Fresh(); RiderBrain::s_parkedCount = 0; forms[bike.refID] = &bike; horse.disabled = true;
	books = {{npc.refID, horse.refID, false}, {bike.refID, 0, true}}; RiderBrain::AdoptOnFoot();
	assert(RiderBrain::IsParked(npc.refID, bike.refID));
	// one riding, one on a journey and one with nothing free in reach are left alone
	Fresh(); RiderBrain::s_parkedCount = 0; books = {{npc.refID, horse.refID, false}}; driving[npc.refID] = horse.refID;
	RiderBrain::AdoptOnFoot(); assert(!RiderBrain::s_parkedCount);
	Fresh(); RiderBrain::s_parkedCount = 0; books = {{npc.refID, horse.refID, false}}; journeyRider[npc.refID] = horse.refID;
	RiderBrain::AdoptOnFoot(); assert(!RiderBrain::s_parkedCount);
	Fresh(); RiderBrain::s_parkedCount = 0; books = {{npc.refID, horse.refID, false}}; horse.disabled = true;
	RiderBrain::AdoptOnFoot(); assert(!RiderBrain::s_parkedCount);
	puts("rider brain parked: rideable pair retried, far riders walk back, fighters tried the tick their fight ends, dead, wrecked, deleted, disabled, unloaded, taken and claimed rides forgotten");
}
'''

code = fixture + constants + '\n' + state + body
code += block(brain, 'void NoteParked(UInt32 npcRefID, UInt32 vehRefID)') + '\n'
code += block(brain, 'void NoteUnseated(UInt32 npcRefID, UInt32 vehRefID)') + '\n'
code += block(brain, 'bool ParkedVehicle(UInt32 vehRefID)') + '\n'
code += block(brain, 'bool IsParked(UInt32 npcRefID, UInt32 vehRefID)') + '\n'
code += block(brain, 'void ForgetVehicle(UInt32 vehRefID)') + '\n'
code += block(brain, 'static bool Rideable(TESObjectREFR* veh)') + '\n'
code += block(brain, 'static bool Within(TESObjectREFR* a, TESObjectREFR* b, float reach)') + '\n'
code += block(brain, 'static Actor* OnFoot(UInt32 id)') + '\n'
code += block(brain, 'static TESObjectREFR* FreeRide(Actor* npc, UInt32 except)') + '\n'
code += block(brain, 'static void AdoptOnFoot()') + '\n'
code += block(brain, 'static void UpdateParked()') + tests

with TemporaryDirectory(prefix='rider-brain-parked-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(code)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined',
                                                            '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wno-unused-function', '-Wno-unused-variable', *flags,
                        str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
