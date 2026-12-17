#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "drivables/MountCharge.h"
#include "drivables/MountChargePolicy.h"
#include "drivables/AiRiderThrow.h"
#include "drivables/Config.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/Log.h"
#include "drivables/OneBody.h"
#include "drivables/RideApi.h"
#include "drivables/RobbedRider.h"
#include "drivables/SceneApi.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/Trailer.h"
#include "drivables/VehicleProfiles.h"
#include "dynamics/RideMischiefPolicy.h"
#include "audio/FnvImpactBackend.h"
#include <cmath>
#include <Windows.h>

namespace Drivables {
	bool AnySessionDriving(UInt32 refID);
}

namespace Drivables::MountCharge {
	using namespace MountChargePolicy;

	namespace {
		constexpr unsigned kRecent = 8;

		struct Recent {
			UInt32 hull, tick;
		};

		Recent s_recent[kRecent];
		unsigned s_next = 0;

		bool Cooling(UInt32 hull, UInt32 now)
		{
			for (const Recent& r : s_recent)
				if (r.hull == hull && now - r.tick < (UInt32)(kHullCooldown * 1000.0f)) return true;
			return false;
		}

		void Thud(UInt32 hullID, TESObjectREFR* hull, float speed)
		{
			if (!VehicleImpact::Enabled()) return;
			VehicleImpact::Contact knock;
			knock.refID = hullID;
			knock.baseFormID = hull->baseForm ? hull->baseForm->refID : 0;
			knock.inwardSpeed = speed;
			knock.x = hull->position.x;
			knock.y = hull->position.y;
			knock.z = hull->position.z + 40.0f;
			VehicleImpact::SubmitContact(knock);
		}

		//the rider's answer and the throw both run game code, every ref is found again by id after them
		bool Unseat(UInt32 hullID, const NiVector3& from, float speed, float change, float forwardX, float forwardY,
			UInt32 riderID, float vx, float vy, float heading)
		{
			TESForm* form = LookupForm(hullID);
			if (!form || !form->GetIsReference()) return false;
			TESObjectREFR* hull = (TESObjectREFR*)form;
			float tipLinear[3] = {}, tipAngular[3] = {};
			RideMischiefPolicy::ComputeTipImpulse(hull->position.x - from.x, hull->position.y - from.y, std::sin(heading),
				std::cos(heading), vx, vy, kGameUnitsPerHavok, false, tipLinear, tipAngular);
			float toHavok = kUnitsPerMetre / kGameUnitsPerHavok;
			tipLinear[0] = (vx + forwardX * change) * toHavok;
			tipLinear[1] = (vy + forwardY * change) * toHavok;
			UInt32 world = SpawnedActorWorld();
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			RobbedRider::Answer(riderID, pc ? pc->refID : 0);
			if (SpawnedActorWorld() != world || RideDriverForVehicle(hullID) != riderID) return true;
			AiRiderThrow::Queue(hullID, riderID, from.x, from.y, from.z, vx * kUnitsPerMetre + forwardX * speed,
				vy * kUnitsPerMetre + forwardY * speed, "a charge");
			AiRiderThrow::Flush();
			if (SpawnedActorWorld() != world) return true;
			if (OneBody::IsHull(hullID)) OneBody::SettleAfterRide(hullID, tipLinear, tipAngular);
			Log("mount charge: rider %08X knocked off %08X at %.0f, hull change %.1f m/s", riderID, hullID, speed, change);
			return true;
		}

		void StrikeHull(UInt32 hullID, const NiVector3& from, float speed, float forwardX, float forwardY, float ramMass)
		{
			if (VehicleWrecked(hullID)) return;
			TESObjectREFR* hull = nullptr;
			UInt8* wrapper = nullptr;
			NiAVObject* root = nullptr;
			auto* body = (hkpRigidBody*)HkResolveBodyByID(hullID, &wrapper, &root, &hull);
			if (!body || !hull) return;
			//a hull that ran into the mount from behind is not charged
			if ((hull->position.x - from.x) * forwardX + (hull->position.y - from.y) * forwardY <= 0) return;
			s_recent[s_next] = {hullID, GetTickCount()};
			s_next = (s_next + 1) % kRecent;
			bool driven = AnySessionDriving(hullID);
			UInt32 riderID = driven ? RideDriverForVehicle(hullID) : 0;
			float vx = 0, vy = 0, heading = 0;
			UInt8 source = 0;
			bool ridden = riderID && AiSessionMotion(hullID, vx, vy, heading, source);
			if (ridden && (source == kRide_Companion || source == kRide_Race)) return;
			if (!driven) {
				if (!OneBody::Bump(hullID, speed)) {
					Log("mount charge: parked hull %08X would not wake at %.0f", hullID, speed);
					return;
				}
				body = (hkpRigidBody*)HkResolveBodyByID(hullID, &wrapper, &root, &hull);
			}
			if (!body || !wrapper || !hull || !body->pWorld || body->pWorld->criticalOperationsLockCount) return;
			float massInv = body->motion.bodyMassInv;
			if (!std::isfinite(massInv) || !(massInv > 0)) return;
			float change = HullSpeedChange(speed, ramMass, 1.0f / massInv);
			if (!(change > 0)) return;
			Thud(hullID, hull, speed);
			Config* profile = ProfileForVehicle(hull);
			bool open = profile && HasExposedRider(*profile);
			if (ridden && open && Unseats(change) && Unseat(hullID, from, speed, change, forwardX, forwardY, riderID, vx, vy, heading)) return;
			HkApplySpeedChange(wrapper, massInv, forwardX * change, forwardY * change, 0);
			Log("mount charge: %s hull %08X of %.0f kg shoved %.1f m/s at %.0f", driven ? "driven" : "parked", hullID,
				1.0f / massInv, change, speed);
		}
	}

	void Strike(TESObjectREFR* mount, const UInt32* hulls, unsigned count, float speed, float forwardX, float forwardY,
		const Config& c)
	{
		if (!mount || !hulls || !count || !Charging(speed, c.mountSprintThreshold, c.mountRamMass)) return;
		const NiVector3 from = mount->position;
		const float ramMass = c.mountRamMass;
		UInt32 world = SpawnedActorWorld();
		UInt32 met[kMaxHulls];
		if (count > kMaxHulls) count = kMaxHulls;
		for (unsigned i = 0; i < count; i++) met[i] = hulls[i];
		UInt32 now = GetTickCount();
		//the cart it draws rides its own hitch
		UInt32 cart = Trailer::TrailerOf(mount->refID);
		for (unsigned i = 0; i < count; i++) {
			if (SpawnedActorWorld() != world) return;
			if (met[i] != cart && !Cooling(met[i], now)) StrikeHull(met[i], from, speed, forwardX, forwardY, ramMass);
		}
	}
}
