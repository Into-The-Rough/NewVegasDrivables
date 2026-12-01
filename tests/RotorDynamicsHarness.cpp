#include "../dynamics/RotorDynamics.h"
#include <cstdio>
#include <limits>

using namespace RotorDynamics;
static int failures = 0;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}
static bool Near(float a, float b) { return std::fabs(a - b) < 0.001f; }

int main()
{
	const int rates[] = { 30, 60, 75, 120 };
	for (int fps : rates) {
		State st;
		Input in;
		in.motor = in.climb = true;
		float dt = 1.0f / fps;
		for (int i = 0; i < fps * 3; i++) Update(st, in, dt);
		Check(Near(st.speed, 0.75f) && !st.flight, "three seconds of spin is still below takeoff readiness");
		for (int i = 0; i < fps; i++) Update(st, in, dt);
		Check(Near(st.speed, 1) && st.flight, "held climb reaches flying speed in four seconds");
		Check(Near(st.angle, std::fmod(72.0f, kTau)),
			"blade phase integrates the same four-second acceleration across frame rates");
		float phase = st.angle;
		in.motor = false;
		Update(st, in, dt);
		Check(st.speed > 0.99f && st.angle != phase && st.phase == kStopping,
			"engine cut retains rotor momentum and advances the visible blades");
		for (int i = 1; i < fps * 3; i++) Update(st, in, dt);
		Check(Near(st.speed, 0.5f), "shutdown loses half its speed over three seconds");
		for (int i = 0; i < fps * 3 + 1; i++) Update(st, in, dt);
		Output out = Present(st);
		Check(st.phase == kStopped && out.gain == 0 && out.blur == 0 && out.vibration == 0,
			"six-second coast ends with stopped visible blades and silent audio");
	}
	State idle;
	Input ground;
	ground.motor = ground.settled = true;
	for (int i = 0; i < 600; i++) Update(idle, ground, 1.0f / 60);
	Check(Near(idle.speed, kIdleSpeed) && !idle.flight && idle.phase == kIdle,
		"ignition alone stays at ground idle without authorising takeoff");
	State cancel;
	Input climb = ground;
	climb.climb = true;
	for (int i = 0; i < 210; i++) Update(cancel, climb, 1.0f / 60);
	for (int i = 0; i < 240; i++) Update(cancel, ground, 1.0f / 60);
	Check(!cancel.flight && Near(cancel.speed, kIdleSpeed),
		"releasing climb before readiness cancels takeoff and returns to idle");
	State airborne;
	airborne.speed = 1;
	airborne.flight = true;
	Input flight;
	flight.motor = flight.airborne = true;
	for (int i = 0; i < 120; i++) Update(airborne, flight, 1.0f / 60);
	Check(airborne.flight && Near(airborne.speed, 1),
		"a resumed airborne bird keeps flight speed without another startup");
	for (int i = 0; i < 180; i++) Update(airborne, ground, 1.0f / 60);
	Check(!airborne.flight && Near(airborne.speed, kIdleSpeed),
		"settling on the gear returns the rotor governor to idle");
	State restart;
	restart.speed = 0.4f;
	restart.angle = 2;
	Update(restart, climb, 0.1f);
	Check(Near(restart.speed, 0.425f) && restart.angle > 2,
		"restart continues from remaining spin and blade phase");
	State other = idle;
	Update(restart, climb, 0.1f);
	Check(other.speed == idle.speed && other.angle == idle.angle,
		"another bird's startup cannot change this bird's speed or phase");
	State previous = restart;
	Update(restart, climb, std::numeric_limits<float>::quiet_NaN());
	Update(restart, climb, -1);
	Update(restart, climb, 1);
	Check(restart.speed == previous.speed && restart.angle == previous.angle,
		"invalid or discontinuous frame time cannot jump the rotor state");
	State slow, fast;
	slow.speed = 0.1f; fast.speed = 0.85f;
	Output a = Present(slow), b = Present(fast);
	Check(a.gain < b.gain && a.pitch < b.pitch && a.blur == 0 && b.blur == 1,
		"sound pitch, gain and blur follow measured rotor speed");
	std::printf("%s\n", failures ? "HARNESS FAIL" : "HARNESS PASS");
	return failures ? 1 : 0;
}
