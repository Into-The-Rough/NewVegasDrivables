#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "HuntRouting.h"
#include "Traffic.h"
#include "VehicleRecovery.h"
#include "SceneApi.h"
#include "Log.h"
#include "RideNavigationAccess.h"
#include "HavokBodyApi.h"
#include "SceneQueries.h"
#include "dynamics/WanderSteer.h"
#include <cmath>

namespace Drivables::HuntRouting {
	bool Update(Sight& s, TESObjectREFR* veh, const TESObjectREFR* target, float dt)
	{
		if (!veh || !target) {
			Observe(s, true, false, dt);
			return s.seen;
		}
		s.timer -= dt;
		bool sampled = s.timer <= 0;
		bool clear = false;
		if (sampled) {
			s.timer = kSightPeriod;
			SceneQueries::RayRequest ray = {
				{veh->position.x, veh->position.y, veh->position.z + kEyeLift},
				{target->position.x, target->position.y, target->position.z + kTargetLift},
				VehicleFilterInfo(veh, 37)};
			ray.ignoreActors = true;
			ray.ignoreA = target->refID;
			float fraction = 1.0f;
			bool complete = false;
			bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(), ray,
				{&fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &complete});
			clear = complete && (!hit || fraction >= kClearFraction);
		}
		Observe(s, sampled, clear, dt);
		return s.seen;
	}

	void FoldGround(TESObjectREFR* veh, float heading, AiSteering::PursuitFeelers& feelers)
	{
		if (!veh) return;
		UInt32 fi = VehicleFilterInfo(veh, 37);
		static const float kSpread[3] = {-0.45f, 0.0f, 0.45f};
		float* out[3] = {&feelers.left, &feelers.centre, &feelers.right};
		for (int i = 0; i < 3; i++) {
			float gh = heading + kSpread[i];
			float gz = 0;
			//origin z+40 biases the fixed probe window downward, a descending road stays measurable
			bool hit = SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
				{{veh->position.x + sinf(gh) * kProbeReach, veh->position.y + cosf(gh) * kProbeReach,
					 veh->position.z + 40.0f},
					fi, veh, nullptr, nullptr},
				{&gz});
			bool bad = !hit || gz - veh->position.z > WanderSteer::kMaxClimbRise
				|| veh->position.z - gz > kDropDepth;
			if (bad && *out[i] > kBadFeeler) *out[i] = kBadFeeler;
		}
	}

	bool HaulBack(Haul& h, TESObjectREFR* veh, UInt32 targetID, float leash, const bool grounded[4], float dt)
	{
		if (h.cooldown > 0) h.cooldown -= dt;
		bool any = grounded[0] || grounded[1] || grounded[2] || grounded[3];
		h.voidTime = any ? 0 : h.voidTime + dt;
		if (!veh || h.cooldown > 0) return false;
		TESForm* form = LookupForm(targetID);
		TESObjectREFR* target = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)form
			: nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TES* tes = TES::GetSingleton();
		if (!target || !pc || !tes || !tes->gridCellArray) return false;
		float dx = target->position.x - veh->position.x, dy = target->position.y - veh->position.y;
		float gap = std::sqrt(dx * dx + dy * dy);
		float simRadius = tes->gridCellArray->gridSize * 0.5f * kCellSize * kSimShare;
		bool outside = gap > simRadius;
		if (!outside && h.voidTime < kVoidTime) return false;
		float px = target->position.x - pc->position.x, py = target->position.y - pc->position.y;
		if (px * px + py * py > kHaulTargetNear * kHaulTargetNear) return false;
		const char* why = outside ? "outside the loaded cells" : "standing on nothing";
		h.cooldown = kHaulCooldown;
		NiVector3 at = {};
		float bearing = 0;
		if (!Traffic::FindEncounterSpawn(&at, &bearing, false, veh->baseForm, leash * kHaulShare, false)) {
			const char* refusal = Traffic::LastRefusal();
			Log("chase: %08X %s at %.0f/%.0f gap %.0f, no hidden ground to haul back to (%s)", veh->refID, why,
				veh->position.x, veh->position.y, gap, refusal ? refusal : "no ground");
			return false;
		}
		float heading = Traffic::RoadHeadingAt(at, bearing + 3.14159265f);
		if (!RelocateDrivenVehicle(veh, at, heading, 0, 0)) {
			Log("chase: %08X %s at %.0f/%.0f, relocation refused", veh->refID, why, veh->position.x, veh->position.y);
			return false;
		}
		Log("chase: %08X %s at gap %.0f (simulated %.0f), hauled back to %.0f/%.0f/%.0f behind the player",
			veh->refID, why, gap, simRadius, at.x, at.y, at.z);
		h.voidTime = 0;
		return true;
	}
}
