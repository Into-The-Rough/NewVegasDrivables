"""Exercise production traffic tracking: a parked pair stays a traffic ride and remounts as one,
a taken ride hands its rider to the leftovers with its partner, ended rides record both partners
and an orphaned rider retires through the ledger instead of a direct delete."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
traffic = (root / 'drivables/Traffic.cpp').read_text()
brain = (root / 'drivables/RiderBrain.cpp').read_text()


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


car = traffic[traffic.index('\t\tstruct TrafficCar'):traffic.index('\t\tstatic bool s_enabled')]

fixture = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "drivables/UnderFire.h"
#include "drivables/RideStop.h"
#include "drivables/PopulationRules.h"
#include <map>
#include <string>
#include <tuple>
#include <vector>
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct NiVector3 { float x = 0, y = 0, z = 0; };
struct TESForm { UInt32 refID = 0; };
struct TESObjectREFR : TESForm { NiVector3 position; bool actor = false; bool IsActor() { return actor; } };
enum { kAVCode_Confidence=1 };
struct Actor : TESObjectREFR { struct { float confidence=2; unsigned reads=0; float GetActorValue(unsigned code) { assert(code==kAVCode_Confidence);++reads;return confidence; } } avOwner; bool isInCombat = false, dead = false; TESObjectREFR* combatTarget = nullptr; bool GetDead() { return dead; } };
struct PlayerCharacter : Actor {};
struct Config { float rungs[4] = { 0, 0, 0, 0 }; };
namespace HorseGaitPolicy { float CruiseMS(const Config& c, unsigned rung, bool ladder) { assert(ladder); return rung < 4 ? c.rungs[rung] : 0; } }
namespace Drivables {
 namespace MountedTravellers { unsigned count=0; unsigned ActiveCount() { return count; } unsigned LoadedCount() { return count; } }
	struct { bool horseGaitLadder = true; } s_cfgGlobal;
	enum RideSource : UInt8 { kRide_Hotkey = 0, kRide_Script = 1, kRide_Traffic = 2 };
	enum RideState : UInt32 { kState_None = 0, kState_Wander = 3 };
	struct RideRequest { TESObjectREFR* vehicle = nullptr; Actor* driver = nullptr; UInt8 source = kRide_Script; UInt32 groupLeaderVehID = 0; float cruise = 0; float aggression = 1; };
	void SetRideAggression(UInt32, float) {}
	std::map<UInt32, TESObjectREFR*> refs;
	std::map<UInt32, bool> sessions, retained, parked, inView, wrecked, pending, unloaded;
	bool AiVehicleAlive(TESObjectREFR* v) { return v && !wrecked[v->refID]; }
	std::map<UInt32, bool> horses; Config horseProfile;
	bool IsLivingMountActor(TESObjectREFR* r) { return r && horses[r->refID]; }
	Config* ProfileForVehicle(TESObjectREFR*) { return &horseProfile; }
	namespace RideRequests { bool Contains(UInt32 id) { return pending[id]; } }
	std::map<UInt32, UInt32> riding;
	std::map<UInt32, bool> dryTanks;
	std::vector<std::string> events;
	std::vector<std::tuple<UInt32, int, bool, UInt32>> added;
	template <class... A> void Log(const char*, A...) {}
	UInt32 RideStateForVehicle(UInt32 id) { return sessions[id] ? kState_Wander : kState_None; }
	UInt32 RideVehicleForDriver(UInt32 id) { return riding.count(id) ? riding[id] : 0; }
	bool exposed=true; bool RideIsExposed(UInt32) { return exposed; }
	std::vector<std::pair<UInt32, float>> cruises;
	bool SetRideCruise(UInt32 id, float cruise) { cruises.emplace_back(id, cruise); return true; }
	bool StopRideByVehicle(UInt32 id, bool) { events.push_back("stop:" + std::to_string(id)); return true; }
	std::vector<RideStop::Reason> reasons;
	bool RequestRideDismount(UInt32 id, RideStop::Reason reason) { events.push_back("stop:" + std::to_string(id)); reasons.push_back(reason); return true; }
	bool SafeDeleteSpawnedRef(TESObjectREFR* ref, float = 2.0f) { events.push_back("delete:" + std::to_string(ref->refID)); return true; }
	namespace TrafficGates { bool DespawnHeld() { return false; } }
	namespace OneBody { void ForgetHull(UInt32) {} bool IsHull(UInt32) { return false; } float MaxHealth(UInt32) { return 0; } float Health(UInt32) { return 0; } void Relocate(TESObjectREFR*, const NiVector3&, float) {} }
	namespace PatrolRoads { void Unbind(UInt32) {} bool GaveUp(UInt32) { return false; } bool EndedStuck(UInt32) { return false; } }
	namespace PatrolHalts { std::map<UInt32, bool> halted; bool Halted(UInt32 id) { return halted[id]; } }
	namespace Encounters { void NoteLeaderDead(UInt32, UInt32, bool) {} }
	namespace NativeOwnership { void StartCombatWith(Actor*, Actor*) {} }
	namespace VehicleAccess { bool IsRetained(UInt32 id) { return retained[id]; } void Forget(UInt32 id) { events.push_back("access:" + std::to_string(id)); } }
	namespace HorseOwnership { void Forget(UInt32 id) { events.push_back("horse:" + std::to_string(id)); retained[id] = false; } }
	namespace SpawnSafety { bool InView(TESObjectREFR* ref) { return inView[ref->refID]; } }
	namespace TrafficNotices { unsigned ended = 0; void Ended(TESObjectREFR*, TESObjectREFR*, const char*) { ++ended; } }
	namespace RiderJourneys { void Census(UInt32&, UInt32&, UInt32&) {} UInt32 RideOf(UInt32) { return 0; } }
	namespace TrafficLeftovers {
		enum Kind : UInt8 { kLeftover = 0, kRetiree = 1, kAbandoned = 2 };
		void Add(UInt32 id, Kind kind, bool vehicle, UInt32 partner = 0) { added.emplace_back(id, (int)kind, vehicle, partner); }
		void Forget(UInt32 id) { events.push_back("ledger:" + std::to_string(id)); }
		std::vector<UInt32> blocking;
		void NoteBlocking(UInt32 id) { blocking.push_back(id); }
	}
	namespace Trailer { UInt32 TrailerOf(UInt32) { return 0; } }
	namespace TowedRigs { std::vector<UInt32> left; void Leave(UInt32 trailer, UInt32, UInt8) { if (trailer) left.push_back(trailer); } }
	namespace RideCrews {
		constexpr UInt32 kSeats = 3;
		std::vector<std::pair<UInt32, int>> left;
		void Leave(UInt32 vehicle, UInt8 kind) { left.emplace_back(vehicle, (int)kind); }
		UInt32 Members(UInt32, UInt32 (&out)[kSeats]) { out[0] = out[1] = out[2] = 0; return 0; }
		bool Order(UInt32, UInt32, UInt32, UInt32) { return true; }
		void Forget(UInt32) {}
	}
	namespace InsaneMode {
		constexpr UInt32 kQuestTag = 0x494E534E;
		void ForgetRef(UInt32) {}
		bool OwnsVehicle(UInt32) { return false; }
	}
	namespace RiderBrain {
		bool IsParked(UInt32 npc, UInt32 veh) { return parked[npc] && veh; }
		void NoteParked(UInt32, UInt32) {}
		void NoteUnseated(UInt32, UInt32) {}
		void ForgetParked(UInt32 npc) { if (parked[npc]) events.push_back("unpark:" + std::to_string(npc)); parked[npc] = false; }
		@FIGHTING@
	}
	namespace Traffic {
'''

body = r'''
		static std::vector<TrafficCar> s_cars;
		static float s_despawnDistance = 12000.0f;
		static UInt32 s_horseGait = 2;
		static UInt32 s_horseTowGait = 1;
		static float RideCruise(TESObjectREFR* veh);
		static TESObjectREFR* ResolveRef(UInt32 id) { return refs.count(id) ? refs[id] : nullptr; }
		static float Dist2(const NiVector3& a, const NiVector3& b) { float dx = a.x - b.x, dy = a.y - b.y; return dx * dx + dy * dy; }
		static float Frand(float lo, float hi) { return lo + (hi - lo) * (float)rand() / (float)RAND_MAX; }
		static void BindFlee(TrafficCar&, TESObjectREFR*, Actor*) {}
		static bool LoadedNear(UInt32 id) { return !unloaded[id]; }
		static bool NearGridEdge(const NiVector3&) { return false; }
		struct TrafficCar;
		static void WalkOn(const TrafficCar&, TESObjectREFR*) {}
		static bool TankDry(UInt32 id) { return dryTanks[id]; }
'''

tests = r'''
	}
}
using namespace Drivables;
static PlayerCharacter pc;
static TESObjectREFR veh; static Actor rider;
static void Fresh() {
 MountedTravellers::count=0;exposed=true;
	horses.clear(); horseProfile = {}; refs.clear(); unloaded.clear(); sessions.clear(); retained.clear(); parked.clear(); inView.clear(); wrecked.clear(); pending.clear(); riding.clear(); events.clear(); reasons.clear(); added.clear(); dryTanks.clear(); PatrolHalts::halted.clear();
	Traffic::s_cars.clear();
	veh = {}; veh.refID = 0xFF000001; rider = {}; rider.refID = 0xFF000002; rider.actor = true;
	refs[veh.refID] = &veh; refs[rider.refID] = &rider;
	Traffic::s_cars.push_back({ veh.refID, rider.refID, false, false, 0x1234, false, 0xFF000009 });
}
static void Tick() { Traffic::UpdateTracked(&pc); }
int main() {
	for(bool open : {false,true}) for(bool driverHit : {false,true}) {
		Fresh();exposed=open;rider.avOwner.confidence=1;rider.isInCombat=true;sessions[veh.refID]=true;
		Traffic::NoteAttacked(driverHit?rider.refID:veh.refID);Tick();
		assert(Traffic::s_cars[0].response==UnderFire::kFlee&&!Traffic::s_cars[0].stopRequested);
		assert(events.empty());
	}
	Fresh();sessions[veh.refID]=true;Traffic::s_cars[0].huntTargetID=99;
	Traffic::NoteAttacked(veh.refID);for(unsigned i=0;i<100;++i)Tick();
	assert(rider.avOwner.reads==1&&Traffic::s_cars[0].response==UnderFire::kUnrolled);
	Fresh();Traffic::NoteAttacked(0);Traffic::NoteAttacked(0x123456);assert(!Traffic::s_cars[0].attacked);
	// a pair that stepped off stays tracked, keeps its quest data and remounts as traffic
	Fresh(); parked[rider.refID] = true; Traffic::s_cars[0].attacked = true; Traffic::s_cars[0].stopRequested = true;
	Tick(); Tick();
	assert(Traffic::s_cars.size() == 1 && added.empty());
	assert(!Traffic::s_cars[0].attacked && !Traffic::s_cars[0].stopRequested);
	RideRequest request; request.vehicle = &veh; request.driver = &rider;
	assert(Traffic::AdoptRemount(request) && request.source == kRide_Traffic && request.groupLeaderVehID == 0xFF000009);
	assert(request.cruise == 0);
	horses[veh.refID] = true; horseProfile.rungs[2] = 9.5f; RideRequest horse; horse.vehicle = &veh; horse.driver = &rider;
	assert(Traffic::AdoptRemount(horse) && horse.cruise == 9.5f);
	assert(Traffic::RideOfRider(rider.refID) == veh.refID && Traffic::RideOfRider(0) == 0);
	Actor stranger; stranger.refID = 0xFF000003; RideRequest other; other.vehicle = &veh; other.driver = &stranger;
	assert(!Traffic::AdoptRemount(other) && other.source == kRide_Script);
	parked[rider.refID] = false; sessions[veh.refID] = true; Tick();
	assert(Traffic::s_cars.size() == 1 && added.empty());

	// a parked pair the player has left far behind retires and stops being watched
	Fresh(); parked[rider.refID] = true; veh.position.x = 20000;
	inView[veh.refID] = true; Tick(); assert(Traffic::s_cars.size() == 1);
	inView[veh.refID] = false; Tick();
	assert(Traffic::s_cars.empty() && added.size() == 2 && events.back() == "unpark:" + std::to_string(rider.refID));
	assert(added[0] == std::make_tuple(veh.refID, 1, true, rider.refID));
	assert(added[1] == std::make_tuple(rider.refID, 1, false, veh.refID));

	// a dead rider is never held as parked, its intact vehicle is abandoned while its corpse stays behind
	Fresh(); parked[rider.refID] = true; rider.dead = true; Tick();
	assert(Traffic::s_cars.empty() && added.size() == 2);
	assert(added[0] == std::make_tuple(veh.refID, 2, true, rider.refID));
	assert(added[1] == std::make_tuple(rider.refID, 0, false, veh.refID));
	// a persistent encounter still leaves both vehicle and dead rider behind
	Fresh(); Traffic::s_cars[0].persistent = true; rider.dead = true; Tick();
	assert(Traffic::s_cars.empty() && added.size() == 2);
	assert(added[0] == std::make_tuple(veh.refID, 0, true, rider.refID));
	assert(added[1] == std::make_tuple(rider.refID, 0, false, veh.refID));

	// a ride the player keeps hands its rider to the ledger with the ride as partner
	Fresh(); retained[veh.refID] = true; parked[rider.refID] = true; Tick();
	assert(Traffic::s_cars.empty() && added.size() == 1 && added[0] == std::make_tuple(rider.refID, 0, false, veh.refID));
	assert(!parked[rider.refID] && events.size() == 1 && events[0] == "unpark:" + std::to_string(rider.refID));
	Fresh(); retained[veh.refID] = true; riding[rider.refID] = veh.refID; Tick();
	assert(Traffic::s_cars.size() == 1 && added.empty());

	// a vanished ride retires its rider through the ledger, never a direct delete
	Fresh(); refs.erase(veh.refID); Tick();
	assert(Traffic::s_cars.empty() && events.size() == 1 && events[0] == "access:" + std::to_string(veh.refID));
	assert(added.size() == 1 && added[0] == std::make_tuple(rider.refID, 1, false, 0u));

	// a stale combat target is not a fight, the in-combat flag is, and the fight is remembered
	Fresh(); sessions[veh.refID] = true; Actor foe; foe.refID = 0xFF000004; rider.combatTarget = &foe;
	Tick(); assert(events.empty() && !Traffic::s_cars[0].fought);
	rider.isInCombat = true; Tick();
	assert(events.size() == 1 && events[0] == "stop:" + std::to_string(veh.refID) && Traffic::s_cars[0].fought);
	assert(reasons.size() == 1 && reasons[0] == RideStop::Reason::Urgent);
	// a ride still pulling up is asked once, nothing re-requests or retires it while its stop takes seconds
	for (int t = 0; t < 30; ++t) Tick();
	veh.position.x = 20000; Tick();
	assert(events.size() == 1 && Traffic::s_cars.size() == 1 && added.empty());

	// a ride holding a bank or waiting for one is riding, a parked pair is parked, a ride still stopping is neither
	Fresh(); { auto c = Traffic::Count(); assert(c.riding == 0 && c.parked == 0 && c.total == 1); }
	parked[rider.refID] = true; { auto c = Traffic::Count(); assert(c.riding == 0 && c.parked == 1); }
	parked[rider.refID] = false; pending[veh.refID] = true; assert(Traffic::Count().riding == 1);
	pending[veh.refID] = false; sessions[veh.refID] = true; assert(Traffic::Count().riding == 1);

	// parked pairs hold slots of their own: parked pairs in town never halt a riding budget of 2
	{
		using C = Traffic::Census;
		assert(Traffic::HasRoom(C{ 0, 2, 2 }, 2) && Traffic::HasRoom(C{ 1, 2, 3 }, 2));
		assert(!Traffic::HasRoom(C{ 2, 2, 4 }, 2) && Traffic::HasRoom(C{ 1, 3, 4 }, 2));
		// parked pairs never fill the riding budget, only the clutter ceiling
		assert(Traffic::HasRoom(C{ 0, 3, 3 }, 1) && !Traffic::HasRoom(C{ 0, 6, 6 }, 1));
		assert(Traffic::HasRoom(C{ 0, 0, 0 }, 2) && !Traffic::HasRoom(C{ 2, 0, 2 }, 2));
		// rides still stopping block past the wreck slots, the parked slots widen that ceiling
		assert(Traffic::HasRoom(C{ 1, 0, 4 }, 2) && !Traffic::HasRoom(C{ 1, 0, 5 }, 2));
		assert(Traffic::HasRoom(C{ 1, 2, 6 }, 2) && !Traffic::HasRoom(C{ 1, 2, 7 }, 2));
		assert(!Traffic::HasRoom(C{ 0, 0, 0 }, 0) && !Traffic::HasRoom(C{ 0, 2, 2 }, 0));
	}

	// a group stops holding its slot once its vehicles have stood still past fGroupStillSeconds, moving resets it
	Fresh(); sessions[veh.refID] = true; Traffic::s_cars[0].budget = PopulationRules::kBudgetGroup; assert(Traffic::GroupsNear() == 1);
	Traffic::s_cars[0].still = 1000; assert(Traffic::GroupsNear() == 0);
	Traffic::s_cars[0].anchored = true; Traffic::s_cars[0].anchor = veh.position; veh.position.x += 500;
	Traffic::TrackStillness(1.0f); assert(Traffic::s_cars[0].still == 0 && Traffic::GroupsNear() == 1);
	Traffic::TrackStillness(1.0f); assert(Traffic::s_cars[0].still == 1.0f);
	// a patrol halted between its legs holds its slot off its ride and its stand is never a stall
	Fresh(); Traffic::s_cars[0].budget = PopulationRules::kBudgetGroup; assert(Traffic::GroupsNear() == 0);
	PatrolHalts::halted[veh.refID] = true; assert(Traffic::GroupsNear() == 1);
	for (int s = 0; s < 500; ++s) Traffic::TrackStillness(1.0f);
	assert(Traffic::s_cars[0].still == 0 && Traffic::GroupsNear() == 1);

	// a combat dismount parks the pair, the fight survives the park and a far fought pair whose rider lived retires
	Fresh(); sessions[veh.refID] = true; rider.isInCombat = true; Tick();
	assert(Traffic::s_cars[0].fought && Traffic::s_cars[0].stopRequested);
	sessions[veh.refID] = false; rider.isInCombat = false; parked[rider.refID] = true; Tick();
	assert(Traffic::s_cars.size() == 1 && added.empty() && Traffic::s_cars[0].fought);
	veh.position.x = 20000; Tick();
	assert(Traffic::s_cars.empty() && added.size() == 2);
	assert(added[0] == std::make_tuple(veh.refID, 1, true, rider.refID) && added[1] == std::make_tuple(rider.refID, 1, false, veh.refID));
	//a pair that rode retires as it always did, one whose ride never began goes the moment it is unseen
	Fresh(); TrafficLeftovers::blocking.clear(); sessions[veh.refID] = true; Tick(); sessions[veh.refID] = false; Tick();
	assert(Traffic::s_cars.empty() && added.size() == 2 && TrafficLeftovers::blocking.empty());
	Fresh(); Tick();
	assert(Traffic::s_cars.empty() && added.size() == 2 && std::get<1>(added[0]) == 1);
	assert(TrafficLeftovers::blocking == std::vector<UInt32>({veh.refID, rider.refID}));
	TrafficLeftovers::blocking.clear();

	// a rider that gave up and stepped off is not watched to remount, the pair ends abandoned
	Fresh(); sessions[veh.refID] = true; Traffic::s_cars[0].gaveUp = true; Traffic::s_cars[0].stopRequested = true;
	sessions[veh.refID] = false; parked[rider.refID] = true; Tick();
	assert(Traffic::s_cars.empty() && added.size() == 2 && std::get<1>(added[0]) == 2);

	// a ride whose tank ran dry gives up like one that went nowhere, its rider gets out and the pair ends abandoned
	Fresh(); sessions[veh.refID] = true; dryTanks[veh.refID] = true; Tick();
	assert(Traffic::s_cars[0].gaveUp && Traffic::s_cars[0].stopRequested && events.size() == 1 && events[0] == "stop:" + std::to_string(veh.refID));
	assert(reasons.size() == 1 && reasons[0] == RideStop::Reason::Calm);
	sessions[veh.refID] = false; Tick();
	assert(Traffic::s_cars.empty() && added.size() == 2 && std::get<1>(added[0]) == 2);

	// a pair that fought, remounted and rode out of range retires with its rider instead of leaving an empty ride
	Fresh(); sessions[veh.refID] = true; Traffic::s_cars[0].fought = true; veh.position.x = 20000; Tick();
	assert(events.size() == 1 && events[0] == "stop:" + std::to_string(veh.refID) && !Traffic::s_cars[0].fought);
	sessions[veh.refID] = false; Tick();
	assert(Traffic::s_cars.empty() && added.size() == 2);
	assert(added[0] == std::make_tuple(veh.refID, 1, true, rider.refID) && added[1] == std::make_tuple(rider.refID, 1, false, veh.refID));

	// a ride hit while parked remembers it, the rider is unparked once the horse is dead and both stay
	Fresh(); parked[rider.refID] = true; Traffic::NoteAttacked(veh.refID); Tick();
	assert(Traffic::s_cars.size() == 1 && !Traffic::s_cars[0].attacked && Traffic::s_cars[0].fought);
	Fresh(); parked[rider.refID] = true; wrecked[veh.refID] = true; Tick(); assert(Traffic::s_cars.size() == 1);
	parked[rider.refID] = false; Tick();
	assert(Traffic::s_cars.empty() && added.size() == 2 && std::get<1>(added[0]) == 0);

	// a spawn on a recycled created refid drops every record the freed ref left under it
	Fresh(); retained[0xFF000050] = true; parked[0xFF000050] = true;
	Traffic::ForgetRecycledID(0xFF000050);
	assert(!retained[0xFF000050] && !parked[0xFF000050]);
	assert(events == std::vector<std::string>({ "horse:4278190160", "access:4278190160", "ledger:4278190160", "unpark:4278190160" }));
	events.clear(); Traffic::ForgetRecycledID(0x00012345); assert(events.empty());

	// an ordinary ended ride retires with partners recorded
	Fresh(); Tick();
	assert(added.size() == 2 && added[0] == std::make_tuple(veh.refID, 1, true, rider.refID));
	Fresh(); Traffic::s_cars.clear(); MountedTravellers::count=2;
 auto shared=Traffic::Count(); assert(shared.total==2 && shared.riding==2 && !Traffic::HasRoom(shared,2));
 MountedTravellers::count=1; assert(Traffic::HasRoom(Traffic::Count(),2));
	// only ordinary rides loaded near the player count, a far ride or a group member leaves the rider budget alone
	Fresh(); sessions[veh.refID] = true; assert(Traffic::Count().riding == 1 && !Traffic::HasRoom(Traffic::Count(), 1));
	unloaded[veh.refID] = true; assert(Traffic::Count().total == 0 && Traffic::HasRoom(Traffic::Count(), 1));
	pending[veh.refID] = true; assert(Traffic::Count().riding == 1);
	pending[veh.refID] = false; unloaded[veh.refID] = false; Traffic::s_cars[0].budget = PopulationRules::kBudgetGroup;
	assert(Traffic::Count().total == 0 && Traffic::HasRoom(Traffic::Count(), 1));
 puts("traffic tracking: parked pair kept and adopted, far parked pair retired, dead rider, taken ride, vanished ride, partners and parked slots passed");
}
'''

engage = re.search(r'\t\tconstexpr float kEngageOnFoot = [^;]+;', traffic)[0] + '\n'
code = fixture.replace('@FIGHTING@', block(brain, 'bool Fighting(Actor* rider)')) + engage + car + body + block(traffic, 'static void UpdateTracked(PlayerCharacter* pc)') + '\n'
code += block(traffic, 'void ForgetRecycledID(UInt32 refID)') + '\n' + block(traffic, 'static float RideCruise(TESObjectREFR* veh)') + '\n' + block(traffic, 'static bool HoldsBank(') + '\n'
code += re.search(r'\t\tconstexpr UInt32 kWreckSlots = \d+;', traffic)[0] + '\n' + re.search(r'\t\tconstexpr UInt32 kParkedSlots = \d+;', traffic)[0] + '\n' + block(traffic, 'struct Census {') + ';\n'
code += block(traffic, 'static Census Count()') + '\n' + block(traffic, 'static bool HasRoom(') + '\n'
code += 'static float s_groupStill = 120.0f;\n' + re.search(r'\t\tconstexpr float kMoveRadius = [\d.]+f;', traffic)[0] + '\n'
code += block(traffic, 'static void TrackStillness(float dt)') + '\n' + block(traffic, 'static bool Live(const TrafficCar& car)') + '\n' + block(traffic, 'UInt32 GroupsNear()') + '\n'
code += block(traffic, 'UInt32 RideOfRider(UInt32 riderRefID)') + '\n' + block(traffic, 'bool AdoptRemount(RideRequest& request)') + '\n' + block(traffic, 'void NoteAttacked(UInt32 vehRefID)')
code += tests
try_mount = block(brain, 'static bool TryMount(')
# every ref the spawner creates sheds the records of the freed ref whose id it reuses, before anything reads them
spawn = block(traffic, 'bool SpawnRide(')
assert spawn.index('ForgetRecycledID(veh->refID);') < spawn.index('OneBody::EnsureHull(veh)')
assert spawn.index('ForgetRecycledID(spawned->refID);') < spawn.index('TrafficOwnership::Assign(veh, driver)')
# one predicate for "this rider is fighting" across the dismount, the hunt and the remount
assert 'combatTarget' not in block(traffic, 'static void UpdateTracked(PlayerCharacter* pc)')
assert 'Fighting(npc)' in block(brain, 'static bool WantsToRide(') and 'isInCombat' not in block(brain, 'static bool WantsToRide(')
assert 'Fighting(driver)' in block(brain, 'bool Decide(') and 'isInCombat' not in block(brain, 'bool Decide(')
assert try_mount.index('Traffic::AdoptRemount(request)') < try_mount.index('StartRide(request')
assert try_mount.index('request.source = kRide_Script') < try_mount.index('Traffic::AdoptRemount(request)')

with TemporaryDirectory(prefix='traffic-tracking-') as directory:
    path = Path(directory)
    (path / 'test.cpp').write_text(code)
    for mode, flags in [('release', ['-O2']), ('sanitised', ['-O1', '-g', '-fsanitize=address,undefined',
                                                            '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = path / mode
        subprocess.run(['g++', '-std=c++17', '-Wall', '-Wno-unused-function', *flags,
                        '-I', str(root), str(path / 'test.cpp'), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
