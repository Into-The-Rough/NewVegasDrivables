#include "dynamics/BicycleGroundFit.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <random>
using namespace BicycleGroundFit;

static Wheel Front() { return {{43.029f, 0, 24.5f}, {0, 1, 0}, 24.5f, 3.322276f, 1}; }

static Wheel Rear() { return {{-43.029f, 0, 24.5f}, {0, 1, 0}, 24.5f, 2.406855f, 1}; }

static float Distance(Vector a, Vector b)
{
	Vector d = Sub(a, b);
	return std::sqrt(Dot(d, d));
}

int main()
{
	Wheel wheels[2] = {Front(), Rear()};
	int queries = 0;
	float front = 0, rear = 0;
	auto ground = [&](float x, float, float, float& z) {
		++queries;
		z = x > 0 ? front : rear;
		return true;
	};
	Fit flat = Solve(wheels, ground);
	assert(flat.valid && flat.pitch == 0 && flat.lift == 0);
	assert(queries <= 78);
	front = rear = 0.05f;
	auto shallow = Solve(wheels, ground);
	assert(shallow.valid && shallow.lift > 0 && shallow.after[0] >= 0);
	front = rear = 0;
	for (int lane = -1; lane <= 1; ++lane) {
		auto shoulder = [&](float x, float y, float, float& z) {
			bool raised = lane < 0 ? y < -1 : lane > 0 ? y > 1
													   : std::fabs(y) < 0.5f;
			z = x > 0 && raised ? 0.5f : 0;
			return true;
		};
		auto fit = Solve(wheels, shoulder);
		assert(fit.valid && fit.before[0] < -0.49f && fit.after[0] >= 0);
	}
	for (int side = 0; side < 3; ++side) {
		front = side != 1 ? 6 : 0;
		rear = side != 0 ? 6 : 0;
		queries = 0;
		auto fit = Solve(wheels, ground);
		assert(fit.valid && queries <= 156);
		assert(fit.after[0] >= 0 && fit.after[1] >= 0);
		assert(fit.after[0] < 0.2f && fit.after[1] < 0.2f);
		assert(std::fabs(Distance(Point(wheels[0].centre, fit), Point(wheels[1].centre, fit))
				   - Distance(wheels[0].centre, wheels[1].centre))
			< 0.001f);
		assert(side != 0 || fit.pitch > 0);
		assert(side != 1 || fit.pitch < 0);
	}
	front = rear = 0;
	for (float pitch : {-0.35f, -0.15f, 0.15f, 0.35f}) {
		Fit tilt;
		tilt.axis = {0, -1, 0};
		tilt.pitch = pitch;
		Wheel tilted[2] = {Front(), Rear()};
		for (auto& wheel : tilted) {
			wheel.centre = Rotate(wheel.centre, tilt);
			wheel.axis = Rotate(wheel.axis, tilt);
			wheel.centre.z -= 3;
		}
		auto slope = [&](float x, float, float, float& z) {
			z = x * std::tan(pitch);
			return true;
		};
		auto fit = Solve(tilted, slope);
		assert(fit.valid && fit.lift > 2.9f && fit.lift < 3.2f);
		assert(std::fabs(fit.pitch) < 0.001f);
	}
	//the original three rays stop short of this road lip
	auto lip = [](float x, float, float, float& z) {
		z = x >= -31.029f && x < -15 ? 6 : 0;
		return true;
	};
	auto edge = Solve(wheels, lip);
	assert(edge.valid && edge.before[1] < -1.3f && edge.after[1] >= 0);
	//independent dense circle check, including between probe points
	for (int w = 0; w < 2; ++w) {
		Vector centre = Point(wheels[w].centre, edge);
		float minimum = 100;
		for (int i = -10000; i <= 10000; ++i) {
			float x = wheels[w].radius * i / 10000.0f;
			float z;
			lip(centre.x + x, centre.y, centre.z, z);
			float gap = centre.z - std::sqrt(wheels[w].radius * wheels[w].radius - x * x) - z;
			if (gap < minimum) minimum = gap;
		}
		assert(minimum > -0.02f);
	}
	auto hole = [](float x, float, float, float& z) {
		z = 0;
		return x < 0;
	};
	assert(!Solve(wheels, hole).valid);
	//a buried wheel rises clear whatever the other does. the other is never lowered: resting on the road it
	//stays put, and the further it floats the more it is carried up level, fully from the pitch gap on
	float carried = -1;
	for (float gap : {0.0f, 1.0f, 2.0f, 3.0f, 3.99f, 4.01f, 10.0f}) {
		front = 2;
		rear = -gap;
		queries = 0;
		auto fit = Solve(wheels, ground);
		assert(fit.valid && fit.after[0] >= 0 && fit.after[0] < 0.2f);
		float lifted = Point(wheels[0].centre, fit).z - wheels[0].centre.z;
		assert(lifted > 2 + kSkin - 0.05f && lifted < 2 + 2 * kSkin + 0.05f);
		float rose = Point(wheels[1].centre, fit).z - wheels[1].centre.z;
		assert(rose > -0.05f && rose >= carried - 0.01f && rose < 2 + kSkin + 0.05f);
		//a tyre resting on the road takes the skin alone
		assert(gap > 0 || rose < kSkin + 0.05f);
		assert(gap < kPitchGap || (fit.pitch == 0 && std::fabs(rose - 2 - kSkin) < 0.001f && queries <= 78));
		carried = rose;
	}
	//burial past the visible road's reach is lifted level too, up to the bump stop limit
	front = 14;
	rear = 1;
	auto buried = Solve(wheels, ground);
	assert(buried.valid && buried.pitch == 0 && std::fabs(buried.lift - 14 - kSkin) < 0.001f);
	front = rear = 30;
	auto deep = Solve(wheels, ground);
	assert(deep.valid && deep.pitch == 0 && std::fabs(deep.lift - 30 - kSkin) < 0.01f);
	front = rear = 60;
	auto capped = Solve(wheels, ground);
	assert(capped.valid && capped.status == Fit::Status::Limited && capped.lift == 45.0f);
	//the pose is continuous in both clearances: a hundredth of a unit of ground never hops a wheel
	for (float fixed : {-6.0f, -1.0f, 0.0f, 0.04f, 2.0f, 9.0f}) {
		for (int swept = 0; swept < 2; ++swept) {
			Vector last[2] = {};
			bool have = false;
			for (float height = -14; height <= 14; height += 0.01f) {
				front = swept ? fixed : height;
				rear = swept ? height : fixed;
				auto fit = Solve(wheels, ground);
				assert(fit.valid);
				for (int w = 0; w < 2; ++w) {
					Vector at = Point(wheels[w].centre, fit);
					assert(!have || Distance(at, last[w]) < 0.2f);
					last[w] = at;
				}
				have = true;
			}
		}
	}
	front = rear = 0;
	Wheel invalid[2] = {Front(), Rear()};
	invalid[0].centre.z = std::numeric_limits<float>::quiet_NaN();
	assert(!Solve(invalid, ground).valid);
	invalid[0] = Front();
	invalid[0].axis = {0, 0, 1};
	assert(!Solve(invalid, ground).valid);
	std::mt19937 rng(101);
	std::uniform_real_distribution<float> height(-3, 8);
	for (int i = 0; i < 10000; ++i) {
		front = height(rng);
		rear = height(rng);
		auto fit = Solve(wheels, ground);
		assert(fit.valid);
		assert(std::fabs(fit.pitch) <= kMaxPitch && fit.lift <= kMaxLift);
		assert(fit.after[0] >= -0.101f && fit.after[1] >= -0.101f);
	}
	front = 6;
	rear = 0;
	for (int fps : {30, 60, 144}) {
		for (int frame = 0; frame < fps * 3; ++frame) {
			auto fit = Solve(wheels, ground);
			assert(fit.valid && fit.lift < 3.2f);
		}
	}
	//drawn fit, as the presentation runs it: tyres clear at the drawn pitch and lift every frame, the drawn pitch never jumps
	float asked = 0;
	auto present = [&](float& pitch, float& lift, bool& shown, float dt) {
		bool fresh = !shown;
		auto fit = Solve(wheels, ground, [&](float target, float halfBase) {
			asked = target;
			return fresh ? target : Eased(pitch, target, halfBase, dt);
		});
		if (fit.valid) {
			Settle(fit, lift, fresh, dt);
			pitch = fit.pitch;
			shown = true;
		}
		return fit;
	};
	auto drawnClear = [&](const Fit& fit) {
		for (int i = 0; i < 2; ++i) {
			Wheel moved = wheels[i];
			moved.centre = Point(moved.centre, fit);
			moved.axis = Rotate(moved.axis, fit);
			float clearance;
			assert(Clearance(moved, ground, clearance, true) && clearance >= -0.002f);
		}
	};
	{
		float pitch = 0, lift = 0;
		bool shown = false;
		front = 6;
		rear = 0;
		auto fit = present(pitch, lift, shown, 1.0f / 72);
		assert(shown && fit.pitch == asked && fit.lift > 2.9f);
		float before = fit.lift, beforePitch = fit.pitch;
		//the road falls away under the front tyre: the frame settles back and its pitch eases out over several frames
		front = 0;
		fit = present(pitch, lift, shown, 1.0f / 72);
		assert(asked == 0 && fit.lift < before && fit.lift > 0.5f * before && fit.pitch < beforePitch && fit.pitch > 0.5f * beforePitch);
		drawnClear(fit);
		for (int frame = 0; frame < 144; ++frame) {
			float last = fit.lift;
			fit = present(pitch, lift, shown, 1.0f / 72);
			assert(fit.lift <= last + 0.0001f);
			drawnClear(fit);
		}
		assert(fit.status == Fit::Status::Clear && fit.lift < 0.01f && fit.pitch == 0);
		//a buried tyre is lifted clear on its first frame
		front = 6;
		fit = present(pitch, lift, shown, 1.0f / 72);
		drawnClear(fit);
		assert(fit.lift > 1.0f && std::fabs(fit.pitch) < std::fabs(asked));
	}
	{
		std::mt19937 rng(7);
		std::uniform_real_distribution<float> height(-1.0f, 8.0f);
		std::uniform_int_distribution<int> step(0, 9);
		float pitch = 0, lift = 0;
		bool shown = false;
		int eased = 0;
		for (int frame = 0; frame < 4000; ++frame) {
			if (!step(rng)) front = height(rng);
			if (!step(rng)) rear = height(rng);
			float last = pitch;
			queries = 0;
			auto fit = present(pitch, lift, shown, 1.0f / 60);
			assert(fit.valid && queries <= 156);
			drawnClear(fit);
			assert(!frame || std::fabs(fit.pitch - last) <= std::fabs(asked - last) + 0.0001f);
			eased += fit.pitch != asked;
		}
		assert(eased > 0);
	}
	{
		float settled[3];
		int rates[3] = {30, 60, 144};
		for (int r = 0; r < 3; ++r) {
			float pitch = 0, lift = 0;
			bool shown = false;
			front = 6;
			rear = 0;
			present(pitch, lift, shown, 1.0f / rates[r]);
			front = 0;
			for (int frame = 0; frame < rates[r] / 10; ++frame) present(pitch, lift, shown, 1.0f / rates[r]);
			settled[r] = pitch;
		}
		assert(std::fabs(settled[2]) > 0.01f && std::fabs(settled[0] - settled[2]) < 0.004f && std::fabs(settled[1] - settled[2]) < 0.004f);
		float pitch = std::nanf(""), lift = 1;
		bool shown = true;
		front = 6;
		auto fit = present(pitch, lift, shown, 1.0f / 60);
		assert(fit.valid && fit.pitch == asked && std::isfinite(lift));
		drawnClear(fit);
	}
	std::puts("PASS bicycle rigid fit: front/rear/both, slopes, lip dense check, floating and buried wheels, continuity across clearances, invalid geometry, 10000 profiles, 30/60/144 Hz, query budget, drawn fit clear every frame, eased pitch, gentle settle, rate-independent");
}
