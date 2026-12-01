#include "dynamics/RoostPolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace Drivables::RoostPolicy;

int main()
{
	assert(Target(0.8f, 1, true, true) == 1);
	assert(Target(0.8f, 1, false, true) == 0 && Target(0.8f, 1, true, false) == 0);
	assert(Target(0.05f, 1, true, true) == 0);
	float half = Target(0.3f, 1, true, true);
	assert(half > 0.3f && half < 0.7f);
	assert(Target(0.8f, 0, true, true) > 0.35f && Target(0.8f, 0, true, true) < 0.45f);
	assert(Target(NAN, 1, true, true) == 0);
	float s = 0;
	for (int i = 0; i < 6; i++) s = Follow(s, 1, 1.0f / 60);
	assert(s > 0.7f && s < 0.9f);
	for (int i = 0; i < 30; i++) s = Follow(s, 1, 1.0f / 60);
	assert(s == 1);
	for (int i = 0; i < 6; i++) s = Follow(s, 0, 1.0f / 60);
	assert(s > 0.5f && s < 0.7f);
	for (int i = 0; i < 60; i++) s = Follow(s, 0, 1.0f / 60);
	assert(s == 0);
	assert(Clods(1, 1) == kClodRate && Dust(0.5f, 1) == kDustRate * 0.5f && Clods(1, 0) == 0);
	assert(InSpray(100, 0, 0) && InSpray(100, 80, 50));
	assert(!InSpray(10, 0, 0) && !InSpray(500, 0, 0) && !InSpray(100, 200, 0) && !InSpray(100, 0, 200));
	assert(!InSpray(-100, 0, 0));
	assert(PushAt(0, 1) == kPushForce && PushAt(kReach, 1) == kPushForce * 0.5f && PushAt(100, 0) == 0);
	printf("PASS roost policy\n");
	return 0;
}
