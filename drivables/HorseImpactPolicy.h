#pragma once
#include "HorseTravelPolicy.h"
#include "HorseHoofContact.h"

namespace Drivables::HorseImpactAudio {
	enum class Kind : uint8_t { None, Takeoff, Landing, Water };
	enum class Bank : uint8_t { Generic, Hard, Soil, Sand, Wood, Metal, Count };
	enum class JumpSound : uint8_t { Unknown, Absent, Present };

	struct Event {
		Kind kind = Kind::None;
		uint32_t flightSerial = 0;
		int material = -1;
	};

	class Policy {
		uint32_t refID = 0, generation = 0, flightSerial = 0, continuity = 0, observationSerial = 0;
		uint32_t lastSurface = 0, surfaceBeforeAir = 0;
		float elapsed = 0, landingWait = 0, airTime = 0;
		double time = 0, lastAirTime = 0;
		HorseTravel::Vector landingPosition;
		HorseHoofContact::Surface cachedSurface;
		uintptr_t landingCell = 0;
		bool cached = false;
		bool active = false, sawAir = false, accepted = false;
		bool impactConsumed = false, retired = false;
		bool takeoff = false, landing = false, water = false, ownTakeoff = false;

		static bool Air(const HorseTravel::Snapshot& sample)
		{
			return (sample.state == HorseTravel::InAir || sample.state == HorseTravel::Jumping)
				&& !sample.supported && !sample.swimming;
		}

		void ClearFlight()
		{
			active = sawAir = accepted = takeoff = landing = water = false;
			impactConsumed = false;
			elapsed = landingWait = airTime = 0;
		}

		bool Surface(const HorseHoofContact::Surface* surface, HorseTravel::Vector position,
			uintptr_t cell, float maximumAge) const
		{
			if (!surface || surface->refID != refID || surface->generation != generation
				|| !surface->serial || surface->cell != cell || !surface->known
				|| !std::isfinite(surface->age) || surface->age < 0 || surface->age > maximumAge)
				return false;
			HorseTravel::Vector at{surface->x, surface->y, surface->z};
			HorseTravel::Vector normal{surface->nx, surface->ny, surface->nz};
			float normalLength = HorseTravel::Length(normal);
			return HorseTravel::Finite(at) && HorseTravel::Finite(normal)
				&& normalLength >= 0.8f && normalLength <= 1.2f && normal.z >= 0.6f
				&& HorseTravel::Length(HorseTravel::Subtract(at, position)) <= 64.0f;
		}

	public:
		void Bind(uint32_t horse, uint32_t epoch, bool takeoffOwned)
		{
			*this = {};
			refID = horse;
			generation = epoch;
			ownTakeoff = takeoffOwned;
		}

		void Launch()
		{
			if (!refID || !generation || retired || active || landing || water) return;
			ClearFlight();
			active = accepted = true;
			takeoff = ownTakeoff;
			surfaceBeforeAir = lastSurface;
			if (!++flightSerial) ++flightSerial;
		}

		void Observe(const HorseTravel::Observation& observation)
		{
			if (retired || observation.generation != generation || observation.after.refID != refID
				|| !observation.before.valid || !observation.after.valid
				|| !std::isfinite(observation.before.dt) || observation.before.dt <= 0
				|| observation.before.dt > HorseTravel::kMaximumStep
				|| !std::isfinite(observation.age) || observation.age < 0
				|| observation.age > HorseTravel::kMaximumStep) return;
			if (continuity && continuity != observation.continuity) ClearFlight();
			else if (observationSerial == observation.serial) return;
			continuity = observation.continuity;
			observationSerial = observation.serial;
			if (landing && observation.after.swimming) {
				water = true;
				landing = takeoff = false;
				return;
			}
			bool beforeAir = Air(observation.before), afterAir = Air(observation.after);
			if (beforeAir || afterAir) {
				if (!active && !landing && !water) {
					ClearFlight();
					active = true;
					surfaceBeforeAir = lastSurface;
					if (!++flightSerial) ++flightSerial;
				}
				sawAir = true;
				if (beforeAir) airTime += observation.before.dt;
				lastAirTime = time - observation.age - observation.before.dt;
			}
			if (!active) return;
			if (observation.after.swimming && (sawAir || accepted)) {
				water = true;
				landing = takeoff = false;
				active = false;
			} else if (sawAir && observation.after.state == HorseTravel::OnGround
				&& observation.after.supported) {
				if (!accepted && airTime < 0.03f) {
					ClearFlight();
					return;
				}
				landing = true;
				takeoff = false;
				active = false;
				landingWait = 0;
				landingPosition = observation.after.position;
				landingCell = observation.after.cell;
			}
		}

		Event Crash(uint32_t horse, uint32_t epoch, HorseTravel::Vector position,
			uintptr_t cell, const HorseHoofContact::Surface* surface)
		{
			if (!refID || horse != refID || epoch != generation || retired || impactConsumed
				|| !HorseTravel::Finite(position) || !cell) return {};
			if (!flightSerial) ++flightSerial;
			bool fresh = Surface(surface, position, cell, 0.1f)
				&& surface->serial != surfaceBeforeAir && time - surface->age >= lastAirTime;
			Event event{water ? Kind::Water : Kind::Landing, flightSerial,
				!water && fresh ? surface->material : -1};
			ClearFlight();
			impactConsumed = true;
			retired = true;
			return event;
		}

		Event Update(float dt, HorseTravel::Vector position, uintptr_t cell,
			const HorseHoofContact::Surface* surface)
		{
			if (!std::isfinite(dt) || dt < 0 || dt > HorseTravel::kMaximumStep
				|| !HorseTravel::Finite(position) || !cell) {
				ClearFlight();
				return {};
			}
			time += dt;
			if (cached) cachedSurface.age += dt;
			if (surface && surface->refID == refID && surface->generation == generation) {
				lastSurface = surface->serial;
				cachedSurface = *surface;
				cached = true;
			}
			if (active) {
				elapsed += dt;
				if ((!sawAir && elapsed > 0.5f) || elapsed > 30.0f) ClearFlight();
			}
			if (water) {
				water = false;
				impactConsumed = true;
				return {Kind::Water, flightSerial, -1};
			}
			if (landing) {
				landingWait += dt;
				bool fresh = Surface(surface, landingPosition, landingCell, 0.1f)
					&& surface->serial != surfaceBeforeAir
					&& time - surface->age >= lastAirTime;
				if (fresh || landingWait >= 0.1f) {
					landing = false;
					impactConsumed = true;
					return {Kind::Landing, flightSerial, fresh ? surface->material : -1};
				}
			}
			if (takeoff) {
				takeoff = false;
				const auto* takeoffSurface = surface ? surface : cached ? &cachedSurface : nullptr;
				return {Kind::Takeoff, flightSerial,
					Surface(takeoffSurface, position, cell, 0.25f) ? takeoffSurface->material : -1};
			}
			return {};
		}
	};
}
