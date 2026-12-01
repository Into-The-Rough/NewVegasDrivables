#include "../drivables/CombatSurrogatePolicy.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace Drivables::CombatSurrogatePolicy;

int main()
{
	const Identity target { 0xFF000A9E, 0x12001000, 0x01000B47, 7 };
	const Identity hull { 0xFF00213B, 0x12002000, 0x01000800, 7 };
	assert(Compare(target, target, true) == Resolution::Exact);
	assert(Compare({}, target, true) == Resolution::Empty);
	Identity current = target;
	current.pointer = 0;
	assert(Compare(target, current, false) == Resolution::LookupNull);
	current = target;
	current.pointer += 0x100;
	assert(Compare(target, current, true) == Resolution::PointerChanged);
	current = target;
	current.base++;
	assert(Compare(target, current, true) == Resolution::BaseChanged);
	assert(Compare(target, target, false) == Resolution::NotActor);
	current = target;
	current.world++;
	assert(Compare(target, current, true) == Resolution::WorldChanged);
	current = target;
	current.id++;
	assert(Compare(target, current, true) == Resolution::PointerChanged);

	//every prerequisite is necessary before an actor can become a combat target
	for (unsigned mask = 0; mask < 1024; mask++) {
		Readiness r { bool(mask & 1), bool(mask & 2), bool(mask & 4), bool(mask & 8),
			bool(mask & 16), bool(mask & 32), bool(mask & 64), bool(mask & 128),
			bool(mask & 256), bool(mask & 512) };
		assert(Ready(r) == (mask == 1023));
	}
	assert(MaySpawn(false, false, false, 0));
	assert(!MaySpawn(true, false, false, 0));
	assert(!MaySpawn(false, true, false, 0));
	assert(!MaySpawn(false, false, true, 0));
	assert(!MaySpawn(false, false, false, kRetryDelay));

	Ledger ledger;
	Candidate* first = ledger.Reserve(0);
	assert(first);
	first->actor = target;
	first->hull = hull;
	uint32_t serial = first->serial;
	for (Phase phase : { Phase::Spawning, Phase::PendingRegistration, Phase::PendingController,
		Phase::Active, Phase::Quarantine, Phase::Retiring }) {
		first->phase = phase;
		assert(ledger.Claims(target));
		assert(ledger.OwnsHull(hull));
		assert(ledger.Find(serial) == first);
		assert(!MayRetireMissing(phase, false, 0));
		assert(MayRetireMissing(phase, true, 0) == (phase == Phase::Retiring));
		//a target left unobservable for the retire delay releases its hull, whether its
		//deletion was ever submitted or the ride travelled away before it could be
		assert(!MayRetireMissing(phase, false, kRetireDelay * 0.5f));
		assert(MayRetireMissing(phase, false, kRetireDelay)
			== (phase == Phase::Retiring || phase == Phase::Quarantine));
	}
	//a null lookup, a nearby replacement or a recycled id cannot erase candidate A
	current = target;
	current.pointer = 0;
	assert(!ledger.Claims(current));
	assert(ledger.OwnsHull(hull));
	current.pointer = target.pointer + 0x100;
	assert(!ledger.Claims(current));
	assert(ledger.Claims(target));
	assert(ledger.OwnsHull(hull));
	Identity recycledHull = hull;
	recycledHull.pointer += 0x100;
	assert(ledger.OwnsHull(recycledHull));
	recycledHull.world++;
	assert(!ledger.OwnsHull(recycledHull));

	//reserve ownership before calling the engine; no spawn can exceed capacity
	for (uint32_t i = 1; i < kCapacity; i++) assert(ledger.Reserve(i));
	assert(!ledger.Reserve(0));
	assert(ledger.exhausted);
	assert(ledger.Claims(target));
	first->phase = Phase::Empty;
	assert(!ledger.Claims(target));
	assert(!ledger.Find(serial));
	assert(!ledger.Reserve(0));
	//creation stays stopped after overflow, but retirement can use a newly freed slot
	Candidate* cleanup = ledger.Reserve(kNoOwner, false);
	assert(cleanup && cleanup->serial != serial);
	assert(!ledger.Find(serial));
	cleanup->actor = target;
	current = target;
	current.world++;
	assert(!ledger.Claims(current));
	assert(!MayRetireMissing(Phase::Empty, true, kRetireDelay));
	std::puts("combat surrogate identity, readiness, ownership and retirement contracts passed");
}
