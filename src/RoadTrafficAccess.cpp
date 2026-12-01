#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/RideApi.h"
#include "drivables/RideBraking.h"
#include "drivables/Trailer.h"
#include "drivables/TowedRigs.h"
#include "drivables/JourneyNavigation.h"
#include "RoadTrafficAccess.h"
#include <cmath>

namespace Drivables::RoadTrafficAccess {
	float HalfWidth(uint32_t vehicle, const Config& profile)
	{
		float half = JourneyNavigation::RideHalfWidth(profile);
		const uint32_t towedID = vehicle ? Trailer::TrailerOf(vehicle) : 0;
		TESForm* towed = towedID ? LookupForm(towedID) : nullptr;
		const Config* trailer = towed && towed->GetIsReference() && static_cast<TESObjectREFR*>(towed)->baseForm
			? ProfileForForm(static_cast<TESObjectREFR*>(towed)->baseForm->refID)
			: nullptr;
		return trailer ? std::fmax(half, JourneyNavigation::RideHalfWidth(*trailer)) : half;
	}

	Snapshot Read(uint32_t vehicle)
	{
		Snapshot out;
		TESForm* form = vehicle ? LookupForm(vehicle) : nullptr;
		if (!form || !form->GetIsReference() || LookupForm(vehicle) != form) return out;
		auto ref = static_cast<TESObjectREFR*>(form);
		if (ref->IsDeleted() || ref->GetDisabled() || LookupForm(vehicle) != ref) return out;
		if (!ref->parentCell || !ref->baseForm) return out;
		out.reference = reinterpret_cast<uintptr_t>(ref);
		out.root = reinterpret_cast<uintptr_t>(ref->GetRefNiNode());
		out.base = ref->baseForm->refID;
		out.pose = {ref->position.x, ref->position.y, ref->position.z, ref->rotation.z};
		const auto* bank = SessionForVehicle(vehicle);
		const Config* profile = bank ? &bank->cfg : ProfileForVehicle(ref);
		if (!profile || LookupForm(vehicle) != ref) return out;
		out.horse = profile->livingMount;
		out.braking = PlanningBraking(*profile);
		out.halfWidth = HalfWidth(vehicle, *profile);
		out.front = EffectiveDynamicsFrontDistance(*profile);
		out.rear = EffectiveDynamicsRearDistance(*profile);
		if (profile->steerMax > 0.5f) out.turnRadius = (out.front + out.rear) / std::tan(profile->steerMax * 0.0174532925f);
		out.lateralAccel = (profile->steerLateralG > 0 ? profile->steerLateralG : 0.72f) * 9.81f;
		if (uint32_t trailer = Trailer::TrailerOf(vehicle)) {
			TESForm* towed = LookupForm(trailer);
			out.towing = true;
			if (towed && towed->GetIsReference() && static_cast<TESObjectREFR*>(towed)->baseForm)
				out.rear = std::fmax(out.rear, TowedRigs::Reach(out.base, static_cast<TESObjectREFR*>(towed)->baseForm->refID));
		}
		out.cruise = bank && bank->navigation.cruise > .5f ? bank->navigation.cruise : s_cfgGlobal.aiCruise;
		if (bank) {
			out.occupied = bank->driving || bank->driveActive;
			out.pose.heading = bank->heading;
			out.leader = bank->navigation.leaderID;
			out.vx = out.horse ? bank->trueWX : bank->planarMotion.fvWX;
			out.vy = out.horse ? bank->trueWY : bank->planarMotion.fvWY;
			out.speed = out.horse ? std::fabs(bank->trueHorizMS) : std::hypot(out.vx, out.vy);
			out.eligible = bank != &s_playerSession && bank->driving && bank->aiDriving
				&& !bank->navigation.chaseTargetID && bank->rideSource != kRide_Race && !bank->aiDismountStage;
		}
		if (!out.horse) {
			UInt8* wrapper = nullptr;
			NiAVObject* root = nullptr;
			auto body = reinterpret_cast<hkpWorldObject*>(HkResolveBody(ref, &wrapper, &root));
			if (body) {
				out.body = reinterpret_cast<uintptr_t>(body);
				out.shape = reinterpret_cast<uintptr_t>(body->cdBody.shape);
			}
		}
		out.valid = out.root && std::isfinite(out.pose.x) && std::isfinite(out.pose.y) && std::isfinite(out.pose.z)
			&& std::isfinite(out.pose.heading) && std::isfinite(out.speed) && std::isfinite(out.cruise)
			&& std::isfinite(out.braking) && out.braking > 0 && LookupForm(vehicle) == ref;
		return out;
	}
}
