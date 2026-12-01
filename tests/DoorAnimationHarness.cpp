#include "../drivables/DoorAnimation.h"

#include <cmath>
#include <cstdio>
#include <limits>

using namespace Drivables::DoorAnimation;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static bool Near(float a, float b, float tolerance = 0.001f)
{
	float delta = a - b;
	return (delta < 0 ? -delta : delta) <= tolerance;
}

int main()
{
	const float duration = 0.74f;
	Check(Near(OpenFraction(0, duration), 0), "door begins closed");
	Check(OpenFraction(duration * 0.17f, duration) > 0.45f,
		"door eases open during the first third");
	Check(Near(OpenFraction(duration * 0.34f, duration), 1), "door reaches the stop");
	Check(Near(OpenFraction(duration * 0.50f, duration), 1), "door holds open");
	Check(OpenFraction(duration * 0.75f, duration) > 0
		&& OpenFraction(duration * 0.75f, duration) < 1, "door eases closed");
	Check(Near(OpenFraction(duration, duration), 0), "door finishes closed");
	Check(Near(OpenFraction(1, 0), 0), "missing transition leaves door closed");
	Check(Near(OpenFraction(-1, duration), 0), "negative time leaves door closed");
	Check(NearestDoor(-10, 0, 0) == kFrontLeft
		&& NearestDoor(10, 0, 0) == kFrontRight,
		"north-facing car selects its west or east door");
	Check(NearestDoor(0, 10, 1.57079633f) == kFrontLeft
		&& NearestDoor(0, -10, 1.57079633f) == kFrontRight,
		"east-facing one-body car selects its north or south door");
	Check(NearestDoor(0, 0, 0) == kFrontLeft,
		"side tie uses the driver door");
	bool driverSide = true, passengerSide = true;
	for (unsigned degree = 0; degree < 360; ++degree) {
		float heading = degree * 3.1415926536f / 180.0f;
		for (int forward = -200; forward <= 200; forward += 20) {
			float x = std::sin(heading) * forward;
			float y = std::cos(heading) * forward;
			driverSide &= NearestDoor(x - std::cos(heading) * 90,
				y + std::sin(heading) * 90, heading) == kFrontLeft;
			passengerSide &= NearestDoor(x + std::cos(heading) * 90,
				y - std::sin(heading) * 90, heading) == kFrontRight;
		}
	}
	Check(driverSide, "driver-side activation selects left at every heading along the car");
	Check(passengerSide, "opposite-side activation selects right at every heading along the car");
	Check((kFrontLeft | kFrontRight) == kBothFront,
		"companion transition selects both doors");
	Check(Near(LocalAngle(0, true), 0)
		&& Near(LocalAngle(1, true), -kOpenAngle)
		&& Near(LocalAngle(1, false), kOpenAngle),
		"front doors use mirrored outward hinge directions");
	float angle = LocalAngle(1, true);
	float hingeX = 47.6f, hingeY = 90.2f;
	float rearX = -46.0f, rearY = 87.1f;
	float openY = hingeY + std::sin(angle) * (rearX - hingeX)
		+ std::cos(angle) * (rearY - hingeY);
	Check(openY > rearY + 70.0f, "rear edge swings away from the driver side");
	angle = LocalAngle(1, false);
	hingeY = -90.2f;
	rearY = -87.1f;
	openY = hingeY + std::sin(angle) * (rearX - hingeX)
		+ std::cos(angle) * (rearY - hingeY);
	Check(openY < rearY - 70.0f, "rear edge swings away from the passenger side");

	float previous = 0;
	bool opensMonotonically = true;
	for (int step = 1; step <= 34; step++) {
		float current = OpenFraction(duration * step / 100.0f, duration);
		if (current < previous) opensMonotonically = false;
		previous = current;
	}
	Check(opensMonotonically, "opening segment is monotonic");

	previous = 1;
	bool closesMonotonically = true;
	for (int step = 57; step <= 94; step++) {
		float current = OpenFraction(duration * step / 100.0f, duration);
		if (current > previous) closesMonotonically = false;
		previous = current;
	}
	Check(closesMonotonically, "closing segment is monotonic");
	Check(ClipOpenFraction(0.7f, true) == 0,
		"get-in waits for the authored handle reach before opening");
	Check(ClipOpenFraction(0.5f, false) > 0.49f
		&& ClipOpenFraction(0.5f, true) == 0,
		"get-in and get-out use distinct authored door tracks");
	Check(ClipOpenFraction(1.5f, false) > 0.97f,
		"get-out holds the door while the actor steps out");
	Check(ClipOpenFraction(1.9f, false) > 0.5f
		&& ClipOpenFraction(1.9f, false) < 0.6f
		&& ClipOpenFraction(2.0f, false) == 0,
		"get-out closes on the actor's push, not after the three-second clip");
	Check(ClipOpenFraction(2.3f, true) > 0.38f
		&& ClipOpenFraction(2.4f, true) == 0,
		"get-in closes on its own later pull");
	bool noReplay = true, exactSamples = true, interpolated = true, bounded = true;
	for (unsigned i = 0; i < 91; ++i) {
		float time = i / 30.0f;
		exactSamples &= Near(ClipOpenFraction(time, true), CarDoorSamples::kGetIn[i], 0.00001f)
			&& Near(ClipOpenFraction(time, false), CarDoorSamples::kGetOut[i], 0.00001f);
		noReplay &= ClipOpenFraction(3 + time, true) == 0
			&& ClipOpenFraction(3 + time, false) == 0;
		if (i == 90) continue;
		interpolated &= Near(ClipOpenFraction((i + 0.5f) / 30, true),
			(CarDoorSamples::kGetIn[i] + CarDoorSamples::kGetIn[i + 1]) * 0.5f, 0.00001f)
			&& Near(ClipOpenFraction((i + 0.5f) / 30, false),
				(CarDoorSamples::kGetOut[i] + CarDoorSamples::kGetOut[i + 1]) * 0.5f, 0.00001f);
	}
	for (unsigned i = 0; i < 10000; ++i) {
		float a = ClipOpenFraction(i * 0.001f, true);
		float b = ClipOpenFraction(i * 0.001f, false);
		bounded &= a >= 0 && a <= 1 && b >= 0 && b <= 1;
	}
	Check(exactSamples, "both curves reproduce all 91 source samples");
	Check(interpolated, "between-frame sampling follows actor time without a second clock");
	Check(noReplay, "camera handoff time cannot replay either finished door curve");
	Check(bounded, "door fractions remain bounded throughout both clips");
	Check(ClipOpenFraction(-std::numeric_limits<float>::max(), false) == 0
		&& ClipOpenFraction(std::numeric_limits<float>::quiet_NaN(), false) == 0
		&& ClipOpenFraction(std::numeric_limits<float>::infinity(), true) == 0,
		"unsampled engine sentinel and invalid times keep the door closed");
	Check(ClipOpenFraction(std::numeric_limits<float>::max(), false) == 0,
		"extreme finite times cannot index outside the samples");
	return failures ? 1 : 0;
}
