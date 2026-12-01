#include "../dynamics/HoverBikeHop.h"
#include "../dynamics/HoverBikePolish.h"
#include "../dynamics/FlightPlanner.h"
#include <cstdio>
#include <initializer_list>
#include <limits>

using namespace HoverBikeHop;
static int failures;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) ++failures;
}

static void Ready(State& s)
{
	for (int i = 0; i < 30; ++i) Update(s, false, true, true, 1.f / 60);
}

static float RunHop(float hz, bool hold, float hang = kHangSeconds, float* linger = nullptr)
{
	State hop;
	Ready(hop);
	FlightPlanner::State flight;
	FlightPlanner::Params p;
	p.clearanceGated = false;
	flight.admitted = true;
	flight.snap.hasBody = true;
	flight.snap.powered = true;
	flight.supportEverSeen = true;
	float height = 32, speed = 0, peak = height;
	int launches = 0;
	float highSeconds = 0;
	for (int i = 0; i < int(hz * 8); ++i) {
		bool inactive = hop.elapsed < 0;
		float lift = Update(hop, hold || i == 0, true,
			Settled(true, height, 32, speed), 1 / hz, hang);
		if (inactive && hop.elapsed >= 0) ++launches;
		p.desiredHullGap = 32 + lift;
		flight.supportAge = 0;
		flight.supportGap = height;
		flight.snap.position.z = height;
		flight.snap.velocity.z = speed;
		auto cmd = FlightPlanner::FinishFrame(flight, p, 1 / hz);
		//publication includes gravity compensation; havok applies gravity afterward
		speed = cmd.linearVelocity.z - p.gravityComp / hz;
		height += speed * FlightPlanner::kGameUnitsPerMetre / hz;
		if (height > peak) peak = height;
		if (height > 120) highSeconds += 1 / hz;
	}
	Check(launches == 1 && peak > 80 && peak < 200,
		"one bounded hop reaches the real flight servo");
	Check(std::fabs(height - 32) < 1 && std::fabs(speed) < .05f,
		"flight servo returns to normal clearance with Space held or released");
	std::printf("hop %.0f Hz held %u peak %.2f final %.2f linger %.2f\n", hz, hold, peak, height, highSeconds);
	if (linger) *linger = highSeconds;
	return peak;
}

int main()
{
	State held;
	Ready(held);
	float peak = 0;
	int launches = 0;
	for (int i = 0; i < 3600; ++i) {
		bool inactive = held.elapsed < 0;
		float lift = Update(held, true, true, true, 1.f / 60);
		if (inactive && held.elapsed >= 0) ++launches;
		if (lift > peak) peak = lift;
	}
	Check(launches == 1 && peak <= kLift && held.elapsed < 0,
		"holding Space for a minute produces one finite hop");
	State spam;
	Ready(spam);
	Update(spam, true, true, true, .016f);
	for (int i = 0; i < 600; ++i) Update(spam, i % 2, true, false, .016f);
	Check(spam.elapsed < 0 && !spam.armed, "tapping in midair cannot stack hops");
	Ready(spam);
	Update(spam, true, true, true, .016f);
	Check(Thrusting(spam), "a fresh press works after settling and releasing");
	Update(spam, true, false, true, .016f);
	Update(spam, true, true, true, .016f);
	Check(spam.elapsed < 0, "engine cut or mount gate cancels hop without a held-key relaunch");
	State startup;
	for (int i = 0; i < 120; ++i) Update(startup, true, true, true, .016f);
	Check(startup.elapsed < 0, "mounting with Space held cannot hop");
	Ready(startup);
	Update(startup, true, true, false, .016f);
	for (int i = 0; i < 120; ++i) Update(startup, true, true, true, .016f);
	Check(startup.elapsed < 0, "an airborne press is not queued for landing");
	Check(!Settled(false, 32, 32, 0) && !Settled(true, 100, 32, 0)
		&& !Settled(true, 32, 32, -4), "unknown support, height and descent block rearming");
	Check(!Settled(true, std::numeric_limits<float>::quiet_NaN(), 32, 0),
		"invalid support cannot arm a hop");
	Ready(startup);
	Update(startup, true, true, true, .016f);
	Check(Update(startup, true, true, true, 5) == 0 && startup.elapsed < 0,
		"a long frame expires the hop without extending thrust");
	Check(Update(startup, true, true, true, std::numeric_limits<float>::quiet_NaN()) == 0,
		"invalid frame timing cannot publish lift");
	float baseline = RunHop(60, true);
	for (float hz : {30.f, 120.f, 144.f})
		Check(std::fabs(RunHop(hz, true) - baseline) < 4, "hop height is stable across frame rates");
	Check(std::fabs(RunHop(60, false) - baseline) < .01f,
		"tap and hold have the same trajectory");
	float oldLinger, newLinger;
	RunHop(60, true, .15f, &oldLinger);
	RunHop(60, true, .65f, &newLinger);
	Check(newLinger > oldLinger + .25f, "longer hang holds the bike aloft visibly longer");
	RunHop(60, true, 0);
	RunHop(60, true, 1.5f);
	State edited;
	Ready(edited);
	Update(edited, true, true, true, .016f, .15f);
	for (int i = 0; i < 120; ++i) Update(edited, true, true, true, .016f, 1.5f);
	Check(edited.elapsed < 0, "editing hang time cannot extend an already active hop");
	HoverDynamics::State motion;
	FlightPlanner::State flight;
	FlightPlanner::Params p;
	p.clearanceGated = false;
	p.planarAccel = 7.5f;
	p.brakeAccel = 15;
	flight.admitted = true;
	flight.snap.hasBody = true;
	flight.snap.powered = true;
	float speed = 20;
	for (int i = 0; i < 240; ++i) {
		auto drive = HoverDynamics::AdvancePlanar(motion, speed, 0,
			1, 0, 1, 0, 1.f / 60, 43.7f, 5, 7.5f, 1.5f, 68, 34, 18, 5, 1);
		flight.snap.velocity.x = speed;
		flight.snap.requestedVelocity.x = drive.forward;
		speed = FlightPlanner::FinishFrame(flight, p, 1.f / 60).linearVelocity.x;
	}
	Check(speed == 0, "handbrake stops the flight command even with throttle held");
	HoverBikePolish::State fx;
	HoverBikePolish::Input in;
	in.running = true; in.brake = 1; in.speed = 20;
	HoverBikePolish::Output out;
	for (int i = 0; i < 180; ++i) out = HoverBikePolish::Update(fx, in, 1.f / 60);
	Check(out.brake[0] > .7f && out.brake[1] > .7f,
		"airbrake demand opens both forward jets");
	return failures ? 1 : 0;
}
