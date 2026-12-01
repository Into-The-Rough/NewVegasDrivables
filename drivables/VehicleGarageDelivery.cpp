#ifndef VEHICLE_GARAGE_DELIVERY_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "VehicleDelivery.h"
#include "VehicleGarage.h"
#include "VehicleProfiles.h"
#include "VehicleFlames.h"
#include "VehicleRecovery.h"
#include "SpawnRetirement.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "OneBody.h"
#include "RideApi.h"
#endif
#include <cmath>
#include <cstdint>

namespace Drivables {
	bool VehicleBurning(UInt32 refID) { return VehicleFlames::Burning(refID); }
}

namespace Drivables::VehicleDelivery {
	static bool s_retrieving = false;

	struct Retrieval {
		uint32_t id, base, world, revision, playerCell;
	};

	static TESObjectREFR* Current(const Retrieval& request, bool checkRevision = true)
	{
		if (SpawnedActorWorld() != request.world || (checkRevision && VehicleGarage::Revision() != request.revision)
			|| !VehicleGarage::IsStored(request.id)) return nullptr;
		TESForm* form = LookupForm(request.id);
		if (!form || !form->GetIsReference()) return nullptr;
		auto* ref = static_cast<TESObjectREFR*>(form);
		return !ref->IsDeleted() && ref->baseForm && ref->baseForm->refID == request.base ? ref : nullptr;
	}

	static bool WaterSite(PlayerCharacter* pc, TESForm* base, const Config& profile, uint32_t id,
		float heading, float radius, NiVector3& at)
	{
		float draft = RestZ(base, profile, 0) + 8.0f;
		for (unsigned ring = 0; ring < 3; ++ring) {
			float reach = radius + 120.0f + ring * 350.0f;
			for (unsigned spoke = 0; spoke < 8; ++spoke) {
				float angle = heading + spoke * 0.78539816f;
				NiVector3 candidate(pc->position.x + std::sin(angle) * reach,
					pc->position.y + std::cos(angle) * reach, pc->position.z);
				float water = 0;
				if (!SceneQueries::ProbeWaterHeight(candidate, pc->parentCell, water) || !std::isfinite(water)) continue;
				bool clear = true;
				for (unsigned sample = 0; sample < 9 && clear; ++sample) {
					float phase = sample * 0.78539816f;
					float r = sample ? radius : 0;
					NiVector3 point(candidate.x + std::sin(phase) * r, candidate.y + std::cos(phase) * r, water);
					float floor = 0, surface = 0;
					clear = RecoveryFloorAt(pc, point.x, point.y, water, &floor) && std::isfinite(floor)
						&& SceneQueries::ProbeWaterHeight(point, pc->parentCell, surface) && std::isfinite(surface)
						&& std::fabs(surface - water) < 1.0f && surface - floor > draft;
				}
				candidate.z = water + 4.0f;
				if (!clear || RecoveryFleetOverlaps(candidate, radius, pc->parentCell, id)
					|| !RecoveryBodyClear(candidate.x, candidate.y, water, heading, radius, radius, radius,
						profile, OneBody::WalkerProbeFilter(), 0)) continue;
				at = candidate;
				return true;
			}
		}
		return false;
	}

	bool Retrieve(UInt32 refID, const char*& failure)
	{
		failure = nullptr;
		if (s_retrieving || !VehicleGarage::IsStored(refID)) {
			failure = "This vehicle is not ready in your garage.";
			return false;
		}
		TESForm* form = LookupForm(refID);
		TESObjectREFR* ref = form && form->GetIsReference() ? static_cast<TESObjectREFR*>(form) : nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!ref || ref->IsDeleted() || !ref->baseForm || !ref->GetDisabled()) {
			failure = "This vehicle is unavailable.";
			return false;
		}
		if (!pc || !pc->parentCell || !pc->parentCell->IsAttached()) {
			failure = "No loaded delivery location.";
			return false;
		}
		if (GetPlayerVehicle() || VehicleBusy(refID)) {
			failure = "Dismount first.";
			return false;
		}
		if ((failure = Refusal(ref->baseForm->refID))) return false;
		Config* configured = ProfileForVehicle(ref);
		if (!configured || !ref->baseForm->IsBoundObject() || configured->livingMount) {
			failure = "No vehicle profile.";
			return false;
		}
		Config profile = *configured;
		if (profile.oneBody && !ref->IsActor() && !OneBody::IsHull(refID)) {
			failure = "The saved vehicle state is unavailable.";
			return false;
		}
		Retrieval request{refID, ref->baseForm->refID, SpawnedActorWorld(), VehicleGarage::Revision(), pc->parentCell->refID};
		float heading = pc->rotation.z, radius = FootprintRadius(ref->baseForm);
		if (!std::isfinite(heading) || !std::isfinite(radius) || radius <= 0) {
			failure = "Invalid vehicle footprint.";
			return false;
		}

		struct Guard {
			Guard() { s_retrieving = true; }

			~Guard() { s_retrieving = false; }
		} guard;

		float reach = radius + 120.0f, pitch = 0, roll = 0, plane = 0;
		NiVector3 at(pc->position.x + std::sin(heading) * reach, pc->position.y + std::cos(heading) * reach, pc->position.z);
		if (profile.boat) {
			if (!WaterSite(pc, ref->baseForm, profile, refID, heading, radius, at)) {
				failure = "No clear water deep enough nearby.";
				return false;
			}
		} else {
			if (!ClearGround(pc, ref->baseForm, profile, at, heading, 1500.0f, reach - 1.0f, &pitch, &roll, &plane)) {
				failure = "No clear, level ground nearby.";
				return false;
			}
			float water = 0;
			if (SceneQueries::ProbeWaterHeight(at, pc->parentCell, water) && water > plane) {
				failure = "No dry ground nearby.";
				return false;
			}
		}
		auto fail = [&]() {
			failure = "The vehicle could not be retrieved.";
			if (TESObjectREFR* current = Current(request, false)) {
				if (!current->GetDisabled()) ThisCall<void>(kAddr_RefrDisable, current);
			}
			return false;
		};
		ref = Current(request);
		pc = PlayerCharacter::GetSingleton();
		if (!ref || !pc || !pc->parentCell || pc->parentCell->refID != request.playerCell) return fail();
		//the wrapper retains the old pointer after native moveto, re-resolve before touching the hull
		MoveToRefRaw(ref, pc, at.x - pc->position.x, at.y - pc->position.y, at.z - pc->position.z);
		ref = Current(request);
		if (!ref || !ref->parentCell || !ref->parentCell->IsAttached()) return fail();
		bool hull = OneBody::IsHull(refID);
		SetAngleZ(ref, 0, 0, hull ? heading - 1.57079633f : heading);
		ref = Current(request);
		if (!ref) return fail();
		//native enable clears disabled and queues 3d at the already committed transform
		ThisCall<uint8_t>(0x573F40, ref);
		ref = Current(request);
		if (!ref || ref->GetDisabled()) return fail();
		if (hull && ref->GetRefNiNode()) {
			if (!OneBody::Relocate(ref, at, heading, pitch, roll)) return fail();
		}
		ref = Current(request);
		if (!ref || std::fabs(ref->position.x - at.x) > 2.0f || std::fabs(ref->position.y - at.y) > 2.0f
			|| std::fabs(ref->position.z - at.z) > 2.0f) return fail();
		if (hull && !profile.boat && !UsesRotorcraftPresentation(profile)) OneBody::SettleWhenConfigured(refID);
		if (!Current(request)) return fail();
		return true;
	}
}
