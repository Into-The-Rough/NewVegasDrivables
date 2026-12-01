#include "../dynamics/BoatDynamics.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <initializer_list>

using namespace BoatDynamics;
static void Check(bool good, const char* message) {
	if (!good) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
static void Near(float a, float b, float tolerance, const char* message) {
	Check(std::fabs(a - b) <= tolerance, message);
}
static void Samples(Sample (&s)[4], float depth, Vec velocity = {}) {
	for (int i = 0; i < 4; ++i)
		s[i] = { { (i < 2 ? kFloatForward : -kFloatForward) / 7,
			(i % 2 ? -kFloatSide : kFloatSide) / 7, (kFloatHeight - 65) / 7 }, velocity, depth, true };
}
static Wrench Evaluate(Sample (&s)[4], float command = 0, float steer = 0, Vec velocity = {}) {
	Sample prop = { { kPropForward / 7, 0, (kPropHeight - 65) / 7 }, velocity, kWaterline - kPropHeight, true };
	return Forces(s, prop, { 1, 0, 0 }, { 0, 1, 0 }, 1, command, steer, 9, 2.5f);
}
static float Settle(float dt, float start) {
	float rootZ = start, velocity = 0;
	for (int tick = 0; tick < int(15 / dt); ++tick) {
		Sample s[4]; Samples(s, -(rootZ + kFloatHeight), { 0, 0, velocity });
		float lift = Evaluate(s).acceleration.z;
		velocity += (lift - 9.81f) * dt;
		//engine gravity and impulses publish at approximately 68.53 gu/m
		rootZ += velocity * (0.0699219f * 70 * 2 * 7) * dt;
		Check(std::isfinite(rootZ) && std::fabs(rootZ) < 500, "heave remains bounded");
	}
	Near(velocity, 0, 0.01f, "heave comes to rest with no engine");
	return rootZ;
}
int main() {
	Sample s[4]; Samples(s, kDraft);
	auto neutral = Evaluate(s);
	Near(neutral.acceleration.z, 9.81f, 0.0001f, "displacement at draft balances gravity");
	Near(Dot(neutral.moment, neutral.moment), 0, 0.001f, "symmetric lift has no moment");
	for (float dt : { 1.0f / 30, 1.0f / 60, 1.0f / 120 })
		for (float start : { -10.0f, -50.0f, -80.0f })
			Near(Settle(dt, start), -kWaterline, 0.1f, "waterline converges across frame rates and starting depths");
	Samples(s, kDraft, { 8, -2, 0 });
	auto drag = Evaluate(s);
	Check(Dot(drag.acceleration, { 8, -2, 0 }) < 0, "water drag removes kinetic energy");
	Samples(s, kDraft, {0, 3, 0});
	Sample still = {{kPropForward / 7, 0, (kPropHeight - 65) / 7}, {0, 3, 0}, kWaterline - kPropHeight, true};
	float grip = Forces(s, still, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f).acceleration.y;
	float slide = Forces(s, still, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f, Hull{0.35f}).acceleration.y;
	Check(grip < slide && slide < 0, "a low side grip still resists a sideways slide, more weakly");
	Near(slide, grip * 0.35f, 0.0001f, "side grip scales the sideways water drag");
	Near(Forces(s, still, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f, Hull{std::numeric_limits<float>::quiet_NaN()}).acceleration.y, grip, 0.0001f, "invalid side grip keeps the default");
	Samples(s, kDraft);
	Check(Evaluate(s, 1, 1).moment.z < 0, "starboard rudder turns bow clockwise in prop wash");
	Check(Evaluate(s, -1, 1).moment.z > 0, "reverse wash reverses rudder torque");
	for (int i = 0; i < 4; ++i) s[i].depth -= s[i].lever.y * 7 * 0.08f;
	Check(Evaluate(s).moment.x < 0, "unequal displacement restores heel");
	for (auto& sample : s) sample.water = false;
	Sample dry;
	auto ground = Forces(s, dry, { 1, 0, 0 }, { 0, 1, 0 }, 1, 1, 1, 9, 2.5f);
	Near(Dot(ground.acceleration, ground.acceleration), 0, 0, "dry prop and hull provide no thrust or lift");
	Samples(s, kDraft);
	Sample invalid = { {}, {}, std::numeric_limits<float>::quiet_NaN(), true };
	auto bad = Forces(s, invalid, { 1, 0, 0 }, { 0, 1, 0 }, 1, 1, 1, 9, 2.5f);
	Near(bad.acceleration.x, 0, 0, "invalid water sample cannot drive the propeller");
	for (float command : { -1.0f, 1.0f }) {
		float speed = 0;
		for (int i = 0; i < 7200; ++i) {
			Samples(s, kDraft, { speed, 0, 0 });
			speed += Evaluate(s, command, 0, { speed, 0, 0 }).acceleration.x / 60;
		}
		Near(speed, command > 0 ? 9 : -2.5f, 0.05f, "drag limits sustained forward and reverse speed");
		float before = std::fabs(speed);
		for (int i = 0; i < 1800; ++i) {
			Samples(s, kDraft, { speed, 0, 0 });
			speed += Evaluate(s).acceleration.x / 60;
		}
		Check(std::fabs(speed) < before * 0.25f && speed * command > 0, "engine-off hull coasts to a stop without reversing");
	}
	for (float dt : { 1.0f / 30, 1.0f / 60, 1.0f / 120 }) {
		State wake;
		int batches = 0;
		for (int i = 0; i < int(10 / dt); ++i) {
			float size = WakeSize(wake, 9, dt, true);
			if (size > 0) {
				++batches;
				Check(size * 1024 >= 56 && size * 1024 <= 118, "native stamp diameter stays bounded at the stronger wake size");
			}
		}
		Check(batches >= 85 && batches <= 100, "wake emission stays bounded near ten batches per second across frame rates");
		for (int i = 0; i < 600; ++i)
			Check(WakeSize(wake, 0, dt, true) == 0, "stationary hull emits no wake");
		Check(WakeSize(wake, 9, dt, false) == 0, "dry hull emits no wake");
		Check(WakeSize(wake, 9, 10, true) == 0, "a pause does not enqueue a wake burst");
		Check(WakeSize(wake, std::numeric_limits<float>::quiet_NaN(), dt, true) == 0, "invalid motion emits no wake");
	}
	WakeStamp wake[6];
	Check(WakePattern(wake, 0.115f, 9, 1, 0, true) == 6, "powered forward travel adds screw wash to the hull wake");
	for (auto point : wake) {
		Check(point.size * 1024 <= 124, "every native stamp has a bounded diameter");
		Check(std::fabs(point.y) >= 120 || point.x < -307, "wake sources stay beside or behind the hull");
	}
	Check(wake[2].y > wake[0].y && wake[3].y < wake[1].y, "stern wake spreads outside the bow wake");
	Check(WakePattern(wake, 0.1f, 9, 0, 0, true) == 4, "coasting retains hull displacement without powered screw wash");
	Check(WakePattern(wake, 0.1f, 9, 1, 0, false) == 4, "dry propeller creates no screw wash");
	Check(WakePattern(wake, 0.07f, -2.5f, -1, 0, true) == 4 && wake[2].x > 307,
		"astern motion leaves the spreading wake ahead of the bow");
	Check(WakePattern(wake, 0.1f, 9, 1, 1, true) == 6 && wake[5].y > 0,
		"starboard rudder deflects screw wash to port");
	Check(WakePattern(wake, 0.1f, 9, 1, -1, true) == 6 && wake[5].y < 0,
		"port rudder deflects screw wash to starboard");
	Check(WakePattern(wake, 0, 9, 1, 0, true) == 0, "cadence gate cannot enqueue zero-size ripples");
	Check(WakePattern(wake, 0.1f, std::numeric_limits<float>::quiet_NaN(), 1, 0, true) == 0,
		"invalid heading motion cannot enqueue ripples");
	{
		Hull hover;
		hover.cushion = 0.8f;
		hover.cushionHeight = 60;
		Sample dry = {{kPropForward / 7, 0, (kPropHeight - 65) / 7}, {}, 0, false};
		Samples(s, kDraft);
		Near(Forces(s, dry, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f, hover).acceleration.z, 9.81f, 0.0001f, "a cushion leaves the float line at the draft");
		Samples(s, -30);
		Near(Forces(s, dry, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f, hover).acceleration.z, 9.81f * 0.8f * 0.5f, 0.0001f, "half way up its height the cushion carries half its share");
		Samples(s, -70);
		Near(Forces(s, dry, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f, hover).acceleration.z, 0, 0, "past its height the cushion is spent");
		Samples(s, kDraft);
		for (int i = 0; i < 4; ++i) s[i].depth -= s[i].lever.y * 7 * 0.08f;
		float bare = Evaluate(s).moment.x;
		Near(Forces(s, {{kPropForward / 7, 0, (kPropHeight - 65) / 7}, {}, kWaterline - kPropHeight, true}, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f, hover).moment.x,
			bare, 0.0001f, "the cushion leaves the righting moment to the floats");
		Near(bare, -kHeelStiffness * 0.08f * 57.29578f, std::fabs(bare) * 0.01f, "heel stiffness matches the floats");
		Samples(s, -30);
		Check(Forces(s, dry, {1, 0, 0}, {0, 1, 0}, 1, 1, 0, 9, 2.5f).acceleration.x == 0, "a water screw out of the water pushes nothing");
		hover.airFan = true;
		Check(Forces(s, dry, {1, 0, 0}, {0, 1, 0}, 1, 1, 0, 9, 2.5f, hover).acceleration.x > 0, "an air fan pushes out of the water");
		Check(Forces(s, dry, {1, 0, 0}, {0, 1, 0}, 1, -1, 0, 9, 2.5f, hover).acceleration.x < 0, "an air fan backs off a bank");
		Check(Forces(s, dry, {1, 0, 0}, {0, 1, 0}, -1, 1, 0, 9, 2.5f, hover).acceleration.x == 0, "an overturned fan pushes nothing");
		Near(Forces(s, dry, {1, 0, 0}, {0, 1, 0}, 1, 1, 0, 9, 2.5f, hover).acceleration.x, 0.04f * 9 + 0.017f * 81 + 0.7f, 0.0001f, "a standing fan on land has its full push");
		Sample flying = {{kPropForward / 7, 0, (kPropHeight - 65) / 7}, {9, 0, 0}, 0, false};
		Near(Forces(s, flying, {1, 0, 0}, {0, 1, 0}, 1, 1, 0, 9, 2.5f, hover).acceleration.x, 0, 0.0001f, "out of the water a fan stops gaining at top speed");
		Samples(s, kDraft, {9, 0, 0});
		Sample running = {{kPropForward / 7, 0, (kPropHeight - 65) / 7}, {9, 0, 0}, kWaterline - kPropHeight, true};
		Near(Forces(s, running, {1, 0, 0}, {0, 1, 0}, 1, 1, 0, 9, 2.5f, hover).acceleration.x, 0, 0.001f, "afloat the fan and the water drag meet at top speed");
		Samples(s, -30);
		Samples(s, kDraft, {0, 3, 0});
		Sample still = {{kPropForward / 7, 0, (kPropHeight - 65) / 7}, {0, 3, 0}, kWaterline - kPropHeight, true};
		Hull roll;
		roll.slipRoll = 1;
		float plain = Forces(s, still, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f).moment.x;
		Near(Forces(s, still, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f, roll).moment.x - plain, -kHeelStiffness * 3, 0.001f, "a slide to port heels the hull to port by a degree per m/s");
		Samples(s, -30, {0, 3, 0});
		Near(Forces(s, still, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f, roll).moment.x, Forces(s, still, {1, 0, 0}, {0, 1, 0}, 1, 0, 0, 9, 2.5f).moment.x, 0, "out of the water nothing holds a heel");
		State fan;
		Near(SpinFan(fan, 1, 0.5f), 0.4f, 0.0001f, "the fan winds up");
		Near(SpinFan(fan, 1, 1), 1, 0.0001f, "the fan reaches its speed");
		Near(SpinFan(fan, 0, 1), 0.7f, 0.0001f, "the fan coasts down slowly");
		Near(SpinFan(fan, -1, 1), 0.4f, 0.0001f, "reversing first brakes the fan at the coasting rate");
	}
	std::puts("boat physical contracts passed");
}
