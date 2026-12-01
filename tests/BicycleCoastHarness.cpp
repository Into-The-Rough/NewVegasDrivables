#include "../dynamics/BicycleLife.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <limits>
#include <vector>

using namespace BicycleCoast;

static float Gap(const Pose& a, const Pose& b)
{
	return std::max({std::fabs(a.chest - b.chest), std::fabs(a.roll - b.roll),
		std::fabs(a.left - b.left), std::fabs(a.right - b.right)});
}

static BicycleLife::Input Coast()
{
	BicycleLife::Input in;
	in.dt = 1.f / 60;
	in.speed = 5;
	in.grounded = in.roadContact = in.ownsPose = true;
	in.identity = 100;
	return in;
}

static void Curves()
{
	for (auto gesture : {Gesture::Shoulder, Gesture::Grip}) {
		Pose previous;
		for (unsigned i = 0; i <= 10000; ++i) {
			float t = i / 10000.f;
			Pose a = Sample(gesture, t, false), b = Sample(gesture, t, true);
			assert(a.chest == b.chest && a.roll == -b.roll && a.left == b.right && a.right == b.left);
			assert(a.chest >= 0 && a.chest <= .018001f && std::fabs(a.roll) <= .006001f);
			assert(std::fabs(a.left) <= 1.80001f && std::fabs(a.right) <= 1.80001f);
			assert(Gap(a, previous) < .002f);
			previous = a;
		}
		assert(Gap(Sample(gesture, 0, false), {}) == 0 && Gap(Sample(gesture, 1, true), {}) == 0);
		assert(Gap(Sample(gesture, .0001f, false), {}) < .000001f);
		assert(Gap(Sample(gesture, .9999f, true), {}) < .000001f);
		assert(Gap(Sample(gesture, std::numeric_limits<float>::quiet_NaN(), false), {}) == 0);
	}
}

static void Admission()
{
	for (unsigned gate = 0; gate < 17; ++gate) {
		BicycleLife::State rider;
		auto in = Coast();
		switch (gate) {
			case 0: in.throttle = 1; break;
			case 1: in.cadence = 30; break;
			case 2: in.brake = .1f; break;
			case 3: in.steer = .4f; break;
			case 4: in.steer = -.4f; break;
			case 5: in.roll = .2f; break;
			case 6: in.vertical = 1; break;
			case 7: in.footDown = .2f; break;
			case 8: in.roadContact = false; break;
			case 9: in.grounded = false; break;
			case 10: in.sprint = true; break;
			case 11: in.speed = -5; break;
			case 12: in.speed = 0; break;
			case 13: in.speed = 13; break;
			case 14: in.ownsPose = false; break;
			case 15: in.throttle = std::numeric_limits<float>::quiet_NaN(); break;
			case 16: in.roll = std::numeric_limits<float>::infinity(); break;
		}
		for (unsigned frame = 0; frame < 2400; ++frame) {
			BicycleLife::Step(rider, in);
			assert(!rider.coast.playing && Gap(rider.coast.pose, {}) == 0);
		}
	}
	auto in = Coast();
	BicycleLife::State rider;
	for (unsigned frame = 0; frame < 6000 && !rider.coast.playing; ++frame) BicycleLife::Step(rider, in);
	assert(rider.coast.playing);
	for (unsigned frame = 0; frame < 45; ++frame) BicycleLife::Step(rider, in);
	assert(Gap(rider.coast.pose, {}) > .1f);
	in.steer = 1;
	BicycleLife::Step(rider, in);
	assert(rider.coast.playing && rider.coast.returning >= 0);
	in.steer = 0;
	for (unsigned frame = 0; frame < 30; ++frame) BicycleLife::Step(rider, in);
	assert(!rider.coast.playing && Gap(rider.coast.pose, {}) == 0);
	for (unsigned frame = 0; frame < 180; ++frame) {
		BicycleLife::Step(rider, in);
		assert(!rider.coast.playing);
	}
	while (!rider.coast.playing) BicycleLife::Step(rider, in);
	in.ownsPose = false;
	in.dt = 0;
	BicycleLife::Step(rider, in);
	assert(!rider.coast.playing && rider.coast.random == 0 && Gap(rider.coast.pose, {}) == 0);
}

static void Timing()
{
	std::vector<float> reference;
	for (int fps : {30, 60, 75, 144}) {
		State s;
		int starts = 0;
		float lastEnd = -100, peak = 0;
		for (int frame = 0; frame < fps * 180; ++frame) {
			bool before = s.playing;
			Step(s, 1.f / fps, true, true, 100);
			if (s.playing && !before) {
				++starts;
				float time = float(frame) / fps;
				assert(time > 7 && time - lastEnd > 11.9f);
				if (fps == 30) reference.push_back(time);
				else assert(std::fabs(time - reference[starts - 1]) < .22f);
			}
			if (!s.playing && before) lastEnd = float(frame) / fps;
			peak = std::max(peak, Gap(s.pose, {}));
		}
		assert(starts >= 6 && starts <= 10 && peak > 1);
		std::printf("coasting %d Hz: %d gestures in three minutes, peak elbow shift %.3f\n", fps, starts, peak);
	}
	State a, b;
	float separation = 0;
	for (unsigned frame = 0; frame < 6000; ++frame) {
		Step(a, 1.f / 60, true, true, 100);
		Step(b, 1.f / 60, true, true, 101);
		separation = std::max(separation, Gap(a.pose, b.pose));
	}
	assert(separation > .5f && a.strength != b.strength && a.rate != b.rate);
	State paused = a;
	for (float dt : {0.f, -.1f, .2f, std::numeric_limits<float>::quiet_NaN()}) {
		Step(a, dt, true, true, 100);
		assert(a.time == paused.time && a.wait == paused.wait && Gap(a.pose, paused.pose) == 0);
	}
}

static void Interruptions()
{
	for (auto gesture : {Gesture::Shoulder, Gesture::Grip}) {
		float duration = gesture == Gesture::Shoulder ? 3.6f : 2.8f;
		for (int part = 1; part < 20; ++part) {
			State s;
			s.random = 1;
			s.gesture = gesture;
			s.playing = true;
			s.time = duration * part / 20.f;
			s.pose = Sample(gesture, s.time / duration, false);
			Pose previous = s.pose;
			Step(s, .0001f, false, true, 100);
			Pose uninterrupted = Sample(gesture, s.time / duration, false);
			assert(Gap(s.pose, uninterrupted) < .000001f);
			for (unsigned frame = 0; frame < 60; ++frame) {
				Step(s, 1.f / 60, true, true, 100);
				assert(Gap(s.pose, previous) < .17f);
				previous = s.pose;
			}
			assert(!s.playing && Gap(s.pose, {}) == 0);
		}
	}
}

int main()
{
	Curves();
	Admission();
	Timing();
	Interruptions();
	std::puts("PASS authored curves, contact-sized motion, all admission gates, eased cancellation, no mid-gesture restart, rider variation and paused timing");
}
