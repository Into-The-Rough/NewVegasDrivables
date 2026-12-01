#include "Boundary.h"
#include "GarageAccess.h"
#include <cassert>
#include <cstdio>
#include <type_traits>
#include <initializer_list>
#include <vector>

namespace G = Drivables::GarageAccess;
static constexpr uint32_t normal = 0x01000111, pending = 0x01000D90, raceOnly = 0x01000EEE;
static constexpr uint32_t award = 0x01000DB0, formula = 0x01000BBB, alien = 0x01000AAA;
static constexpr uint32_t firstRef = 0xFF000101, secondRef = 0xFF000102;
static bool debug, configPresent = true, available, formulaAvailable, racing, stored = true;
static const char *safety, *freeSpawn;
static unsigned genericCalls, awardCalls, formulaCalls, retrieveCalls, alienCalls;
static uint32_t retrieved, marked;
static bool parked, markerPlaces = true;
static unsigned markerCalls;

namespace Drivables {
	uint32_t BuiltinVehicleLow(uint32_t base) { return (base >> 24) == 1 ? base & 0xFFFFFF : 0; }
	namespace ConfigMenu {
		bool GetGlobalConfig(Config& cfg)
		{
			cfg.spawnDebug = debug;
			return configPresent;
		}
	}

	namespace CrashMarker {
		bool Place(uint32_t id, Cause cause)
		{
			assert(cause == kLocate);
			++markerCalls;
			marked = id;
			return markerPlaces;
		}
	}

	namespace VehicleGarage {
		bool IsStored(uint32_t) { return stored; }

		bool Parked(uint32_t id)
		{
			assert(id == firstRef || id == secondRef);
			return parked;
		}

		const char* Refusal(uint32_t id)
		{
			assert(id == firstRef || id == secondRef);
			return stored ? nullptr : "VEHICLE STILL IN THE WORLD";
		}

		bool Retrieve(uint32_t id, const char*& failure)
		{
			++retrieveCalls;
			retrieved = id;
			failure = Refusal(id);
			return !failure;
		}
	}

	namespace VehicleAwards {
		bool Handles(uint32_t base) { return base == award; }

		bool Available(uint32_t base) { return base == award && available; }

		const char* Refusal(uint32_t) { return available ? nullptr : "WIN A MOTORCYCLE RACE"; }

		const char* Status(uint32_t) { return available ? "GARAGE AWARD - READY TO COLLECT" : "WIN A MOTORCYCLE RACE"; }

		uint32_t Claim(uint32_t base, const char** failure)
		{
			assert(base == award);
			++awardCalls;
			if (failure) *failure = racing ? "RACE IN PROGRESS" : Refusal(base);
			return !racing && available ? firstRef : 0;
		}
	}

	namespace RaceRewards {
		bool IsFormula(uint32_t base) { return base == formula; }

		const char* Refusal(uint32_t) { return formulaAvailable ? nullptr : "WIN A RACE TO UNLOCK"; }

		const char* Status(uint32_t) { return formulaAvailable ? "FORMULA PRIZE READY" : "WIN A RACE TO UNLOCK"; }

		uint32_t Claim(uint32_t base, const char** failure)
		{
			assert(base == formula);
			++formulaCalls;
			if (failure) *failure = racing ? "RACE IN PROGRESS" : Refusal(base);
			return !racing && formulaAvailable ? firstRef : 0;
		}
	}

	namespace AlienRecovery {
		bool IsCraft(uint32_t base) { return base == alien; }

		const char* Refusal(uint32_t) { return "REPAIR THE RECOVERED CRAFT"; }

		void Request() { ++alienCalls; }
	}

	namespace VehicleDelivery {
		const char* Refusal(uint32_t) { return safety; }

		const char* DebugRefusal(uint32_t) { return safety ? safety : freeSpawn; }

		const char* RewardRefusal(uint32_t) { return safety; }

		uint32_t Deliver(uint32_t, const char** failure)
		{
			++genericCalls;
			if (failure) *failure = nullptr;
			return 0xFF001000;
		}
	}

	namespace ArenaVehicleAccess {
		const char* Refusal(uint32_t) { return safety; }
	}
}

#include "GarageMenuGate.h"

int main()
{
	static_assert(std::is_trivially_copyable<G::View>::value, "render view contains copied values only");
	assert(!G::Debug());
	assert(Drivables::MenuRecovers(alien, 0));
	assert(!Drivables::MenuRecovers(normal, 0) && !Drivables::MenuRecovers(alien, firstRef));
	for (uint32_t base : {normal, raceOnly}) {
		auto view = G::Snapshot(base);
		assert(view.visible && !view.allowed);
	}
	for (uint32_t base : {pending, 0x01000B2Du, 0x01000C39u, 0x01000DC2u, 0x01000DC3u, 0x01000DC4u}) {
		assert(!G::Snapshot(base).visible);
		assert(G::Snapshot(base, firstRef).visible);
		assert(G::Snapshot(base ^ 0x03000000u).visible);
	}
	auto view = G::Snapshot(award);
	assert(!view.visible && !view.allowed && std::strstr(view.status, "MOTORCYCLE"));
	view = G::Snapshot(formula);
	assert(!view.visible && !view.allowed && std::strstr(view.status, "WIN A RACE"));
	view = G::Snapshot(alien);
	assert(!view.visible && !view.allowed && std::strstr(view.action, "RECOVER"));
	assert(!genericCalls && !awardCalls && !formulaCalls && !retrieveCalls && !alienCalls);

	debug = true;
	assert(G::Debug());
	assert(!Drivables::MenuRecovers(alien, 0));
	for (uint32_t base : {normal, pending, raceOnly, award, formula, alien}) {
		view = G::Snapshot(base);
		assert(view.visible && view.allowed && std::strstr(view.action, "SPAWN"));
	}
	freeSpawn = "WORLD VEHICLE SPAWNING DISABLED";
	view = G::Snapshot(normal);
	assert(view.visible && !view.allowed && std::strstr(view.status, "WORLD VEHICLE SPAWNING"));
	view = G::Snapshot(normal, firstRef);
	assert(view.visible && view.allowed);
	available = true;
	view = G::Snapshot(award);
	assert(view.visible && !view.allowed);
	available = false;
	freeSpawn = nullptr;
	configPresent = false;
	assert(!G::Debug() && G::Snapshot(normal).visible && !G::Snapshot(normal).allowed);
	configPresent = true;
	assert(G::Deliver(normal, 0, nullptr));
	assert(genericCalls == 1);
	assert(G::Deliver(award, 0, nullptr));
	assert(genericCalls == 2 && !awardCalls);
	available = true;
	assert(G::Deliver(award, 0, nullptr));
	assert(genericCalls == 3 && awardCalls == 0);

	debug = false;
	freeSpawn = "WORLD VEHICLE SPAWNING DISABLED";
	view = G::Snapshot(award);
	assert(view.visible && view.allowed && std::strstr(view.action, "COLLECT"));
	assert(G::Deliver(award, 0, nullptr) == firstRef && awardCalls == 1);
	formulaAvailable = true;
	view = G::Snapshot(formula);
	assert(view.visible && view.allowed && std::strstr(view.action, "CLAIM"));
	formulaAvailable = false;
	view = G::Snapshot(normal, firstRef);
	assert(view.visible && view.allowed && std::strstr(view.action, "RETRIEVE") && !std::strcmp(view.status, "IN YOUR GARAGE"));
	view = G::Snapshot(pending, secondRef);
	assert(view.visible && view.allowed);
	freeSpawn = nullptr;
	safety = "THUNDERDOME ONLY";
	view = G::Snapshot(award);
	assert(!view.allowed && std::strstr(view.status, "THUNDERDOME"));
	safety = nullptr;

	assert(G::Deliver(normal, firstRef, nullptr) == firstRef && retrieved == firstRef);
	assert(G::Deliver(normal, secondRef, nullptr) == secondRef && retrieved == secondRef);
	assert(G::Deliver(award, secondRef, nullptr) == secondRef && retrieved == secondRef);
	assert(retrieveCalls == 3 && awardCalls == 1 && genericCalls == 3);
	stored = false;
	const char* failure = nullptr;
	assert(!G::Deliver(normal, firstRef, &failure) && failure);
	assert(genericCalls == 3);
	//an owned vehicle parked in the loaded world is pointed at, a delivery refusal has no say in that
	assert(!G::Locate(firstRef) && !G::Locate(0) && !markerCalls);
	parked = true;
	safety = "RACE IN PROGRESS";
	view = G::Snapshot(normal, firstRef);
	assert(view.visible && view.allowed && !std::strcmp(view.action, "LOCATE") && !std::strcmp(view.status, "PARKED IN THE WORLD"));
	safety = nullptr;
	unsigned retrievals = retrieveCalls;
	assert(G::Locate(firstRef) && marked == firstRef && markerCalls == 1 && retrieveCalls == retrievals);
	markerPlaces = false;
	assert(!G::Locate(secondRef) && marked == secondRef && markerCalls == 2);
	markerPlaces = true;
	parked = false;
	view = G::Snapshot(normal, firstRef);
	assert(!view.allowed && !std::strcmp(view.action, "RETRIEVE"));
	stored = true;

	for (uint32_t base : {normal, pending, raceOnly}) {
		assert(!G::Deliver(base, 0, &failure) && failure);
		assert(genericCalls == 3);
	}
	racing = true;
	formulaAvailable = true;
	assert(!G::Deliver(formula, 0, &failure) && formulaCalls == 1 && genericCalls == 3);
	assert(!G::Deliver(award, 0, &failure) && awardCalls == 2 && genericCalls == 3);
	debug = true;
	assert(G::Deliver(formula, 0, &failure) && formulaCalls == 1 && genericCalls == 4);
	assert(G::Deliver(award, 0, &failure) && awardCalls == 2 && genericCalls == 5);
	assert(G::Deliver(alien, 0, &failure) && !alienCalls && genericCalls == 6);

	unsigned actions = genericCalls + awardCalls + formulaCalls + retrieveCalls + alienCalls;
	for (unsigned i = 0; i < 100; ++i) {
		G::View copied = G::Snapshot(normal, firstRef);
		assert(copied.visible && copied.allowed && copied.action[0] && copied.status[0]);
	}
	assert(actions == genericCalls + awardCalls + formulaCalls + retrieveCalls + alienCalls);
	//the golf cart is one record, listed to find like any other and held copy by copy
	constexpr uint32_t golfCart = 0x01000B14;
	for (bool mode : {false, true}) {
		debug = mode;
		assert(G::Snapshot(golfCart).visible);
		for (uint32_t ref : {firstRef, secondRef}) {
			view = G::Snapshot(golfCart, ref);
			assert(view.visible && view.allowed && std::strstr(view.action, "RETRIEVE"));
			assert(G::Deliver(golfCart, ref, nullptr) == ref && retrieved == ref);
			++actions;
		}
		stored = false;
		view = G::Snapshot(golfCart, firstRef);
		assert(view.visible && !view.allowed && std::strstr(view.status, "STILL IN THE WORLD"));
		stored = true;
	}
	assert(actions == genericCalls + awardCalls + formulaCalls + retrieveCalls + alienCalls);

	//a catalogue row lists a vehicle to get or an action to take, owned copies sit at its place
	auto arranged = [](std::initializer_list<uint32_t> bases, std::initializer_list<uint32_t> owners) {
		G::View views[8];
		uint32_t count = 0, owned[8], held = 0, order[16];
		for (uint32_t base : bases) views[count++] = G::Snapshot(base);
		for (uint32_t row : owners) owned[held++] = row;
		std::vector<uint32_t> listed(order, order + G::Arrange(views, count, owned, held, order));
		for (uint32_t slot : listed) assert(slot < count + held);
		return listed;
	};
	using Order = std::vector<uint32_t>;
	debug = available = formulaAvailable = racing = false;
	freeSpawn = safety = nullptr;
	stored = true;
	view = G::Snapshot(raceOnly);
	assert(view.visible && !view.allowed && std::strstr(view.status, "FIND AND DRIVE"));
	assert(arranged({normal, raceOnly}, {}) == Order({0, 1}));
	assert(arranged({normal, raceOnly}, {0}) == Order({2, 1}));
	assert(arranged({normal, raceOnly}, {0, 0}) == Order({2, 3, 1}));
	assert(arranged({normal, raceOnly, golfCart}, {2, 0, 2}) == Order({4, 1, 3, 5}));
	view = G::Snapshot(golfCart);
	assert(view.visible && !view.allowed && std::strstr(view.status, "FIND AND DRIVE"));
	assert(arranged({normal, golfCart}, {}) == Order({0, 1}));
	assert(arranged({normal, golfCart}, {1}) == Order({0, 2}));
	assert(arranged({normal, raceOnly}, {2}) == Order({0, 1}));
	assert(arranged({normal, pending}, {1}) == Order({0, 2}));
	debug = true;
	assert(arranged({normal, raceOnly}, {0, 0}) == Order({0, 2, 3, 1}));
	assert(arranged({normal, pending}, {}) == Order({0, 1}));
	debug = false;
	available = true;
	view = G::Snapshot(award);
	assert(view.visible && view.allowed && std::strstr(view.action, "COLLECT"));
	assert(arranged({normal, award}, {1}) == Order({0, 1, 2}));
	available = false;
	assert(arranged({normal, award}, {1}) == Order({0, 2}));
	formulaAvailable = true;
	assert(arranged({formula, normal}, {0}) == Order({0, 2, 1}));
	formulaAvailable = false;
	assert(arranged({formula, normal}, {0}) == Order({2, 1}));
	assert(arranged({alien, normal}, {0, 1}) == Order({2, 3}));
	std::puts("Garage routing production fixtures passed");
}
