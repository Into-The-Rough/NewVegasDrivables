#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/OrphanHorses.h"
#include "drivables/CompanionMounts.h"
#include "drivables/HorseOwnership.h"
#include "drivables/HorseTethers.h"
#include "drivables/MountedTravellers.h"
#include "drivables/Racing.h"
#include "drivables/RideApi.h"
#include "drivables/RiderBrain.h"
#include "drivables/SceneApi.h"
#include "drivables/Traffic.h"
#include "drivables/TrafficLeftovers.h"
#include "drivables/VehicleAccess.h"
#include "drivables/WildHorses.h"
#include "RiderJourneys.h"
#include "Log.h"

namespace Drivables::OrphanHorses {
	namespace {
		constexpr unsigned kSlots = 32;
		constexpr float kCheckInterval = 1.0f;
		//seconds a horse must go unclaimed in a row, a rider stepping off for a moment keeps its horse
		constexpr float kUnclaimedFor = 20.0f;

		struct Watch {
			uint32_t refID = 0;
			float unclaimed = 0;
		};

		Watch s_watch[kSlots];
		float s_check = 0;

		//gone, dead or placed by the game, no orphan to watch, held by something that still owns it, or unclaimed
		enum class Claim {
			Drop,
			Held,
			None
		};

		Claim ClaimOf(uint32_t id)
		{
			if ((id >> 24) != 0xFF) return Claim::Drop;
			TESForm* form = LookupForm(id);
			TESObjectREFR* ref = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
			if (!ref || ref->IsDeleted() || ref->GetDisabled() || !ref->IsActor()) return Claim::Drop;
			if (static_cast<Actor*>(ref)->GetDead()) return Claim::Drop;
			if (HorseOwnership::IsKnown(id) || HorseOwnership::IsStabled(id) || VehicleAccess::IsRetained(id)
				|| HorseTethers::Contains(id) || RideStateForVehicle(id) != kState_None || RideDriverForVehicle(id)
				|| Traffic::Tracks(id) || TrafficLeftovers::Tracks(id) || RiderBrain::ParkedVehicle(id)
				|| RiderJourneys::Owns(id) || MountedTravellers::OwnsHorse(id) || CompanionMounts::OwnsHorse(id)
				|| Racing::IsLoanVehicle(id) || WildHorses::Untamed(id))
				return Claim::Held;
			return Claim::None;
		}
	}

	void Note(uint32_t horseRefID)
	{
		if (!horseRefID || (horseRefID >> 24) != 0xFF) return;
		Watch* free = nullptr;
		for (Watch& w : s_watch) {
			if (w.refID == horseRefID) return;
			if (!w.refID && !free) free = &w;
		}
		if (free) *free = {horseRefID, 0};
	}

	void Update(float dt)
	{
		if (!(dt > 0)) return;
		s_check -= dt;
		if (s_check > 0) return;
		s_check = kCheckInterval;
		for (Watch& w : s_watch) {
			if (!w.refID) continue;
			Claim claim = ClaimOf(w.refID);
			if (claim == Claim::Drop) {
				w = {};
				continue;
			}
			if (claim == Claim::Held) {
				w.unclaimed = 0;
				continue;
			}
			w.unclaimed += kCheckInterval;
			if (w.unclaimed < kUnclaimedFor) continue;
			TrafficLeftovers::Add(w.refID, TrafficLeftovers::kAbandoned, true);
			Log("orphan horses: %08X unclaimed for %.0fs, abandoned", w.refID, w.unclaimed);
			w = {};
		}
	}

	void Clear()
	{
		for (Watch& w : s_watch) w = {};
		s_check = 0;
	}
}
