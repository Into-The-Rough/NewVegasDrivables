#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "drivables/AiRiderThrow.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/BicycleFall.h"
#include "drivables/RideApi.h"
#include "drivables/OneBody.h"
#include "drivables/RiderBrain.h"
#include "drivables/VehicleBailout.h"
#include "drivables/SceneApi.h"
#include "Log.h"
#include <cmath>

namespace Drivables::AiRiderThrow {
	namespace {
		struct Throw {
			uint32_t vehicle, rider;
			float x, y, z, vx, vy;
			const char* why;
		};

		constexpr unsigned kMaxThrows = 8;
		constexpr float kUnitsPerMetre = 70.0f;
		//how far behind the rider the push starts, along the bike's travel
		constexpr float kPushBehind = 120.0f;
		constexpr float kThrowSpeed = 2.0f; //m/s below which a rider steps off rather than flies
		Throw s_throws[kMaxThrows];
		unsigned s_count = 0;
	}

	void Queue(uint32_t vehicle, uint32_t rider, float x, float y, float z, float vx, float vy, const char* why)
	{
		if (!vehicle || !rider) return;
		for (unsigned i = 0; i < s_count; i++)
			if (s_throws[i].vehicle == vehicle) return;
		if (s_count < kMaxThrows) s_throws[s_count++] = {vehicle, rider, x, y, z, vx, vy, why};
	}

	void Flush()
	{
		unsigned count = s_count;
		s_count = 0;
		for (unsigned i = 0; i < count; i++) {
			const Throw t = s_throws[i];
			//the riding pose and the bike's motion are read before the ride lets go of either
			TESForm* form = LookupForm(t.rider);
			Actor* riding = form && form->IsActor() ? (Actor*)form : nullptr;
			UInt8* wrapper = nullptr;
			NiAVObject* root = nullptr;
			auto* hull = (hkpRigidBody*)HkResolveBodyByID(t.vehicle, &wrapper, &root);
			BicycleFall::Pose pose;
			bool fall = riding && BicycleFall::Capture(riding, riding->GetRefNiNode(), hull, pose);
			//the ride ends parked, a coasting hull is the player's bailout state and its remount moves the player
			if (!StopRideByVehicle(t.vehicle, false)) continue;
			form = LookupForm(t.rider);
			Actor* rider = form && form->IsActor() ? (Actor*)form : nullptr;
			if (!rider || rider->GetDead() || rider->GetIsGhost() || !rider->baseProcess || !rider->GetRefNiNode()) continue;
			if (fall) fall = BicycleFall::Restore(rider, pose);
			OneBody::HoldApart(t.vehicle, rider);
			float planar = std::hypot(t.vx, t.vy);
			float speed = std::isfinite(planar) ? planar / kUnitsPerMetre : 0;
			//a moving rider goes on along the bike's travel, a standing one falls away from the bike
			NiVector3 origin{t.x, t.y, t.z};
			if (planar > kUnitsPerMetre) {
				origin = rider->position;
				origin.x -= t.vx / planar * kPushBehind;
				origin.y -= t.vy / planar * kPushBehind;
			}
			if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) continue;
			//every fall ragdolls, a bike toppling at a walk drops its rider where it falls and only speed adds a throw
			float force = speed >= kThrowSpeed ? rider->AdjustPushForce(VehicleBailout::PushForce(speed)) : 0;
			rider->baseProcess->PushActorAway(rider, origin.x, origin.y, origin.z, force);
			unsigned inherited = fall ? BicycleFall::InheritMotion(rider, pose) : 0;
			RiderBrain::NoteUnseated(t.rider, t.vehicle);
			Log("ai throw: %08X thrown off %08X by %s at %.1f m/s, force %.1f, pose %d, bodies %u", t.rider, t.vehicle,
				t.why ? t.why : "", speed, force, fall, inherited);
		}
	}
}
