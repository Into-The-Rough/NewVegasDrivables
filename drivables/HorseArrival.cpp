#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "HorseArrival.h"
#include "HorseGateTransitPolicy.h"
#include "HavokBodyApi.h"
#include "RideNavigationAccess.h"
#include "RideContinuation.h"
#include "SceneQueries.h"
#include "Log.h"
#include <cmath>
#include <cstdint>
#include <initializer_list>

namespace Drivables::HorseArrival {
	using namespace HorseGateTransitPolicy;

	static bool Clear(uint32_t filter, const NiVector3& from, const NiVector3& to, uint32_t ignorePlayer, uint32_t ignoreHorse)
	{
		float fraction = 1.0f;
		bool complete = false;
		return !SceneQueries::ProbeRay(RideNavigationAccess::RayContext(),
				   {from, to, filter, true, ignorePlayer, ignoreHorse},
				   {&fraction, nullptr, nullptr, nullptr, nullptr, nullptr, &complete})
			&& complete;
	}

	bool FindStand(PlayerCharacter* player, Actor* horse, NiVector3& point, float& heading, bool beside)
	{
		const auto playerToken = RideContinuation::Capture(player);
		const auto horseToken = RideContinuation::Capture(horse);
		const NiVector3 origin = player->position;
		TESObjectCELL* cell = player->parentCell;
		auto current = [&] {
			return RideContinuation::Current(playerToken) && RideContinuation::Current(horseToken)
				&& player->parentCell == cell && player->position.x == origin.x
				&& player->position.y == origin.y && player->position.z == origin.z
				&& player->rotation.z == heading;
		};
		auto clear = [&](uint32_t filter, const NiVector3& from, const NiVector3& to) {
			return Clear(filter, from, to, beside ? playerToken.actorID : 0, beside ? horseToken.actorID : 0);
		};
		heading = player->rotation.z;
		if (!std::isfinite(heading)) return false;
		float fx = sinf(heading), fy = cosf(heading);
		float rx = fy, ry = -fx;
		uint32_t filter = VehicleFilterInfo(player, LAYER_CAMERAPICK);
		GroundProbePolicy support;
		support.parkedSupport = true;
		support.ignoreWater = beside;
		support.axleZ = origin.z + kStandMaxRise;
		uint32_t tried = 0, noGround = 0, steep = 0, hidden = 0, roofed = 0, blocked = 0;
		const float behind[] = {-220.0f, -320.0f, -420.0f};
		const float besideOffsets[] = {0.0f, 180.0f, -180.0f};
		const float* forwards = beside ? behind : kStandForward;
		const float* sides = beside ? besideOffsets : kStandSide;
		unsigned forwardCount = beside ? 3 : 6, sideCount = beside ? 3 : 5;
		for (unsigned f = 0; f < forwardCount; ++f)
			for (unsigned s = 0; s < sideCount; ++s) {
				if (!current()) return false;
				float forward = forwards[f], side = sides[s];
				tried++;
				NiVector3 candidate = {
					origin.x + fx * forward + rx * side,
					origin.y + fy * forward + ry * side,
					origin.z};
				NiVector3 normal = {};
				SceneQueries::GroundRequest ground = {candidate, filter, player, horse, &support};
				if (!SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(), ground,
						{&candidate.z, nullptr, nullptr, nullptr, nullptr, &normal})
					|| !std::isfinite(candidate.z)
					|| fabsf(candidate.z - origin.z) > kStandMaxRise) {
					noGround++;
					continue;
				}
				if (!current()) return false;
				if (!std::isfinite(normal.z) || normal.z < kMinGroundNormalZ) {
					steep++;
					continue;
				}
				if (beside) {
					float water = 0;
					if (SceneQueries::ProbeWaterHeight(candidate, player->parentCell, water) && water >= candidate.z) continue;
					bool supported = true;
					for (float end : {-kBodyHalfLength, kBodyHalfLength}) {
						if (!current()) return false;
						NiVector3 foot = {candidate.x + fx * end, candidate.y + fy * end, candidate.z};
						float height = 0;
						NiVector3 slope = {};
						if (!SceneQueries::ProbeGroundSelected(RideNavigationAccess::GroundContext(),
								{foot, filter, player, horse, &support}, {&height, nullptr, nullptr, nullptr, nullptr, &slope})
							|| !std::isfinite(height) || fabsf(height - candidate.z) > 35.0f || !std::isfinite(slope.z) || slope.z < kMinGroundNormalZ) {
							supported = false;
							break;
						}
					}
					if (!current()) return false;
					if (!supported) continue;
				}
				float reach = sqrtf(forward * forward + side * side);
				if (reach > 10.0f && !clear(filter, {origin.x, origin.y, origin.z + 70.0f}, {candidate.x, candidate.y, candidate.z + 70.0f})) {
					hidden++;
					continue;
				}
				if (!current()) return false;
				if (!clear(filter, {candidate.x, candidate.y, candidate.z + 5.0f},
						{candidate.x, candidate.y, candidate.z + kHeadroom})) {
					roofed++;
					continue;
				}
				bool open = true;
				const float lanes[3] = {-kBodyHalfWidth, 0.0f, kBodyHalfWidth};
				for (float lane : lanes) {
					if (!current()) return false;
					float height = lane == 0.0f ? 50.0f : kShoulderHeight;
					NiVector3 rear = {candidate.x - fx * kBodyHalfLength + rx * lane,
						candidate.y - fy * kBodyHalfLength + ry * lane, candidate.z + height};
					NiVector3 front = {candidate.x + fx * kBodyHalfLength + rx * lane,
						candidate.y + fy * kBodyHalfLength + ry * lane, candidate.z + height};
					if (!clear(filter, rear, front)) {
						open = false;
						break;
					}
				}
				if (!open) {
					blocked++;
					continue;
				}
				if (!current()) return false;
				candidate.z += 4.0f;
				point = candidate;
				Log("horse arrival: stand %.0f ahead %.0f aside at %.0f/%.0f/%.0f heading %.1f after %u tries",
					forward, side, point.x, point.y, point.z, heading * 57.2957795f, tried);
				return true;
			}
		Log("horse arrival: no stand in %u tries (ground %u steep %u hidden %u roof %u body %u)",
			tried, noGround, steep, hidden, roofed, blocked);
		return false;
	}

}
