#pragma once

#include "RideImpact.h"
#include "drivables/Log.h"
#include "drivables/RideContinuation.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/VehicleReference.h"
#include <cmath>

namespace Drivables::MountStrike {
	constexpr float kReach = 150.0f;
	constexpr float kCone = 50.0f;
	constexpr float kPushForce = 12.0f;

	inline bool Eligible(Actor* actor, Actor* mount, PlayerCharacter* pc)
	{
		return actor && actor != pc && actor != mount && !actor->IsDeleted() && !actor->GetDisabled()
			&& !actor->GetDead() && actor->parentCell == mount->parentCell && !IsRegisteredVehicleActor(actor)
			&& !IsLivingMountActor(actor) && !RideImpact::Protected(actor, mount->refID, true);
	}

	inline void Deliver(Actor* mount, PlayerCharacter* pc, bool front, float heading, float damage)
	{
		if (!mount || !pc || !mount->parentCell) return;
		float fx = sinf(heading), fy = cosf(heading);
		if (!front) {
			fx = -fx;
			fy = -fy;
		}
		NiVector3 origin = mount->position;
		origin.x += fx * 60.0f;
		origin.y += fy * 60.0f;
		float cosCone = cosf(kCone * 0.017453292f);
		UInt32 actorIDs[256];
		UInt32 actorCount = 0;
		ProcessManager* pm = ProcessManager::Get();
		if (!pm) return;
		for (auto iter = pm->highActors.Head(); iter && actorCount < 256; iter = iter->next) {
			if (iter->data) actorIDs[actorCount++] = iter->data->refID;
		}
		Actor* best = nullptr;
		float bestCos = -2.0f, bestDist = 0;
		for (UInt32 i = 0; i < actorCount; i++) {
			TESForm* form = LookupForm(actorIDs[i]);
			Actor* actor = form && form->IsActor() ? (Actor*)form : nullptr;
			if (!actor || actor->parentCell != mount->parentCell) continue;
			float dx = actor->position.x - origin.x;
			float dy = actor->position.y - origin.y;
			float dz = actor->position.z - origin.z;
			float flat = sqrtf(dx * dx + dy * dy);
			if (!(flat <= kReach && fabsf(dz) <= 120.0f)) continue;
			float c = flat < 1.0f ? 1.0f : (dx * fx + dy * fy) / flat;
			if (c < cosCone || c <= bestCos || !Eligible(actor, mount, pc)) continue;
			best = actor;
			bestCos = c;
			bestDist = flat;
		}
		if (!best) {
			Log("mount: %s kick missed, %u actors scanned", front ? "front" : "back", actorCount);
			return;
		}

		auto ride = RideContinuation::CapturePlayer(mount);
		VehicleReference victim(best), rider(pc);
		auto current = [&]() {
			return RideContinuation::CurrentPlayer(ride) && rider.Get() && victim.Get()
				&& !pc->GetDead() && !mount->GetDead() && Eligible(best, mount, pc);
		};
		if (!current()) return;
		ThisCall<void>(0x8987F0, best, pc, nullptr);
		if (!current()) return;
		ThisCall<void>(0x899CB0, pc, best, UInt8(0), static_cast<void*>(nullptr), UInt8(0));
		if (damage > 0 && current()) best->DamageHealthAndFatigue(damage, 0, pc);
		if (current() && best->baseProcess)
			best->baseProcess->PushActorAway(best, origin.x, origin.y, origin.z, best->AdjustPushForce(kPushForce));
		Log("mount: %s kick hit %08X at %.0f units", front ? "front" : "back", victim.id, bestDist);
	}
}
