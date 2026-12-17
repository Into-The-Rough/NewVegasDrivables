#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "drivables/ExitClearance.h"
#include "drivables/ExitClearancePolicy.h"
#include "drivables/ActorPlacementApi.h"
#include "drivables/VehicleRefApi.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/SceneQueries.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::ExitClearance {
	namespace Policy = ExitClearancePolicy;

	struct Probe {
		const Ride& ride;
		UInt32 filter;
		bool complete = true;
		bool ignoreActors = true;

		//actors never count, the ride and its stand-in only when asked to, a wall or a heap always does
		bool Hit(const NiVector3& from, const NiVector3& to, bool throughRide, float& fraction, TESObjectREFR** owner = nullptr)
		{
			bool done = false;
			fraction = 1.0f;
			UInt32 rideID = throughRide ? ride.ref->refID : 0, proxyID = throughRide ? ride.proxyID : 0;
			bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(), {from, to, filter, true, rideID, proxyID, ignoreActors},
				{&fraction, nullptr, owner, nullptr, nullptr, nullptr, &done});
			if (!done) complete = false;
			return done && hit && std::isfinite(fraction);
		}
	};

	static bool PathClear(Probe& probe, const NiVector3& centre, const NiVector3& spot)
	{
		const float dx = spot.x - centre.x, dy = spot.y - centre.y, length = std::sqrt(dx * dx + dy * dy);
		if (!(length > 1.0f)) return true;
		for (float height : {Policy::kWaist, Policy::kHead}) {
			const NiVector3 from = {centre.x, centre.y, centre.z + height};
			const NiVector3 to = {spot.x + dx / length * Policy::kCapsuleRadius, spot.y + dy / length * Policy::kCapsuleRadius, centre.z + height};
			float fraction = 1.0f;
			if (probe.Hit(from, to, true, fraction)) return false;
		}
		return probe.complete;
	}

	static bool Column(Probe& probe, const NiVector3& spot, float baseZ, float& stand)
	{
		const float start = baseZ + Policy::kWaist, bottom = baseZ - Policy::kColumnDrop;
		float fraction = 1.0f;
		bool ground = probe.Hit({spot.x, spot.y, start}, {spot.x, spot.y, bottom}, true, fraction);
		const float groundZ = start + (bottom - start) * fraction;
		if (!probe.complete || !ground) return false;
		bool roof = probe.Hit({spot.x, spot.y, groundZ + Policy::kRoofStart}, {spot.x, spot.y, groundZ + Policy::kHeadroom}, true, fraction);
		return probe.complete && Policy::StandingRoom(ground, groundZ, bottom, roof, stand);
	}

	bool HorseLane(TESObjectREFR* horse, const NiVector3& feet, float yaw, float advance)
	{
		auto* player = PlayerCharacter::GetSingleton();
		if (!horse || !player || !horse->parentCell || horse->parentCell != player->parentCell) return false;
		Ride ride{horse, player->refID, yaw};
		Probe probe{ride, VehicleFilterInfo(player, LAYER_CAMERAPICK), true, false};
		NiVector3 end = feet;
		end.x += std::sin(yaw) * advance;
		end.y += std::cos(yaw) * advance;
		NiVector3 mid = {(feet.x + end.x) * .5f, (feet.y + end.y) * .5f, feet.z};
		float stand = 0, middle = 0, ahead = 0;
		return PathClear(probe, horse->position, feet) && PathClear(probe, feet, end)
			&& Column(probe, feet, horse->position.z, stand) && Column(probe, end, horse->position.z, ahead)
			&& Column(probe, mid, horse->position.z, middle) && std::fabs(middle - stand) <= 18.f
			&& std::fabs(ahead - middle) <= 18.f && std::fabs(stand - ahead) <= 28.f && std::fabs(stand - Policy::kStandLift - feet.z) <= 32.f;
	}

	//on top only stands on the ride itself, never on a roof or branch over it
	static bool OnTop(Probe& probe, const NiVector3& centre, float& stand)
	{
		const float top = centre.z + Policy::kAboveReach, bottom = centre.z - Policy::kColumnDrop;
		float fraction = 1.0f;
		TESObjectREFR* owner = nullptr;
		bool hit = probe.Hit({centre.x, centre.y, top}, {centre.x, centre.y, bottom}, false, fraction, &owner);
		if (!probe.complete || !owner || (owner != probe.ride.ref && owner->refID != probe.ride.proxyID)) return false;
		return Policy::StandingOnTop(top, bottom, hit, top + (bottom - top) * fraction, stand);
	}

	static float BoundRadius(TESObjectREFR* ref)
	{
		NiNode* root = ref ? ref->GetRefNiNode() : nullptr;
		float radius = root && root->m_kWorldBound ? root->m_kWorldBound->radius : 0;
		return std::isfinite(radius) && radius > 0 ? radius : 0;
	}

	static bool Choose(const Ride& ride, const NiVector3& preferred, const NiVector3* skip, NiVector3& out, Policy::Spot& taken)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!ride.ref || !pc) return false;
		Probe probe{ride, VehicleFilterInfo(pc, LAYER_CAMERAPICK)};
		const NiVector3 centre = ride.ref->position;
		const float radius = BoundRadius(ride.ref);
		for (unsigned i = 0; i < Policy::kSpotCount; ++i) {
			const auto spot = (Policy::Spot)i;
			const Policy::Vec at = Policy::SpotAt(spot, {centre.x, centre.y, centre.z}, {preferred.x, preferred.y, preferred.z}, ride.heading, radius);
			NiVector3 position = {at.x, at.y, at.z};
			if (skip) {
				const float dx = position.x - skip->x, dy = position.y - skip->y;
				if (dx * dx + dy * dy < Policy::kCapsuleRadius * Policy::kCapsuleRadius * 4) continue;
			}
			float stand = 0;
			bool clear = spot == Policy::kAbove ? OnTop(probe, centre, stand) : PathClear(probe, centre, position) && Column(probe, position, centre.z, stand);
			if (!probe.complete) {
				Log("exit spot: %08X probe incomplete at the %s spot", ride.ref->refID, Policy::SpotName(spot));
				return false;
			}
			if (!clear) continue;
			if (spot != Policy::kPreferred) position.z = stand;
			out = position;
			taken = spot;
			return true;
		}
		return false;
	}

	NiVector3 Choose(const Ride& ride, const NiVector3& preferred)
	{
		NiVector3 out = preferred;
		Policy::Spot taken = Policy::kPreferred;
		if (!Choose(ride, preferred, nullptr, out, taken)) {
			if (ride.ref) Log("exit spot: %08X no spot proven clear, kept the preferred spot", ride.ref->refID);
			return preferred;
		}
		if (taken != Policy::kPreferred)
			Log("exit spot: %08X preferred spot walled off, took the %s spot at %.0f/%.0f/%.0f", ride.ref->refID, Policy::SpotName(taken), out.x, out.y, out.z);
		return out;
	}

	//a ride that has rolled this far from the player is no reference for where they stand
	constexpr float kWatchReach = 1500.0f;
	static Policy::Watch s_watch;
	static UInt32 s_rideID = 0, s_proxyID = 0;
	static float s_heading = 0;
	static NiVector3 s_preferred;

	void Watch(const Ride& ride, const NiVector3& preferred)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!ride.ref || !pc) return;
		Policy::Begin(s_watch, pc->position.x, pc->position.y);
		s_rideID = ride.ref->refID;
		s_proxyID = ride.proxyID;
		s_heading = ride.heading;
		s_preferred = preferred;
	}

	void Reset()
	{
		s_watch = Policy::Watch();
		s_rideID = s_proxyID = 0;
	}

	void Update(float dt, bool riding)
	{
		if (!s_watch.active) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESObjectREFR* rideRef = ResolveVehicleRef(s_rideID);
		const float dx = rideRef && pc ? rideRef->position.x - pc->position.x : 0, dy = rideRef && pc ? rideRef->position.y - pc->position.y : 0;
		if (riding || !pc || !rideRef || dx * dx + dy * dy > kWatchReach * kWatchReach) {
			Reset();
			return;
		}
		bool intent = pc->actorMover && (pc->actorMover->GetMovementFlags() & 0xF);
		bool knocked = pc->baseProcess && pc->baseProcess->GetKnockedState() != 0;
		if (!Policy::Step(s_watch, dt, pc->position.x, pc->position.y, intent, knocked)) return;
		Ride ride{rideRef, s_proxyID, s_heading};
		Probe probe{ride, VehicleFilterInfo(pc, LAYER_CAMERAPICK)};
		float stand = 0;
		const NiVector3 here = pc->position;
		bool walled = !PathClear(probe, ride.ref->position, here) || !Column(probe, here, here.z, stand);
		if (!probe.complete || !walled) {
			Log("exit unstick: player held still pushing to move by %08X, %s", s_rideID, probe.complete ? "nothing walls it off, left alone" : "probe incomplete");
			return;
		}
		NiVector3 out;
		Policy::Spot taken = Policy::kPreferred;
		if (!Choose(ride, s_preferred, &here, out, taken)) {
			Log("exit unstick: player walled off from %08X, no clear spot found", s_rideID);
			return;
		}
		TeleportActor(pc, out);
		Log("exit unstick: player walled off from %08X, moved to the %s spot at %.0f/%.0f/%.0f", s_rideID, Policy::SpotName(taken), out.x, out.y, out.z);
	}
}
