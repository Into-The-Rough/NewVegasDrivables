#include "dynamics/KickstartPolicy.h"
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace Drivables::KickstartPolicy;

int main()
{
	assert(std::fabs(CatchTime(1) - kStamp * kStroke) < 1e-6f);
	assert(std::fabs(CatchTime(2) - (kStroke + kStamp * kStroke)) < 1e-6f);
	assert(CatchTime(0) == 0);
	unsigned index;
	float t;
	assert(Stroke(0, 2, index, t) && index == 0 && t == 0);
	assert(Stroke(kStroke * 1.5f, 2, index, t) && index == 1 && std::fabs(t - 0.5f) < 1e-5f);
	assert(!Stroke(kStroke * 2, 2, index, t) && !Stroke(-1, 2, index, t) && !Stroke(0, 0, index, t));
	float up, forward, outward, peak = 0;
	FootPath(0, up, forward, outward);
	assert(std::fabs(up) < 1e-5f && std::fabs(forward) < 1e-5f && std::fabs(outward) < 1e-5f);
	float previous = 0;
	for (float s = 0; s <= 1.0001f; s += 0.01f) {
		FootPath(s, up, forward, outward);
		if (up > peak) peak = up;
		assert(std::fabs(up - previous) < 6);
		previous = up;
	}
	assert(std::fabs(peak - kLift) < 1e-4f);
	FootPath(kStamp, up, forward, outward);
	assert(std::fabs(up + kBottom) < 1e-4f && outward > 0);
	FootPath(1, up, forward, outward);
	assert(std::fabs(up) < 1e-4f && std::fabs(forward) < 1e-4f && std::fabs(outward) < 1e-4f);
	Stall stall;
	bool died = false;
	for (int i = 0; i < 60; i++) died |= StallStep(stall, true, 1, 1, 0, 1, 0.4f, 1.0f / 60);
	assert(died);
	stall = {};
	died = false;
	for (int i = 0; i < 60; i++) died |= StallStep(stall, true, 1, 1, 3, 1, 0.4f, 1.0f / 60);
	assert(!died);
	for (int i = 0; i < 60; i++) died |= StallStep(stall, true, 1, 0, 0, 1, 0.4f, 1.0f / 60);
	assert(!died);
	for (int i = 0; i < 60; i++) died |= StallStep(stall, true, 1, 1, 0, 0.2f, 0.4f, 1.0f / 60);
	assert(!died);
	for (int i = 0; i < 60; i++) died |= StallStep(stall, true, 1, 1, 0, 1, 0, 1.0f / 60);
	assert(!died);
	for (int i = 0; i < 20; i++) died |= StallStep(stall, true, 1, 1, 0, 1, 0.4f, 1.0f / 60);
	assert(!died);
	StallStep(stall, true, 0, 1, 0, 1, 0.4f, 1.0f / 60);
	for (int i = 0; i < 20; i++) died |= StallStep(stall, true, 1, 1, 0, 1, 0.4f, 1.0f / 60);
	assert(!died);
	printf("PASS kickstart policy: catch %.2fs, lift %.0f\n", CatchTime(1), peak);
	return 0;
}
