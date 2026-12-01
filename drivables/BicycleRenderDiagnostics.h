#pragma once
#include <cstdint>

namespace Drivables {
	struct SuspensionWheelVisualFrame;

	namespace WheelClearance {
		struct Scene;
	}
}

namespace Drivables::BicycleRenderDiagnostics {
	struct Fit {
		uint32_t status = 0;
		float pitch = 0, lift = 0;
		bool solved = false, applied = false;
	};

	void Capture(const WheelClearance::Scene& scene, const SuspensionWheelVisualFrame& wheels,
		const float* radius, const Fit& fit, bool sample);
}
