#include "src/HorseAnimationPreparation.h"
#ifndef HORSE_PREPARATION_REAL
namespace HorseAnimationPreparation {
	Work::Work() : acquired(true) {}

	Work::~Work() = default;

	Timer::Timer(Stage value) : stage(value) {}

	Timer::~Timer() = default;

	void ReleaseSource(ModelLoader*, const char*) {}
}
#endif
