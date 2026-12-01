#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/CycleAnim.h"
#include "drivables/CycleBoarding.h"
#include "drivables/SceneApi.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/OneBody.h"
#include "dynamics/CycleTransitionFit.h"
#include <cmath>

namespace Drivables {
	UInt32 SiblingFormID(TESObjectREFR* vehicle, UInt32 lowID);
}

namespace Drivables::CycleBoarding {
	static bool Supported(const Config* config)
	{
		return config && config->bicycle && config->riderViewModel && config->bicycleAnimPack
			&& !config->motorcycle && !config->deckPropulsion;
	}

	bool Available(TESObjectREFR* vehicle)
	{
		const Config* config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		if (!Supported(config)) return false;
		TESForm* form = LookupForm(SiblingFormID(vehicle, config->bodyIdleLow));
		return form && form->typeID == kFormType_TESIdleForm
			&& CycleAnim::TransitionAvailable((TESIdleForm*)form);
	}

	bool StandingPoint(TESObjectREFR* vehicle, NiVector3& feet, float& yaw, bool right)
	{
		const Config* config = vehicle ? ProfileForVehicle(vehicle) : nullptr;
		if (!Supported(config)) return false;
		float side = config->riderSideOffset + (right ? -CycleTransition::kStandingSide : CycleTransition::kStandingSide);
		float forward = config->riderFwdOffset + CycleTransition::kStandingForward;
		float height = config->riderZOffset + config->bicycleAnimZ + CycleTransition::kStandingHeight;
		yaw = vehicle->rotation.z + (OneBody::IsHull(vehicle->refID) ? 1.57079633f : 0);
		feet = vehicle->position;
		feet.x += sinf(yaw) * forward + cosf(yaw) * side;
		feet.y += cosf(yaw) * forward - sinf(yaw) * side;
		feet.z += height + 20;
		return std::isfinite(feet.x) && std::isfinite(feet.y) && std::isfinite(feet.z);
	}

	bool ApproachPoint(TESObjectREFR* vehicle, bool right, NiVector3& feet, float& yaw)
	{
		if (!StandingPoint(vehicle, feet, yaw, right)) return false;
		constexpr float kClearance = 48;
		float side = right ? kClearance : -kClearance;
		feet.x += cosf(yaw) * side;
		feet.y -= sinf(yaw) * side;
		return true;
	}

	bool NearestApproach(TESObjectREFR* vehicle, const NiVector3& player, bool& right, NiVector3& feet, float& yaw)
	{
		NiVector3 other;
		float otherYaw;
		if (!ApproachPoint(vehicle, false, feet, yaw) || !ApproachPoint(vehicle, true, other, otherYaw)) return false;
		float dx = feet.x - player.x, dy = feet.y - player.y;
		float ox = other.x - player.x, oy = other.y - player.y;
		right = ox * ox + oy * oy < dx * dx + dy * dy;
		if (right) feet = other;
		return true;
	}
}
