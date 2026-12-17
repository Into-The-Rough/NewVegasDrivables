#pragma once

#include "drivables/Config.h"

namespace Drivables::RideViews {
	enum class View : unsigned char {
		Near,
		Mid,
		Far
	};

	//rides framed by their hull bounds skip the legacy camDistMin/camPullback boom
	inline bool FramedChase(const Config& config)
	{
		return !config.livingMount && !config.fixedWing && !IsVtolAircraft(config) && config.camFrameGap > 0;
	}

	//the ride steps through chase views, the rest toggle first and third person
	bool Cycles(const Config& config);
	bool EntryThirdPerson(bool fallbackThird);
	void RememberPov(bool third);
	//the views frame the hull and wait for its chase bounds, the rest step a boom of the ride's own
	bool FramesHull(const Config& config);
	//the unframed driving boom's base length in the current view
	float Boom(const Config& config);
	//the tap from first person lands on the class's first chase view
	void EnterFromFirst(const Config& config);
	//the next chase view on a tap, false once the list is spent and the tap goes to first person
	bool Advance(const Config& config);
	//the wheel moves along the chase views without leaving them, true when the view changed
	bool Step(const Config& config, int direction);
	float Gap(const Config& config);
	float RestPitch(const Config& config);
	const char* Name(const Config& config);
	//a change waits in memory, Tick writes it once the views rest and Flush writes it now
	void Tick(unsigned now);
	void Flush();
}
