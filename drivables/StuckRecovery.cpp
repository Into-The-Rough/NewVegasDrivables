#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "drivables/StuckRecovery.h"
#include "drivables/VehicleRecovery.h"
#include "drivables/Log.h"
#include <cstring>

namespace Drivables {
	namespace {
		const char* const kRejectNames[] = {"surface", "height", "clearance", "water", "wheel-reach", "seat-unhelpful"};
		constexpr unsigned kRejectKinds = sizeof(kRejectNames) / sizeof(kRejectNames[0]);

		const char* KindName(StuckRecovery::Kind kind)
		{
			return kind == StuckRecovery::Kind::Seat ? "seat" : kind == StuckRecovery::Kind::Trail ? "trail"
																								   : "ring";
		}

		struct Queries {
			TESObjectREFR* vehicle;
			const RecoveryPolicy::State& state;
			float referenceZ;
			unsigned rejects[kRejectKinds + 1] = {};

			bool Avoided(const RecoveryPolicy::Pose& at) { return RecoveryPolicy::Avoided(state, at); }

			bool Floor(float x, float y, float& z) { return RecoveryFloorAt(vehicle, x, y, referenceZ, &z); }

			bool Evaluate(const StuckRecovery::Candidate& c, StuckRecovery::Fit& fit)
			{
				hkMatrix3x4 rotation;
				const char* rejected = nullptr;
				if (SeatRecoverySpot(vehicle, c.at, c.kind == StuckRecovery::Kind::Seat, rotation, fit, rejected))
					return true;
				unsigned kind = 0;
				while (kind < kRejectKinds && (!rejected || std::strcmp(rejected, kRejectNames[kind]))) ++kind;
				++rejects[kind];
				return false;
			}
		};
	}

	bool FindStuckRecovery(TESObjectREFR* veh, const RecoveryPolicy::State& state,
		RecoveryPolicy::Pose& target, hkMatrix3x4& rotation, bool& inPlace)
	{
		inPlace = false;
		LARGE_INTEGER started, finished, frequency;
		QueryPerformanceCounter(&started);
		RecoveryPolicy::Pose source = state.latest.pose;
		float bottom;
		if (!ReadRecoverySource(veh, source, rotation, bottom) || RecoveryPolicy::Distance(source, state.latest.pose) > 7) {
			Log("recovery: stuck search unavailable body mapping or source drift");
			return false;
		}
		Queries query{veh, state, source.z};
		StuckRecovery::Candidate candidates[StuckRecovery::kMaximumCandidates];
		unsigned count = StuckRecovery::Gather(source, bottom, state, query, candidates);
		StuckRecovery::Candidate chosen;
		StuckRecovery::Fit fit;
		StuckRecovery::Stats stats;
		bool found = StuckRecovery::Choose(source, candidates, count, query, chosen, fit, stats);
		const char* rejected = nullptr;
		//the winner is seated again for the rotation the commit applies
		if (found && !SeatRecoverySpot(veh, chosen.at, chosen.kind == StuckRecovery::Kind::Seat, rotation, fit, rejected))
			found = false;
		const auto& r = query.rejects;
		QueryPerformanceCounter(&finished);
		QueryPerformanceFrequency(&frequency);
		float ms = 1000.0f * (float)(finished.QuadPart - started.QuadPart) / (float)frequency.QuadPart;
		if (found)
			Log("recovery: stuck search chose %s %u at %.1f/%.1f/%.1f heading %.3f distance %.1f cost %.1f pitch/roll %.3f/%.3f rough %.1f navmesh %u candidates %u evaluated %u accepted %u rejects surface/height/clearance/water/wheel/seat/other %u/%u/%u/%u/%u/%u/%u ms %.1f",
				KindName(chosen.kind), chosen.index, fit.target.x, fit.target.y, fit.target.z, fit.target.yaw,
				StuckRecovery::HorizontalDistance(source, fit.target), stats.cost, fit.pitch, fit.roll, fit.roughness,
				fit.offNavmesh ? 0u : 1u, stats.candidates, stats.evaluated, stats.accepted, r[0], r[1], r[2], r[3], r[4], r[5], r[6], ms);
		else
			Log("recovery: stuck search found nothing at %.1f/%.1f/%.1f bottom %.1f trail %u avoided %u candidates %u evaluated %u rejects surface/height/clearance/water/wheel/seat/other %u/%u/%u/%u/%u/%u/%u ms %.1f",
				source.x, source.y, source.z, bottom, state.count, state.avoidCount, stats.candidates, stats.evaluated,
				r[0], r[1], r[2], r[3], r[4], r[5], r[6], ms);
		if (!found) return false;
		target = fit.target;
		inPlace = chosen.kind == StuckRecovery::Kind::Seat;
		return true;
	}
}
