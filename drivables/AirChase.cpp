#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/AirChase.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/OneBody.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstring>

namespace Drivables::AirChase
{
	constexpr float kHaulFraction = 0.4f;		//of the leash, where the bird reappears
	constexpr float kHaulLift = 200.0f;			//above the target, clear of its hull

	bool HaulBack(TESObjectREFR* vehicle, RideNavigation::State& nav, float leash, const char*& endReason)
	{
		if (!vehicle || !endReason || strcmp(endReason, "lost") != 0 || !nav.chaseTargetID) return false;
		TESForm* form = LookupForm(nav.chaseTargetID);
		TESObjectREFR* target = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)form : nullptr;
		if (!target || !target->parentCell) return false;
		float dx = vehicle->position.x - target->position.x, dy = vehicle->position.y - target->position.y;
		float planar = std::sqrt(dx * dx + dy * dy);
		if (!std::isfinite(planar) || planar < 1.0f) return false;
		float distance = leash * kHaulFraction;
		NiVector3 at = { target->position.x + dx / planar * distance, target->position.y + dy / planar * distance,
			target->position.z + kHaulLift };
		float heading = std::atan2(-dx, -dy);
		if (!OneBody::Relocate(vehicle, at, heading)) return false;
		nav.pursuit.phase = AiSteering::kDriving;
		nav.pursuit.lostTime = 0;
		nav.pursuit.abortReason = "";
		Log("chase: %08X hauled back from %.0f to %.0f of its target %08X", vehicle->refID, planar, distance, nav.chaseTargetID);
		endReason = nullptr;
		return true;
	}
}
