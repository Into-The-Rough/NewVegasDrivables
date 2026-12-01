#pragma once
#include <cmath>
#include "FlightShellTypes.h"

namespace RecoveryPlacement
{
	constexpr float kMaximumTilt = 0.61086524f;
	constexpr float kMinimumUp = 0.81915204f;
	constexpr float kClearance = 2.0f;
	constexpr float kExtraLift = 18.0f;

	//the fitted plane uses forward/right slopes; havok stores forward/left/up columns
	inline bool GroundRotation(float heading, float pitch, float roll, float (&columns)[3][4])
	{
		if (!std::isfinite(heading) || !std::isfinite(pitch) || !std::isfinite(roll)
			|| std::fabs(pitch) > kMaximumTilt || std::fabs(roll) > kMaximumTilt) return false;
		float p = std::tan(pitch), r = -std::tan(roll);
		float s = std::sin(heading), c = std::cos(heading);
		float up = 1 / std::sqrt(1 + p * p + r * r);
		if (up < kMinimumUp) return false;
		float forward = 1 / std::sqrt(1 + p * p);
		columns[0][0] = s * forward; columns[0][1] = c * forward;
		columns[0][2] = p * forward; columns[0][3] = 0;
		columns[2][0] = -(s * p + c * r) * up;
		columns[2][1] = -(c * p - s * r) * up;
		columns[2][2] = up; columns[2][3] = 0;
		for (unsigned i = 0; i < 3; ++i) {
			unsigned j = (i + 1) % 3, k = (i + 2) % 3;
			columns[1][i] = columns[2][j] * columns[0][k] - columns[2][k] * columns[0][j];
		}
		columns[1][3] = 0;
		return true;
	}

	inline bool SeatHeight(float floor, float roughness, float localMinimumZ,
		float upZ, float& z)
	{
		if (!std::isfinite(floor) || !std::isfinite(roughness) || roughness < 0
			|| !std::isfinite(localMinimumZ) || !std::isfinite(upZ)
			|| upZ < kMinimumUp || upZ > 1.00001f) return false;
		//local z is distance along the plane normal, not world vertical clearance
		z = floor + roughness + (kClearance - localMinimumZ) / upZ;
		return std::isfinite(z);
	}

	inline bool CanLift(const FlightShell::CastResult& result)
	{
		return result.valid && !result.trafficVeto && result.startOverlap
			&& !(result.rejectMask & (FlightShell::kReject_ClutterRoot | FlightShell::kReject_SteepNormal
				| FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange))
			&& result.startNormal.z >= kMinimumUp
			&& (!result.hasObstruction || result.obstructionNormal.z >= kMinimumUp);
	}
}
