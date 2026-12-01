#pragma once

#include <cmath>

namespace GroundHitSelection
{
	enum Rejection
	{
		kAccept,
		kRejectSelf,
		kRejectActor,
		kRejectForeignVehicle,
		kRejectAboveAxle,
		kRejectDynamic,
		kRejectSteep,
		kRejectNonRigid
	};

	struct Result
	{
		int index = -1;
		float fraction = 1.0f;
		unsigned invalid = 0;
		unsigned self = 0;
		unsigned actor = 0;
		unsigned foreignVehicle = 0;
		unsigned aboveAxle = 0;
		unsigned dynamic = 0;
		unsigned steep = 0;
		unsigned nonRigid = 0;
	};

	inline Rejection ClassifyVisualWheelSupport(float hitZ, float axleZ,
		bool foreignVehicle)
	{
		if (foreignVehicle) return kRejectForeignVehicle;
		if (!std::isfinite(hitZ) || !std::isfinite(axleZ) || hitZ > axleZ)
			return kRejectAboveAxle;
		return kAccept;
	}

	inline void Consider(Result& result, int index, float fraction, Rejection rejection)
	{
		if (!std::isfinite(fraction) || fraction < 0 || fraction > 1) {
			result.invalid++;
			return;
		}
		if (rejection == kRejectSelf) {
			result.self++;
			return;
		}
		if (rejection == kRejectActor) {
			result.actor++;
			return;
		}
		if (rejection == kRejectForeignVehicle) {
			result.foreignVehicle++;
			return;
		}
		if (rejection == kRejectAboveAxle) {
			result.aboveAxle++;
			return;
		}
		if (rejection == kRejectDynamic) {
			result.dynamic++;
			return;
		}
		if (rejection == kRejectSteep) {
			result.steep++;
			return;
		}
		if (rejection == kRejectNonRigid) {
			result.nonRigid++;
			return;
		}
		if (result.index < 0 || fraction < result.fraction) {
			result.index = index;
			result.fraction = fraction;
		}
	}
}
