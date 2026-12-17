#include "../drivables/LivingMount.h"

#include <cassert>
#include <cstdio>
#include <initializer_list>

static LivingMount::Params Params()
{
	return { 708.75f, 91.875f, 183.75f, 60, 216.7685f, 140,
		708.75f, 620, 336, 260, 84.375f, 0.8f, 0.5f, 0.55f, 507.2f, 420 };
}

struct StopResult
{
	float seconds = 0;
	float distance = 0;
};

static StopResult Stop(float speed, LivingMount::Input input, int fps)
{
	auto params = Params();
	LivingMount::State state = { speed, 0, true, true, true, 0, 0, true };
	StopResult result;
	float dt = 1.0f / fps;
	for (int frame = 0; state.speed > 0 && frame < fps * 10; ++frame) {
		float before = state.speed;
		auto out = LivingMount::Step(state, params, input, 91.875f, dt);
		assert(std::isfinite(state.speed) && state.speed >= 0 && state.speed <= before);
		result.seconds += dt;
		result.distance += state.speed * dt;
		if (state.speed == 0) {
			assert(out.animationGroup == LivingMount::kIdleGroup && out.animationFrequency == 1);
			assert(!state.running && !state.cantering && !state.galloping && !state.sprinting);
		}
	}
	assert(state.speed == 0);
	return result;
}

int main()
{
	auto params = Params();
	float previousRate = params.turnRateDegrees;
	for (float speed : { 1.0f, 91.875f, 140.0f, 216.7685f, 260.0f, 336.0f, 420.0f, 507.2f, 620.0f, 708.75f }) {
		LivingMount::Input steer = { 0, 0, 0, 1, false, true };
		LivingMount::State baseline = { speed };
		for (int frame = 0; frame < 120; ++frame)
			LivingMount::Step(baseline, params, steer, 91.875f, 1.0f / 60);
		assert(baseline.yawRate <= previousRate && baseline.yawRate > 0);
		previousRate = baseline.yawRate;
		for (bool boost : { false, true }) {
			for (bool gait : { false, true }) {
				LivingMount::State variant = { speed, 0, gait, gait, gait, 0, 0, gait };
				steer.sprint = boost;
				for (int frame = 0; frame < 120; ++frame)
					LivingMount::Step(variant, params, steer, 91.875f, 1.0f / 60);
				assert(std::fabs(variant.yawRate - baseline.yawRate) < 0.0001f);
				assert(std::fabs(variant.heading - baseline.heading) < 0.0001f);
			}
		}
	}
	for (bool boost : { false, true }) {
		LivingMount::State state = { params.runAnimationSpeed };
		LivingMount::Input input = { params.runAnimationSpeed / (boost ? params.topSpeed : params.runAnimationSpeed), 0, 0, 1, boost };
		for (int frame = 0; frame < 600; ++frame)
			LivingMount::Step(state, params, input, 91.875f, 1.0f / 60);
		assert(std::fabs(state.yawRate - 51.742f) < 0.001f);
		std::printf("constant-speed turn: sprint=%d speed=%.3f yaw=%.3f deg/s\n", boost, state.speed, state.yawRate);
		float before = state.yawRate;
		input.sprint = !boost;
		input.forward = params.runAnimationSpeed / (input.sprint ? params.topSpeed : params.runAnimationSpeed);
		LivingMount::Step(state, params, input, 91.875f, 1.0f / 60);
		assert(std::fabs(state.yawRate - before) < 0.0001f);
	}

	LivingMount::Input release = {};
	LivingMount::Input brake = { 0, 0, 1 };
	LivingMount::Input halfBrake = { 0, 0, 0.5f };
	LivingMount::Input back = { 0, 1 };
	float previousTime = 0;
	for (int fps : { 30, 60, 120, 144 }) {
		auto gentle = Stop(params.topSpeed, release, fps);
		auto half = Stop(params.topSpeed, halfBrake, fps);
		auto firm = Stop(params.topSpeed, brake, fps);
		auto reverse = Stop(params.topSpeed, back, fps);
		assert(firm.seconds < half.seconds && half.seconds < gentle.seconds);
		assert(firm.distance < half.distance && half.distance < gentle.distance);
		assert(gentle.seconds > 4.6f && gentle.seconds < 5.3f);
		assert(firm.seconds > 1.05f && firm.seconds < 1.35f);
		assert(reverse.seconds == firm.seconds && reverse.distance == firm.distance);
		if (previousTime) assert(std::fabs(gentle.seconds - previousTime) < 1.0f / 30);
		previousTime = gentle.seconds;
		std::printf("%d fps: release %.3fs %.1fu, half brake %.3fs %.1fu, brake/reverse %.3fs %.1fu\n",
			fps, gentle.seconds, gentle.distance, half.seconds, half.distance, firm.seconds, firm.distance);
	}
	for (float speed : { 0.1f, 20.0f, 91.875f, 708.75f }) {
		LivingMount::State state = { speed };
		LivingMount::Step(state, params, back, 91.875f, 10);
		assert(state.speed == 0);
		LivingMount::Step(state, params, back, 91.875f, 0.01f);
		assert(state.speed < 0);
		LivingMount::Input forward = { 1 };
		LivingMount::Step(state, params, forward, 91.875f, 10);
		assert(state.speed == 0);
		LivingMount::Step(state, params, forward, 91.875f, 0.01f);
		assert(state.speed > 0);
	}
	LivingMount::State momentum = { 400, 0, true, false, true };
	LivingMount::Input paired = { 0, 0, 1, 0, false, true };
	LivingMount::Step(momentum, params, paired, 91.875f, 1);
	assert(momentum.speed == 400 && momentum.cantering);
	assert(LivingMount::RelaxedStop(release, 0));
	assert(!LivingMount::RelaxedStop(brake, 0) && !LivingMount::RelaxedStop(back, 0));
	assert(!LivingMount::RelaxedStop({ 1 }, 0));
	assert(!LivingMount::RelaxedStop({ 0, 0, 0, 1 }, 0));
	assert(!LivingMount::RelaxedStop(release, 10));
	std::puts("handling: speed-only steering, analogue braking, gait release, reversal and paired momentum PASS");
}
