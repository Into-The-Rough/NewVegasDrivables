#include "../drivables/HorsePetApproach.h"
#include <cassert>
#include <cstdio>
#include <algorithm>
#include <initializer_list>

int main()
{
	using namespace HorsePetApproach;
	//contact leaves room for the player's controller as well as visible meshes.
	for (int side = -300; side <= 300; side += 10) {
		for (int forward = -300; forward <= 300; forward += 10) {
			auto route = Plan(float(side), float(forward));
			assert(route.count >= 1 && route.count <= 3);
			auto feet = route.points[route.count - 1];
			assert(std::fabs(feet.side) == 42.5f);
			assert(feet.forward == 59);
			Point previous = { float(side), float(forward) };
			for (unsigned i = 0; i < route.count; ++i) {
				auto point = route.points[i];
				assert(point.side * route.sign > 0);
				//front/back travel must keep the clearance corridor beside the body.
				if (std::fabs(point.forward - previous.forward) > 1
					&& (previous.forward < 28 || previous.forward > 88))
					assert(std::fabs(point.side) >= kClearSide && std::fabs(previous.side) >= kClearSide);
				previous = point;
			}
		}
	}
	ReleaseGate gate;
	constexpr unsigned attack = 1u << 4, activate = 1u << 5, forward = 1;
	assert(!gate.Update(attack | activate));
	assert(!gate.Update(attack | activate));
	assert(gate.Update(attack | activate | forward) == forward);
	assert(!gate.Update(activate));
	assert(gate.Update(attack | activate) == attack);
	assert(!gate.Update(0));
	assert(gate.Update(activate) == activate);
	gate = {};
	assert(!gate.Update(activate));
	assert(!gate.Update(0));
	assert(gate.Update(activate) == activate);
	//native walk steps cross the old half-unit target in one frame.
	for (float rate : {30.f, 60.f, 144.f}) for (float speed : {70.f, 140.f, 280.f}) {
		float distance = 3.8f;
		for (unsigned i = 0; i < 200 && distance > kContactArrive; ++i) {
			float step = speed / rate;
			float applied = step * StepScale(step, StepBudget(distance));
			assert(applied > 0 && applied < distance);
			distance -= applied;
		}
		assert(distance > 0 && distance <= kContactArrive);
	}
	assert(StepScale(7, 0) == 0 && StepScale(2, 5) == 1);
	assert(StepBudget(NAN) == 0);
	Progress progress;
	for (unsigned i = 0; i < 100; ++i) assert(!progress.Blocked(20, .02f, false));
	bool blocked = false;
	for (unsigned i = 0; i < 100 && !blocked; ++i)
		blocked = progress.Blocked(i % 2 ? 3.8f : 2.8f, .02f, i % 3 == 0);
	assert(blocked);
	progress = {};
	for (unsigned i = 0; i < 100; ++i) assert(!progress.Blocked(50-i*.3f, .02f, true));
	std::puts("horse pet approach contact, route and input release contracts passed");
}
