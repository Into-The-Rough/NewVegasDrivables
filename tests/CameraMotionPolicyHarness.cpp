#include "../camera/CameraMotionPolicy.h"

#include <cstdio>

static int failures = 0;

static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

int main()
{
	using namespace CameraMotionPolicy;
	Check(MotionScale(kFull) == 1.0f && PullbackScale(kFull) == 1.0f,
		"full preserves authored motion");
	Check(MotionScale(kReduced) == 0.5f && PullbackScale(kReduced) == 1.0f,
		"reduced halves motion and retains pullback");
	Check(MotionScale(kOff) == 0 && PullbackScale(kOff) == 0,
		"off removes decorative motion and pullback");
	Check(AllowsAutoRecenter(kFull) && AllowsAutoRecenter(kReduced)
		&& !AllowsAutoRecenter(kOff),
		"off leaves manual orbit where the player put it");
	Check(RoadShakeScale(kReduced, 1) == 0.5f
		&& RoadShakeScale(kFull, 0) == 0,
		"road shake composes preset and user gate");
	Check(ImpactScale(kReduced, 1) == 0.5f
		&& ImpactScale(kFull, 0) == 0,
		"impact shake composes preset and user gate");
	Check(FovScale(kReduced, 1) == 0.5f && FovScale(kOff, 1) == 0,
		"dynamic fov follows accessibility mode");
	Check(RollScale(kReduced, 1) == 0.5f && RollScale(kFull, 0) == 0,
		"camera roll composes preset and user gate");
	Check(AllowsDirector(kFull, 1, true, false)
		&& !AllowsDirector(kReduced, 1, true, false)
		&& !AllowsDirector(kFull, 1, true, true),
		"director requires full motion and no aiming");
	Check(AllowsImpactBlur(kFull, 1)
		&& !AllowsImpactBlur(kReduced, 1)
		&& !AllowsImpactBlur(kFull, 0),
		"blur is full-only and separately gated");
	Check(AllowsJumpSlowmo(kFull, 1)
		&& !AllowsJumpSlowmo(kReduced, 1)
		&& !AllowsJumpSlowmo(kFull, 0),
		"jump slow motion is full-only and separately gated");
	Check(Resolve(99) == kFull, "invalid modes fail to current behaviour");
	Check(!SteadyChase(kFull) && !SteadyChase(kReduced) && SteadyChase(kOff) && kSteady == kOff,
		"off mode is steady chase");
	Check(SteadyYawRate(4.0f) < 4.0f && SteadyYawRate(20.0f) == 3.0f && SteadyYawRate(1.0f) == 0.75f,
		"steady yaw rate softens and caps tight turn follow");
	return failures ? 1 : 0;
}
