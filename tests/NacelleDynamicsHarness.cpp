#include "../dynamics/NacelleDynamics.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace NacelleDynamics;
static unsigned checks = 0;
static void Check(bool ok, const char* name)
{
	if (!ok) { std::printf("FAIL %s\n", name); std::exit(1); }
	++checks;
}
static bool Near(float a, float b) { return std::fabs(a - b) < 0.001f; }
static State Run(State state, Input input, int fps, int seconds)
{
	for (int i = 0; i < fps * seconds; ++i) {
		Update(state, input, 1.0f / fps);
		Check(Valid(state.left, state.right), "motion stays inside the vanilla wing envelope");
	}
	return state;
}

int main()
{
	Input parked;
	parked.speed = 60;
	Check(Parked(Target(parked)), "ground idle stays parked even with stale forward speed");
	Input hover;
	hover.flight = true;
	Check(Near(Target(hover).left, 0) && Near(Target(hover).right, -3.14159265f),
		"hover points both rotor shafts up despite mirrored right wing");
	Input reverse = hover;
	reverse.speed = -45;
	Check(Near(Target(reverse).left, 0), "reverse travel keeps vertical lift");
	Input cruise = hover;
	cruise.speed = 10;
	Check(Near(Target(cruise).left, kCruiseLeft) && Near(Target(cruise).right, kCruiseRight),
		"ordinary 10 m/s forward flight reaches the vanilla flight pose");
	Input approach = cruise;
	approach.speed = 2;
	Check(Near(Target(approach).left, 0), "slowing to a hover returns to vertical lift");
	Input midway = cruise;
	midway.speed = 6;
	Check(Target(midway).left > 0.6f && Target(midway).left < 0.75f,
		"moderate forward movement produces a visible intermediate tilt");
	Input fast = cruise;
	fast.speed = 24;
	Check(Near(Target(fast).left, kCruiseLeft), "planner speed cap cannot tilt past the vanilla endpoint");
	Input takeoff;
	takeoff.climb = true;
	Check(Target(takeoff).mode == kHover, "climb lifts nacelles before the rotor flight latch engages");
	Input forwardClimb = cruise;
	forwardClimb.climb = true;
	Check(Near(Target(forwardClimb).left, kCruiseLeft), "climbing while moving forward retains forward tilt");
	State baseline;
	const int rates[] = { 30, 60, 120 };
	for (int fps : rates) {
		State state;
		state = Run(state, takeoff, fps, 6);
		Check(Near(state.left, 0) && Near(state.right, kHoverRight), "spool-up brings rotors flat");
		state = Run(state, cruise, fps, 2);
		Check(state.mode == kCruise && state.left > 1.2f, "cruise moves continuously toward forward thrust");
		if (fps == 30) baseline = state;
		else Check(Near(state.left, baseline.left) && Near(state.right, baseline.right),
			"blend cadence is independent of frame rate");
		state = Run(state, approach, fps, 6);
		Check(Near(state.left, 0) && state.mode == kHover, "approach returns to flat rotors");
		state = Run(state, parked, fps, 6);
		Check(Parked(state), "touchdown reaches exact parked hold and permits retirement");
		state = Run(state, takeoff, fps, 1);
		state = Run(state, parked, fps, 6);
		Check(Parked(state), "cancelled takeoff returns to parked hold");
	}
	State state = Target(cruise), other;
	Update(state, hover, .1f);
	Check(Parked(other), "other birds do not inherit the current nacelle transition");
	State saved = state;
	Update(state, hover, std::numeric_limits<float>::quiet_NaN());
	Update(state, hover, -1); Update(state, hover, 1);
	Check(state.left == saved.left && state.right == saved.right, "invalid frame time leaves the pose intact");
	cruise.speed = std::numeric_limits<float>::quiet_NaN();
	Check(Target(cruise).mode == kHover, "bad speed falls back to vertical lift");
	cruise.speed = std::numeric_limits<float>::infinity();
	Check(Target(cruise).mode == kHover, "infinite speed cannot produce an invalid angle");
	Check(!Valid(std::numeric_limits<float>::quiet_NaN(), kParkedRight)
		&& !Valid(5, kParkedRight) && !Valid(kParkedLeft, 0), "bad cosave angles are rejected");
	std::printf("NacelleDynamics: %u checks passed\n", checks);
}
