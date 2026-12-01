#include "drivables/HorseSlope.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

static bool Near(float a, float b) { return std::fabs(a - b) < 0.0001f; }

int main()
{
	using namespace HorseSlope;
	for (float grade : { -0.95f, -0.8f, -0.2f, 0.0f, 0.2f, 0.8f, 0.95f }) {
		for (float scale : { 0.5f, 1.0f, 2.0f }) {
			for (float drop : { 0.0f, 40.0f, 90.0f }) {
				float floor = 200 - drop * scale;
				float rise = std::tan(grade) * kProbeHalfSpan * scale;
				Contact front{true, floor + rise, -std::sin(grade), std::cos(grade)};
				Contact centre{true, floor, -std::sin(grade), std::cos(grade)};
				Contact rear{true, floor - rise, -std::sin(grade), std::cos(grade)};
				auto pose = Solve(front, centre, rear, 200, scale);
				assert(pose.reason == kSupported && Near(pose.pitch, grade));
				assert(Near(pose.height, -drop * scale));
				//flat-authored sole points must lie on the sampled hill after the rigid transform.
				for (float footY : { -50.0f, 50.0f }) {
					float y = footY * scale * std::cos(pose.pitch);
					float z = 200 + pose.height + footY * scale * std::sin(pose.pitch);
					assert(Near(z, floor + y * std::tan(grade)));
				}
			}
		}
	}
	Contact front{true, 20, -0.37139f, 0.928477f}, rear{true, -20, -0.37139f, 0.928477f};
	Contact centre{true, 0, -0.37139f, 0.928477f};
	assert(Solve(front, centre, rear, 0, 1).pitch > 0);
	front.hit = false; assert(Solve(front, centre, rear, 0, 1).reason == kMissing); front.hit = true;
	centre.hit = false; assert(Solve(front, centre, rear, 0, 1).reason == kMissing); centre.hit = true;
	front.height = std::numeric_limits<float>::quiet_NaN(); assert(Solve(front, centre, rear, 0, 1).reason == kInvalid);
	front.height = 20; front.upNormal = 0; assert(Solve(front, centre, rear, 0, 1).reason == kSteep);
	front.upNormal = rear.upNormal = centre.upNormal = 1;
	front.forwardNormal = rear.forwardNormal = centre.forwardNormal = 0;
	assert(Solve(front, centre, rear, 0, 1).reason == kDiscontinuous);
	front.height = rear.height = 0; centre.height = -20;
	assert(Solve(front, centre, rear, 0, 1).reason == kDiscontinuous);
	front.height = rear.height = centre.height = 90;
	assert(Solve(front, centre, rear, 0, 1).reason == kRemote);
	front.height = rear.height = centre.height = -100;
	assert(Solve(front, centre, rear, 0, 1).reason == kRemote);
	assert(Solve(front, centre, rear, 0, std::numeric_limits<float>::infinity()).reason == kInvalid);
	//use the riding reducer's real output, including its repurposed jump/dodge slots.
	LivingMount::Params params{900, 100, 200, 90, 240, 180, 900, 800, 400, 350, 60,
		0.8f, 0.5f, 0.55f, 600, 550};
	unsigned gaitCount = 0;
	bool seen[256] = {};
	for (float speed : {-50.0f, 0.0f, 100.0f, 250.0f, 400.0f, 600.0f, 900.0f}) {
		for (float steer : {-1.0f, 0.0f, 1.0f}) {
			LivingMount::State moving{};
			moving.speed = speed;
			moving.yawRate = steer * 90;
			LivingMount::Input input{};
			input.forward = speed > 0 ? 1.0f : 0;
			input.reverse = speed < 0 ? 1.0f : 0;
			input.sprint = true;
			input.steer = steer;
			auto motion = LivingMount::Step(moving, params, input, 120, 0);
			assert(Locomotion(motion.animationGroup));
			if (!seen[motion.animationGroup]) { seen[motion.animationGroup] = true; ++gaitCount; }
		}
	}
	assert(gaitCount == 17);
	assert(Locomotion(LivingMount::kJumpLandGroup));
	assert(!Locomotion(LivingMount::kJumpStartGroup) && !Locomotion(LivingMount::kJumpLoopGroup));
	assert(!Locomotion(255) && !Locomotion(~0u));
	float settled = 0;
	for (int hz : { 30, 60, 144 }) {
		State state;
		int queries = 0;
		for (int frame = 0; frame < hz; ++frame) {
			if (ProbeDue(state, true, 1.0f / hz)) { ++queries; state.target = 0.2f; state.targetHeight = -40; }
			Step(state, true, 1.0f / hz);
			assert(state.pitch >= 0 && state.pitch <= 0.2f);
			assert(state.height <= 0 && state.height >= -40);
		}
		assert(queries <= 11);
		if (settled) assert(Near(state.pitch, settled));
		settled = state.pitch;
		float before = state.pitch;
		Step(state, true, std::numeric_limits<float>::quiet_NaN());
		assert(state.pitch == before);
		for (int frame = 0; frame < hz * 2; ++frame) {
			assert(!ProbeDue(state, false, 1.0f / hz));
			Step(state, false, 1.0f / hz);
			assert(state.pitch <= before); before = state.pitch;
		}
		assert(state.pitch == 0 && state.target == 0 && state.height == 0 && state.targetHeight == 0);
		assert(ProbeDue(state, true, 0));
	}
	std::puts("horse slope grade, support, cadence and release checks passed");
}
