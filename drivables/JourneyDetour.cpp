#include "JourneyDetour.h"
#include "JourneyContent.h"
#include "JourneyLedger.h"

namespace Drivables::JourneyDetour {
	using namespace RideDetour;
	static_assert(JourneyLedger::kMaxEntries <= kTripSlots, "a journey's slot is its ledger index");
	constexpr const char* kWho = "journey detour: bike";

	bool Enabled() { return JourneyContent::Population().detours; }

	Want Wanted(unsigned slot, unsigned vehicle, const Config& config, const RoadSectionFollow::Route& road, const RoadSectionFollow::State& state,
		const JourneyNavigation::Trace& trace, bool held, float heading, float speed, float dt)
	{
		return slot < kTripSlots && Enabled() ? Wants(slot, vehicle, config, road, state, trace, held, heading, speed, dt) : Want::None;
	}

	void Ask(unsigned slot, Want want, TESObjectREFR* vehicle, unsigned rider, const Config& config, const RoadSectionFollow::Route& road,
		float progress, const JourneyNavigation::Trace& trace, float heading)
	{
		if (slot < kTripSlots && Enabled()) Seek(slot, kWho, vehicle, rider, config, road, Following(want, progress, trace, heading));
	}

	void Update(float dt) { Tick(dt); }

	bool Searching(unsigned slot, unsigned vehicle) { return slot < kTripSlots && Seeking(slot, vehicle); }

	const char* Asked(unsigned slot, unsigned vehicle) { return slot < kTripSlots ? Why(slot, vehicle) : ""; }

	Detour* Route(unsigned slot, unsigned vehicle) { return slot < kTripSlots ? Way(slot, vehicle) : nullptr; }

	Leg Advance(unsigned slot, const RoadSectionFollow::State& state, const JourneyNavigation::Trace& trace, float heading, float dt, float& main)
	{
		return slot < kTripSlots ? Follow(slot, state, trace, heading, dt, main) : Leg::Lost;
	}

	void Drop(unsigned slot, const char* why)
	{
		if (slot < kTripSlots) Abandon(slot, why);
	}

	void Reset() { Release(0, kTripSlots); }
}
