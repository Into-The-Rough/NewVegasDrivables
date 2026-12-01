#include "../dynamics/MotorcyclePitch.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>

using namespace MotorcyclePitch;

static Input Bike(float dt)
{
	Input in;
	in.dt = dt;
	in.mass = 300;
	in.cgHeight = 0.60f;
	in.frontDistance = 1.01f;
	in.rearDistance = 0.71f;
	in.speed = 12;
	in.frontGrounded = in.rearGrounded = true;
	in.wheelieCap = 0.698f;
	in.stoppieCap = 0.436f;
	in.riderPull = 0.80f;
	in.riderPush = 0.72f;
	return in;
}

int main()
{
	const float weight = 300 * kGravity;
	for (int hz : {30, 60, 144}) {
		float dt = 1.0f / hz;
		State s;
		Input in = Bike(dt);
		//lean back without throttle lifts nothing
		in.leanBack = true;
		for (int i = 0; i < hz; i++) assert(Step(s, in) == 0);
		assert(s.angle == 0 && !s.raised && s.leanBack > 0.99f);
		//light throttle with the rider back stays down
		in.throttle = 0.3f;
		in.rearForce = 0.2f * weight;
		for (int i = 0; i < hz * 2; i++) Step(s, in);
		assert(s.angle == 0 && !s.raised);
		//hard throttle lifts, rises with lag, meets the cap and holds
		in.throttle = 1.0f;
		in.rearForce = 0.65f * weight;
		float liftTime = -1, capTime = -1, previous = 0;
		unsigned lifts = 0;
		for (int i = 0; i < hz * 3; i++) {
			unsigned events = Step(s, in);
			if (events & kLift) { lifts++; if (liftTime < 0) liftTime = i * dt; }
			if (capTime < 0 && s.angle >= in.wheelieCap * kSoftCapStart) capTime = i * dt;
			assert(s.angle >= previous - 0.0001f || capTime >= 0);
			assert(s.angle <= in.wheelieCap * kHardCap + 0.0001f);
			previous = s.angle;
		}
		assert(lifts == 1 && liftTime >= 0 && liftTime < 0.4f);
		assert(capTime > liftTime + 0.3f && capTime < 2.5f);
		assert(s.raised && Amount(s) > 0.99f && WheelieAngle(s) > 0.6f && StoppieAngle(s) == 0);
		//close the throttle: it drops, lands once with a nose dip, then settles
		in.throttle = 0;
		in.rearForce = 0;
		in.leanBack = false;
		unsigned touches = 0, lowers = 0;
		float dip = 0, dropTime = -1;
		for (int i = 0; i < hz * 4; i++) {
			unsigned events = Step(s, in);
			touches += (events & kTouchdown) != 0;
			lowers += (events & kLower) != 0;
			if (dropTime < 0 && s.angle == 0) dropTime = i * dt;
			float angle = Angle(s);
			if (angle < dip) dip = angle;
		}
		assert(touches == 1 && lowers == 1);
		assert(dropTime > 0.3f && dropTime < 2.0f);
		assert(dip < -0.005f && dip > -0.12f);
		assert(!Busy(s) && Angle(s) == 0);
		std::printf("%d Hz wheelie: lift %.2fs cap %.2fs drop %.2fs dip %.2f deg\n",
			hz, liftTime, capTime, dropTime, dip * 57.29578f);

		//stoppie: a single back press is only a brake
		s = State();
		in = Bike(dt);
		in.frontForce = -0.63f * weight;
		in.backPressed = true;
		for (int i = 0; i < hz; i++) assert(Step(s, in) == 0);
		assert(s.angle == 0 && !s.gestureArmed);
		//double press arms the forward push and the rear comes up under hard braking
		in.backPressed = false;
		Step(s, in);
		in.backPressed = true;
		Step(s, in);
		assert(!s.gestureArmed && s.tapRemaining > 0);
		in.backPressed = false;
		for (int i = 0; i < hz / 10; i++) Step(s, in);
		in.backPressed = true;
		Step(s, in);
		assert(s.gestureArmed && s.strength > 0.44f);
		float peak = 0;
		unsigned rearLifts = 0;
		for (int i = 0; i < hz * 2; i++) {
			unsigned events = Step(s, in);
			rearLifts += (events & kStoppieLift) != 0;
			if (-s.angle > peak) peak = -s.angle;
			assert(s.angle <= 0 && s.angle >= -in.stoppieCap * kHardCap - 0.0001f);
		}
		assert(rearLifts == 1 && peak > 0.3f && s.stoppie && StoppieAmount(s) > 0.5f);
		//the soft cap lets it overshoot and settle short of the hard stop
		assert(peak > -s.angle + 0.005f && peak < in.stoppieCap * kHardCap);
		//the tail wags with steering while the rear is up and dies on the ground
		assert(TailYaw(s) == 0);
		for (int i = 0; i < hz; i++) { Step(s, in); UpdateSwing(s, dt, 1.0f, 20); }
		assert(TailYaw(s) > 0.03f && TailRoll(s) > 0.01f && ForkDive(s) > 3.0f);
		float wag = TailYaw(s);
		for (int i = 0; i < hz * 2; i++) { Step(s, in); UpdateSwing(s, dt, 0, 20); }
		assert(std::fabs(TailYaw(s)) < wag * 0.2f);
		assert(RearSpin(s, 50.0f) < 50.0f && RearSpin(s, 50.0f) >= 0);
		{
			State flat;
			flat.swing = 0.2f;
			UpdateSwing(flat, dt, 1.0f, 20);
			assert(flat.swing == 0 && TailYaw(flat) == 0 && RearSpin(flat, 50.0f) == 50.0f);
		}
		//light braking is not enough to hold it up
		in.frontForce = -0.12f * weight;
		for (int i = 0; i < hz * 3; i++) Step(s, in);
		assert(s.angle == 0 && !s.stoppie);
		//hard braking again, then scrubbing below the end speed sits the rider back
		in.frontForce = -0.63f * weight;
		for (int i = 0; i < hz * 2; i++) Step(s, in);
		assert(s.stoppie);
		in.speed = 2.0f;
		in.frontForce = -0.12f * weight;
		unsigned rearTouch = 0;
		float rebound = 0;
		for (int i = 0; i < hz * 4; i++) {
			unsigned events = Step(s, in);
			rearTouch += (events & kStoppieTouchdown) != 0;
			if (Angle(s) > rebound) rebound = Angle(s);
		}
		assert(rearTouch == 1 && rebound > 0.005f && !s.gestureArmed && s.angle == 0);
		in.backPressed = false;
		for (int i = 0; i < hz; i++) Step(s, in);
		assert(!Busy(s));
		std::printf("%d Hz stoppie: peak %.1f deg rebound %.2f deg\n", hz, peak * 57.29578f, rebound * 57.29578f);
	}

	//balance: a steady hold settles, pitch motion excites it
	{
		State s;
		s.angle = 0.5f;
		s.rate = 0;
		for (int i = 0; i < 240; i++) UpdateBalance(s, 1 / 60.f, 0, true, 20);
		assert(std::fabs(SteeringBias(s)) < 0.01f);
		s.rate = 2.0f;
		for (int i = 0; i < 30; i++) UpdateBalance(s, 1 / 60.f, 0, true, 20);
		assert(std::fabs(SteeringBias(s)) > 0.05f);
		assert(std::fabs(SteeringBias(s)) <= kBalanceSteer * kInstabilityGain);
		assert(std::fabs(BalanceRoll(s)) <= kBalanceRoll * kInstabilityGain);
		UpdateBalance(s, 1 / 60.f, 0, false, 20);
		assert(SteeringBias(s) == 0);
		s.angle = 0;
		UpdateBalance(s, 1 / 60.f, 1, true, 20);
		assert(SteeringBias(s) == 0);
		UpdateBalance(s, NAN, 1, true, 20);
		UpdateBalance(s, 0.1f, NAN, true, NAN);
		assert(std::isfinite(s.balance));
	}

	//hostile input never produces a non-finite pose
	{
		State s;
		Input in = Bike(1 / 60.f);
		in.leanBack = true;
		in.throttle = 1;
		in.rearForce = weight;
		for (int i = 0; i < 30; i++) Step(s, in);
		assert(s.raised);
		Input bad = in;
		bad.rearForce = NAN;
		bad.mass = 0;
		Step(s, bad);
		assert(std::isfinite(Angle(s)) && s.angle == 0);
		bad = in;
		bad.dt = NAN;
		assert(Step(s, bad) == 0);
		bad = in;
		bad.frontGrounded = bad.rearGrounded = false;
		Step(s, bad);
		assert(s.angle == 0 && s.rate == 0);
		bad = in;
		bad.wheelieCap = NAN;
		bad.speed = NAN;
		for (int i = 0; i < 60; i++) Step(s, bad);
		assert(s.angle == 0);
	}

	//fork touchdown arms above the contact angle and fires once on the way down
	{
		ForkPose fork;
		fork.valid = true;
		State s;
		s.angle = 0.3f;
		assert(!ContactTouchdown(fork, s, true, 0));
		assert(fork.touchdownArmed);
		s.angle = 0;
		assert(ContactTouchdown(fork, s, true, 0.1f));
		assert(!ContactTouchdown(fork, s, true, 0.1f));
		s.angle = 0.3f;
		ContactTouchdown(fork, s, true, 0);
		s.angle = 0;
		assert(!ContactTouchdown(fork, s, true, 1.0f));
	}
	assert(std::fabs(BalanceAngle(0.71f, 0.60f) - 0.869f) < 0.01f);

	//the yank hands the body a rate on the press, only with throttle, only once per lean-back
	{
		State s;
		Input in = Bike(1 / 60.f);
		in.yank = 1.0f;
		in.leanBack = true;
		Step(s, in);
		assert(s.rate == 0 && s.angle == 0);
		s = State();
		in.throttle = 0.5f;
		in.rearForce = 0.1f * weight;
		Step(s, in);
		assert(s.angle > 0 && s.rate > 0.2f);
		float after = s.rate;
		Step(s, in);
		assert(s.rate < after + 0.1f);
		//a stronger pull holds a wheelie the weaker one drops
		State weak, strong;
		Input w = Bike(1 / 60.f), st = Bike(1 / 60.f);
		w.leanBack = st.leanBack = true;
		w.throttle = st.throttle = 1.0f;
		w.rearForce = st.rearForce = 0.2f * weight;
		w.riderPull = 0.6f;
		st.riderPull = 0.9f;
		for (int i = 0; i < 120; i++) { Step(weak, w); Step(strong, st); }
		assert(weak.angle == 0 && strong.angle > 0.3f);
	}
	std::puts("motorcycle pitch passed");
}
