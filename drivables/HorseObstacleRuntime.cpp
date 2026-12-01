#include "HorseObstacleRuntime.h"
#include "HorseTravel.h"

namespace Drivables::HorseObstacleRuntime {
	static HorseObstacle::State s_state;
	static uint32_t s_epoch = 0;
	static bool s_busy = false;

	void Reset()
	{
		++s_epoch;
		HorseObstacle::Reset(s_state);
	}

	HorseObstacle::Decision Update(HorseObstacle::Input input,
		void (*observe)(const HorseTravel::Observation&))
	{
		if (s_busy) return {};
		struct Operation {
			Operation() { s_busy = true; }
			~Operation() { s_busy = false; }
		} operation;

		uint32_t epoch = s_epoch;
		HorseTravel::Observation samples[HorseTravel::kCapacity];
		uint32_t count = 0;
		while (count < HorseTravel::kCapacity && HorseTravel::TakeObservation(samples[count])) ++count;
		input.generation = HorseTravel::CurrentGeneration();
		input.continuity = HorseTravel::Continuity();
		auto result = HorseObstacle::Step(s_state, input, nullptr);
		input.dt = 0;
		for (uint32_t i = 0; i < count; ++i) {
			if (observe) observe(samples[i]);
			if (epoch != s_epoch || input.generation != HorseTravel::CurrentGeneration()
				|| input.continuity != HorseTravel::Continuity()) return {};
			auto step = HorseObstacle::Step(s_state, input, &samples[i]);
			step.notify = step.notify || result.notify;
			result = step;
		}
		if (!result.presentationStopped) result.notify = false;
		return result;
	}
}
