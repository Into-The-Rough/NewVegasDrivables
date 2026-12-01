#include "drivables/MountSwimPolicy.h"
#include "drivables/HorseStamina.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

int main()
{
	using namespace Drivables;
	LivingMount::Params params{708.75f, 91.875f, 183.75f, 45, 216.7685f, 140,
		708.75f, 620, 336, 260, 84.375f};
	for (unsigned hz : {30u, 60u, 144u}) {
		for (float initial : {-700.f, 0.f, 705.6875f}) {
			for (unsigned mode = 0; mode < 5; ++mode) {
				LivingMount::State state{};
				state.speed = initial;
				state.heading = 0.73f;
				state.running = state.cantering = state.galloping = state.sprinting = true;
				LivingMount::Input command{};
				command.forward = mode < 2 ? 1.f : 0;
				command.sprint = mode == 1;
				command.coast = mode == 2;
				command.reverse = mode == 3 ? 1.f : 0;
				command.brake = mode == 4 ? 1.f : 0;
				for (unsigned i = 0; i < 5 * hz; ++i) {
					auto out = MountSwimPolicy::Step(state, params, command, 120, 1.5f, 1.f / hz);
					assert(state.speed <= (command.sprint ? 180.001f : 120.001f));
					assert(state.speed >= -60.001f);
					assert(std::fabs(std::hypot(out.worldX, out.worldY) - std::fabs(state.speed)) < 0.001f);
					assert(!state.running && !state.cantering && !state.galloping && !state.sprinting);
					assert(out.animationGroup == LivingMount::kIdleGroup && out.animationFrequency == 1);
				}
				command.sprint = false;
				auto out = MountSwimPolicy::Step(state, params, command, 120, 1.5f, 1.f / hz);
				assert(state.speed <= 120 && std::hypot(out.worldX, out.worldY) <= 120.001f);
			}
		}
		HorseStamina::State stamina;
		HorseStamina::Begin(stamina, 100, 100);
		HorseStamina::Input input;
		input.current = input.maximum = 100;
		input.speed = 180;
		input.normalTop = 120;
		input.sprintTop = 180;
		input.forward = 1;
		input.sprintRequested = input.swimming = input.swimSprint = true;
		input.grounded = false;
		input.swimDrain = 0.03f;
		input.dt = 1.f / hz;
		for (unsigned i = 0; i < 10 * hz; ++i) {
			auto out = HorseStamina::Step(stamina, {}, input);
			input.current = out.current;
		}
		assert(std::fabs(input.current - 70) < 0.05f);
		for (unsigned i = 0; i < 30 * hz; ++i) {
			auto out = HorseStamina::Step(stamina, {}, input);
			input.current = out.current;
		}
		assert(stamina.exhausted && input.current == 0);
		input.speed = 120;
		input.sprintRequested = false;
		auto out = HorseStamina::Step(stamina, {}, input);
		assert(out.current == 0 && !out.sprintAllowed);
		input.swimming = false;
		input.grounded = true;
		input.speed = 0;
		for (unsigned i = 0; i < 10 * hz; ++i) {
			out = HorseStamina::Step(stamina, {}, input);
			input.current = out.current;
		}
		assert(!stamina.exhausted && out.current > 25);
	}
	assert(MountSwimPolicy::Speed(std::numeric_limits<float>::quiet_NaN()) == 120);
	assert(MountSwimPolicy::Multiplier(20) == 2);
	std::puts("swim policy: displacement caps, coast, reverse, entry, exhaustion, rates and recovery passed");
}
