#include "../dynamics/HopperFeel.h"

#include <cmath>
#include <cstdio>

static int failures = 0;

static void Check(bool value, const char* name)
{
	if (!value) {
		std::printf("FAIL: %s\n", name);
		failures++;
	}
}

static bool Near(float a, float b, float tolerance = 1e-3f) { return std::fabs(a - b) <= tolerance; }

int main()
{
	HopperFeel::State feel;
	Check(HopperFeel::HeightScale(feel) == 1.0f, "a resting ball is round");
	Check(Near(HopperFeel::WidthScale(1.0f), 1.0f), "a round ball has unit width");
	Check(Near(HopperFeel::WidthScale(0.81f), 1.0f / 0.9f), "a squashed ball widens to keep its volume");

	HopperFeel::Touchdown(feel, 6.0f);
	float lowest = 1.0f;
	for (int i = 0; i < 60; i++) {
		HopperFeel::Update(feel, 1.0f / 60.0f, false, 0);
		if (HopperFeel::HeightScale(feel) < lowest) lowest = HopperFeel::HeightScale(feel);
	}
	Check(lowest < 0.9f && lowest >= HopperFeel::kScaleFloor, "a landing squashes the ball within bounds");
	Check(std::fabs(feel.squash.position) < 0.05f, "the squash rings out within a second");

	HopperFeel::State lag;
	HopperFeel::Touchdown(lag, 6.0f);
	float deepest = 0, highest = 0;
	for (int i = 0; i < 90; i++) {
		HopperFeel::Update(lag, 1.0f / 60.0f, false, 0);
		if (lag.seat.position < deepest) deepest = lag.seat.position;
		if (lag.seat.position > highest) highest = lag.seat.position;
	}
	Check(deepest < -3.0f && deepest >= -HopperFeel::kSeatMax, "the rider sinks on landing");
	Check(highest > 0.5f, "the rider overshoots upward after the sink");

	HopperFeel::State thrown;
	HopperFeel::Thrown(thrown, 3.6f);
	HopperFeel::Update(thrown, 0.1f, false, 0);
	Check(thrown.lean.position > 0 && thrown.lean.position <= HopperFeel::kLeanMax, "a forward kick throws the rider back");
	HopperFeel::State pulled;
	HopperFeel::Thrown(pulled, -2.0f);
	HopperFeel::Update(pulled, 0.1f, false, 0);
	Check(pulled.lean.position < 0, "a reverse kick throws the rider forward");

	HopperFeel::State flight;
	for (int i = 0; i < 60; i++) HopperFeel::Update(flight, 1.0f / 60.0f, true, 6.0f);
	Check(Near(flight.tilt, 6.0f * HopperFeel::kTiltPerSpeed, 1e-3f), "flight tips the ball with its speed");
	for (int i = 0; i < 60; i++) HopperFeel::Update(flight, 1.0f / 60.0f, true, 100.0f);
	Check(Near(flight.tilt, HopperFeel::kTiltMax), "the flight tilt is capped");
	for (int i = 0; i < 60; i++) HopperFeel::Update(flight, 1.0f / 60.0f, false, 6.0f);
	Check(flight.tilt == 0, "the ball stands up again on the ground");

	float identity[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
	float tilt[9];
	Check(HopperFeel::TiltMatrix(0.2f, 0, 1, tilt), "a moving ball gets a tilt");
	float top[3] = {tilt[2], tilt[5], tilt[8]};
	Check(top[1] > 0.19f && top[2] > 0.97f && Near(top[0], 0, 1e-4f), "the top tips along the travel direction");
	Check(!HopperFeel::TiltMatrix(0.2f, 0, 0, tilt), "no direction means no tilt");
	float lean[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
	HopperFeel::TiltLean(identity, 0.2f, 1, 0, lean);
	Check(lean[2] > 0.19f && Near(lean[5], 0, 1e-4f), "tilt in the world composes onto the lean");
	float heading[9] = {0, -1, 0, 1, 0, 0, 0, 0, 1};
	float turnedLean[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
	HopperFeel::TiltLean(heading, 0.2f, 1, 0, turnedLean);
	float worldTop[3] = {0, 0, 0};
	for (int r = 0; r < 3; r++)
		for (int k = 0; k < 3; k++) worldTop[r] += heading[r * 3 + k] * turnedLean[k * 3 + 2];
	Check(worldTop[0] > 0.19f && Near(worldTop[1], 0, 1e-4f), "a turned root still tips along the world travel");
	float squash[9];
	HopperFeel::SquashMatrix(0.81f, identity, squash);
	Check(Near(squash[8], 0.81f) && Near(squash[0], 1.0f / 0.9f) && Near(squash[4], 1.0f / 0.9f), "the squash scales height down and width up");

	std::printf("hopper feel %s\n", failures ? "failed" : "passed");
	return failures ? 1 : 0;
}
