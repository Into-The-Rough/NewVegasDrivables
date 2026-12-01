#include "../dynamics/CarAnimPolicy.h"
#include <cstdio>

static int s_failures = 0;
static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok) s_failures++;
}

using namespace CarAnimPolicy;

static Available Full()
{
	Available a;
	for (int i = 0; i < kGroupCount; i++) a.group[i] = true;
	return a;
}

static Decision Tick(Machine& m, const Signals& in, const Available& have)
{
	Advance(m, 1.0f / 60.0f);
	return Step(m, in, 1.0f / 60.0f, have);
}

static Decision Run(Machine& m, const Signals& in, const Available& have,
	float seconds)
{
	Decision d;
	for (float t = 0; t < seconds; t += 1.0f / 60.0f) {
		d = Tick(m, in, have);
		if (d.request) return d;
	}
	return d;
}

int main()
{
	Available have = Full();
	Signals still;

	{
		Machine m;
		Decision d = Tick(m, still, have);
		Check(d.request && d.state == kSIdle, "a fresh driver requests the idle");
	}

	{
		Machine m;
		Tick(m, still, have);
		Signals left;
		left.steer = -1.0f;
		Decision d = Run(m, left, have, 0.4f);
		Check(d.request && d.state == kSSteerLStart, "a held left steer plays the start");
		Finish(m);
		d = Tick(m, left, have);
		Check(d.request && d.state == kSSteerLLoop, "the left start hands over to the loop");
		Signals released;
		d = Run(m, released, have, 0.6f);
		Check(d.request && d.state == kSSteerLEnd, "centering plays the left end");
		Finish(m);
		d = Tick(m, released, have);
		Check(d.request && d.state == kSIdle, "the left end returns to idle");
	}

	{
		Machine m;
		m.state = kSSteerLLoop;
		m.steerSmooth = -1.0f;
		Signals right;
		right.steer = 1.0f;
		Decision d = Run(m, right, have, 0.6f);
		Check(d.request && d.state == kSSteerLEnd, "crossing the wheel finishes the old side");
		Run(m, right, have, 0.7f);
		Finish(m);
		d = Tick(m, right, have);
		Check(d.request && d.state == kSSteerRStart, "then the opposite side starts");
	}

	{
		Machine m;
		Tick(m, still, have);
		Signals reverse;
		reverse.reverse = true;
		reverse.reverseGear = true;
		Decision d = Tick(m, reverse, have);
		Check(d.request && d.state == kSReverseLoop && !d.interrupt,
			"back input in reverse gear goes straight to the stable loop");
		d = Tick(m, still, have);
		Check(d.request && d.interrupt && d.state == kSIdle,
			"leaving reverse returns straight to the driving idle");
		d = Tick(m, still, have);
		Check(!d.request && m.state == kSIdle,
			"the driving idle stays stable after reverse");
	}

	{
		Machine m;
		Tick(m, still, have);
		NotifyRadio(m);
		NotifyGear(m);
		Decision d = Tick(m, still, have);
		Check(d.request && d.state == kSGear, "gear changes take priority over radio");
		d = Tick(m, still, have);
		Check(!d.request, "a one-shot owns the channel until it finishes");
		Finish(m);
		d = Tick(m, still, have);
		Check(d.request && d.state == kSRadio, "the queued radio gesture follows the gear change");
	}

	{
		Machine m;
		m.state = kSGear;
		Signals reverse;
		reverse.reverse = true;
		reverse.reverseGear = true;
		Decision d = Tick(m, reverse, have);
		Check(d.request && d.interrupt && d.state == kSReverseLoop,
			"reverse interrupts an active gear gesture with the stable loop");
	}

	{
		Machine m;
		Tick(m, still, have);
		NotifyGear(m);
		Signals reverse;
		reverse.reverse = true;
		reverse.reverseGear = true;
		Decision d = Tick(m, reverse, have);
		Check(d.request && !d.interrupt && d.state == kSReverseLoop
			&& !(m.pending & kEventGear),
			"reverse discards a pending gear gesture before it starts");
	}

	{
		Machine m;
		m.state = kSSteerLLoop;
		m.steerSmooth = -1.0f;
		Signals left;
		left.steer = -1.0f;
		NotifyHorn(m);
		Decision d = Tick(m, left, have);
		Check(d.request && d.state == kSSteerLEnd, "an event centers the wheel first");
		Finish(m);
		d = Tick(m, left, have);
		Check(d.request && d.state == kSHorn, "the horn plays after the wheel is centered");
	}

	{
		Machine m;
		Tick(m, still, have);
		Signals braking;
		braking.speedMS = 8.0f;
		braking.brake = 1.0f;
		Decision d = Tick(m, braking, have);
		Check(d.request && d.state == kSBrake, "a hard brake at speed triggers the reaction");
		Finish(m);
		d = Tick(m, braking, have);
		Check(d.request && d.state == kSIdle, "a held brake does not retrigger");
		Signals released = braking;
		released.brake = 0;
		Tick(m, released, have);
		d = Tick(m, braking, have);
		Check(d.request && d.state == kSBrake, "releasing rearms the brake reaction");
	}

	{
		Machine m;
		Tick(m, still, have);
		Signals start;
		start.igniting = true;
		Decision d = Tick(m, start, have);
		Check(d.request && d.state == kSIgnition, "the ignition edge turns the key");
		Finish(m);
		d = Tick(m, start, have);
		Check(d.request && d.state == kSIdle, "a held ignition edge does not repeat");
		Tick(m, still, have);
		d = Tick(m, start, have);
		Check(d.request && d.state == kSIgnition, "a later ignition attempt can play again");
	}

	{
		Available bare = have;
		bare.group[kGGear] = false;
		Machine m;
		Tick(m, still, bare);
		NotifyGear(m);
		Decision d = Tick(m, still, bare);
		Check(!d.request && m.state == kSIdle && !m.pending,
			"an unavailable event is discarded without disturbing the idle");
	}

	{
		Machine m;
		m.state = kSIdle;
		m.stateTime = 1.0f;
		Advance(m, -1.0f);
		Signals bad;
		bad.steer = INFINITY;
		Decision d = Step(m, bad, -1.0f, have);
		Check(!d.request && m.stateTime == 1.0f && m.steerSmooth == 0,
			"invalid frame input leaves the driver stable");
	}

	for (int back = 0; back < 2; back++) for (int gear = 0; gear < 2; gear++) {
		const float speeds[] = { -8, -0.7f, 0, 0.7f, 8 };
		for (float speed : speeds) {
			Machine m;
			m.state = kSIdle;
			Signals input;
			input.reverse = back != 0;
			input.reverseGear = gear != 0;
			input.speedMS = speed;
			Tick(m, input, have);
			Check(m.state == (back && gear ? kSReverseLoop : kSIdle),
				"reverse requires both back input and selected reverse gear regardless of velocity");
		}
	}

	for (int release = 0; release < 2; release++) {
		Machine m;
		m.state = kSReverseLoop;
		NotifyGear(m);
		Signals input;
		input.speedMS = -8;
		input.reverse = release != 0;
		input.reverseGear = release == 0;
		Decision d = Tick(m, input, have);
		Check(d.request && d.interrupt && d.state == kSIdle && !m.pending,
			"releasing back or leaving reverse gear exits directly even while rolling backward");
		Check(!Tick(m, input, have).request,
			"backward motion does not restart the reverse pose after release");
	}

	{
		Machine m;
		m.state = kSIdle;
		Signals braking;
		braking.speedMS = 8;
		braking.brake = 1;
		braking.reverse = true;
		Decision d = Tick(m, braking, have);
		Check(d.request && d.state == kSBrake,
			"back input while still in forward gear plays the brake reaction");
		Finish(m);
		d = Tick(m, braking, have);
		Check(d.request && d.state == kSIdle,
			"a held back brake cannot turn into the reverse loop in forward gear");
	}

	if (s_failures) {
		std::printf("%d failures\n", s_failures);
		return 1;
	}
	std::puts("car animation policy passed");
	return 0;
}
