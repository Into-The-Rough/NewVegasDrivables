#pragma once
#include <cstdint>

class TESObjectREFR;

namespace Drivables::BeachedAssist
{
	struct State
	{
		float effort = 0;
		float stalled = 0;
		float assistTime = 0;
		float retryCooldown = 0;
		float probeCooldown = 0;
		float logCooldown = 0;
		float touchAge = 1000.0f;
		float liftDelta = 0;
		float slideDelta = 0;
		float slideX = 0, slideY = 0;
		float touchX = 0, touchY = 0, touchZ = 0;
		std::uint32_t touchBody = 0;
		std::uint32_t touchRef = 0;
		std::uint32_t touchLayer = 0;
		std::uint32_t blocker = 0;
		unsigned gateMask = 0;
		unsigned loggedMask = 0;
		unsigned hangingMask = 0;
		int direction = 0;
		bool touchPoint = false;
		bool armed = false;
		bool active = false;
	};

	//chassis grounded on a rock or placed object with its wheels hanging, throttle held:
	//a capped lift and a slide along the throttle direction, only along a clear path
	void Step(TESObjectREFR* vehicle, float dt, float throttle, float serviceBrake,
		float handbrake, float headingVel);
}
