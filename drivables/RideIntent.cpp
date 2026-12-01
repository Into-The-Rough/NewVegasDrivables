#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "RideIntent.h"
#include "RiderJourneys.h"
#include "RideNavigation.h"
#include "RideApi.h"
#include "RiderBrain.h"
#include "HorseMount.h"
#include "SceneApi.h"
#include "Log.h"

namespace Drivables::RideIntent
{
	Result Update(State& state, RideNavigation::State& navigation, TESObjectREFR* veh,
		const Config& config, float chaseLeash, Driver driver, float dt)
	{
		if (!state.enabled || !driver.refID || !veh) return {};
		state.timer -= dt;
		if (state.timer > 0) return {};
		state.timer = 1.5f;
		Actor* npc = driver.resolve();
		if (!npc || driver.dismountStage) return {};
		if (RiderJourneys::OwnsPair(veh->refID, npc->refID)) return {};
		RiderBrain::Intent intent;
		float leash = navigation.leashOverride > 100.0f ? navigation.leashOverride : chaseLeash;
		if (!RiderBrain::Decide(npc, veh, HasExposedRider(config), intent, driver.traffic, navigation.huntTargetID,
				leash > 100.0f ? leash : 3000.0f)) return {};
		//a group member rides on its leader's tail whatever its package says, fights
		//and dismounts still win, a lost leader hands the ride back to the package. a traffic
		//leader is its ride, once that is over the follower rides on alone
		if (navigation.leaderID && intent.mode != RiderBrain::kHunt
			&& intent.mode != RiderBrain::kDismount) {
			TESForm* lf = LookupForm(navigation.leaderID);
			TESObjectREFR* leader = lf && (lf->IsActor()
				|| lf->typeID == kFormType_TESObjectREFR) ? (TESObjectREFR*)lf : nullptr;
			bool riding = !driver.traffic || (leader && RideStateForVehicle(leader->refID) != kState_None);
			if (leader && leader->parentCell && riding) {
				intent.mode = RiderBrain::kFollow;
				intent.targetRefID = navigation.leaderID;
				intent.why = "group leader";
			} else {
				Log("brain: group leader gone, %08X rides its own package", veh->refID);
				navigation.leaderID = 0;
			}
		}
		//a hunt re-targets quietly, every other change is worth a line
		bool changed = intent.mode != (RiderBrain::Mode)state.mode
			|| (intent.targetRefID != state.targetID && intent.mode != RiderBrain::kHunt);
		if (changed)
			Log("brain: %08X on %08X %s -> %s (%s, package type %u)", npc->refID, veh->refID,
				RiderBrain::ModeName((RiderBrain::Mode)state.mode),
				RiderBrain::ModeName(intent.mode), intent.why, intent.packageType);
		state.mode = intent.mode;
		state.targetID = intent.targetRefID;
		RideNavigation::ApplyIntent(navigation, intent, veh);
		if (intent.mode != RiderBrain::kDismount) return {};
		//a vehicle pulls up through the shared stop, a horse when its rider sits in the saddle pack
		if (!config.livingMount || HorseMount::AiActive(driver.bankIndex))
			return {PullUp, npc->refID, intent.arrived};
		RiderBrain::NoteParked(npc->refID, veh->refID);
		return { Parked, 0 };
	}
}
