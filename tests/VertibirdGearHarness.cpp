#include "../dynamics/VertibirdGear.h"
#include <cstdio>
#include <limits>

using namespace VertibirdGear;
static int failures = 0;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

static Request Tick(State& st, const Input& in, int count)
{
	Request result = kHold;
	for (int i = 0; i < count; i++) result = Update(st, in, 0.25f);
	return result;
}

int main()
{
	Input in;
	in.support = in.powered = true;
	in.gap = 32;
	Check(InitialDown(in), "an existing bird resting on known ground starts down");
	in.gap = 3000;
	Check(!InitialDown(in), "an airborne save starts up");
	in.support = false;
	Check(!InitialDown(in), "missing ground is never a parked zero");
	in.support = true;
	State st;
	Adopt(st, true);
	in.gap = 200;
	in.verticalSpeed = 3;
	Check(Tick(st, in, 8) == kHold, "a small bounce cannot retract the gear");
	in.gap = 600;
	Check(Tick(st, in, 2) == kHold, "takeoff waits for sustained clearance");
	Check(Tick(st, in, 1) == kRetract, "established climb retracts");
	Check(st.down, "a request alone does not claim native playback succeeded");
	Adopt(st, false);
	Check(Tick(st, in, 8) == kHold, "a held climb never restarts retraction");
	in.gap = 150;
	in.speed = 30;
	in.verticalSpeed = -3;
	Check(Tick(st, in, 20) == kHold, "a fast low pass never deploys");
	in.speed = 5;
	in.gap = 800;
	in.verticalSpeed = -8;
	Check(Tick(st, in, 1) == kHold && Tick(st, in, 1) == kDeploy,
		"sink rate gives the three second deployment an early lead");
	Adopt(st, true);
	in.gap = 550;
	in.verticalSpeed = 0;
	in.verticalCommand = 6;
	Check(Tick(st, in, 3) == kRetract, "a sustained go-around can reverse deployment");
	Adopt(st, false);
	in.verticalCommand = -6;
	in.verticalSpeed = -3;
	Check(Tick(st, in, 2) == kDeploy, "aborting takeoff can reverse retraction");
	Adopt(st, true);
	in.gap = 600;
	in.verticalCommand = 0;
	in.verticalSpeed = 0;
	Check(Tick(st, in, 40) == kHold, "height hysteresis retains down gear in low hover");
	Adopt(st, false);
	in.gap = 200;
	in.speed = 0;
	Check(Tick(st, in, 2) == kDeploy, "settling into low hover prepares the gear");
	Adopt(st, true);
	in.gap = 1200;
	Check(Tick(st, in, 3) == kRetract, "a high hover eventually stows the gear");
	Adopt(st, false);
	in.gap = 200;
	Tick(st, in, 1);
	in.support = false;
	Check(Tick(st, in, 4) == kHold, "loss of support cancels the approach dwell");
	in.support = true;
	Check(Tick(st, in, 1) == kHold, "reacquired support must earn a fresh dwell");
	Check(Update(st, in, 2.0f) == kHold && st.dwell == 0,
		"a frame stall cannot complete a dwell");
	in.powered = false;
	Check(Tick(st, in, 8) == kHold, "engine shutdown does not start a new gear cycle");
	in.powered = true;
	in.gap = std::numeric_limits<float>::quiet_NaN();
	Check(Tick(st, in, 8) == kHold, "nan clearance fails closed");
	in.gap = 200;
	in.scale = 0;
	Check(Tick(st, in, 8) == kHold, "invalid scale fails closed");
	in.scale = 2;
	in.gap = 500;
	Check(InitialDown(in), "restoration uses the live mesh scale");
	State other;
	Adopt(other, true);
	Adopt(st, false);
	Check(Tick(st, in, 2) == kDeploy && other.down && other.dwell == 0,
		"player and AI birds do not share gear state");
	Check(MinimumGap(true, true, false, 1) > 29.130f,
		"locked clearance covers the measured deployed wheel bottoms");
	Check(MinimumGap(true, false, true, 1) > 109.041f,
		"moving clearance covers the measured native folding sweep");
	Check(MinimumGap(false, true, true, 1) == 0
		&& MinimumGap(true, false, false, 1) == 0,
		"missing assets and stowed gear provide no invented landing floor");
	State manual;
	in.scale = 1; in.gap = 3000; in.powered = true; in.support = false;
	Check(Cycle(manual) == kDown && Update(manual, in, 0.25f) == kDeploy,
		"manual down works in flight without waiting for a distant ground return");
	Adopt(manual, true);
	Check(Update(manual, in, 0.25f) == kHold && manual.mode == kDown,
		"native lock adoption preserves the selected manual mode");
	Check(Cycle(manual) == kUp && Update(manual, in, 0.25f) == kHold,
		"manual retraction waits for known folding clearance");
	in.support = true; in.gap = 32;
	Check(Update(manual, in, 0.25f) == kHold, "manual up cannot fold the wheels through the ground");
	in.gap = 200;
	Check(Update(manual, in, 0.25f) == kRetract, "manual up retracts once the pilot lifts clear");
	Check(Cycle(manual) == kAuto && manual.dwell == 0, "third press restores automatic control with a fresh dwell");
	Cycle(manual); in.powered = false; Adopt(manual, false);
	Check(Update(manual, in, 0.25f) == kHold, "manual command cannot start powered gear motion with the engine off");
	return failures ? 1 : 0;
}
