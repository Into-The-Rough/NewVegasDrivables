#pragma once
#include "../dynamics/BicycleGroundFit.h"

namespace Drivables {
	struct Config;
	struct SuspensionWheelVisualFrame;

	namespace WheelClearance {
		struct Scene;
		struct Motion;
	}
}

namespace Drivables::BicycleGroundDiagnostics {
	struct Result {
		const char* stage = "gate";
		int wheel = -1;
		bool solved = false, applied = false;
		BicycleGroundFit::Fit fit;
	};

	class Trace {
		const WheelClearance::Scene& scene;
		const WheelClearance::Motion& motion;
		const SuspensionWheelVisualFrame& wheels;
		const float* radius;
		BicycleGroundFit::Vector before[2] = {};
		bool enabled = false, sample = false;

	public:
		Result result;
		Trace(const Config& config, const WheelClearance::Scene& scene,
			const WheelClearance::Motion& motion, const SuspensionWheelVisualFrame& wheels,
			const float* radius);
		~Trace();
		Trace(const Trace&) = delete;
		Trace& operator=(const Trace&) = delete;
	};
}
