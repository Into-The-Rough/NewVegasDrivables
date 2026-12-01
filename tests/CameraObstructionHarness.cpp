#include "../camera/CameraObstructionPolicy.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace Drivables::CameraObstructionPolicy;

struct World {
	float roof = 10000;
	bool wall = false, closed = false;
	unsigned points = 0, paths = 0;

	bool ClearPoint(Point point)
	{
		++points;
		return !closed && point.z + 10 < roof && (!wall || point.y < -400);
	}

	bool ClearPath(Point from, Point to)
	{
		++paths;
		return ClearPoint(from) && ClearPoint(to);
	}
};

static void TestFallback()
{
	State state;
	World world;
	Point anchor{}, result{};
	Remember(state, 1, 1, anchor, {0, -596, 0}, false);
	for (unsigned frame = 2; frame < 200; ++frame) {
		anchor.x += 3;
		assert(Fallback(state, 1, anchor, {anchor.x, -596, 0}, 10, world, result));
		assert(Length(result - Point{anchor.x, -596, 0}) < .001f);
		Remember(state, 1, frame, anchor, result, true);
	}
	assert(world.paths == 198);
	world.closed = true;
	unsigned before = world.points;
	assert(!Fallback(state, 1, anchor, {anchor.x, -596, 0}, 10, world, result));
	assert(world.points - before == 7);
	world.closed = false;
	world.wall = true;
	state.position.y = -100;
	assert(!Fallback(state, 1, anchor, {anchor.x, -596, 0}, 10, world, result));
	assert(!Current(state, 2, anchor));
	assert(!Current(state, 1, {anchor.x + 1001, 0, 0}));
}

static void TestRoofAndRecovery()
{
	World world;
	world.roof = 100;
	State state;
	Point result;
	assert(Fallback(state, 1, {}, {0, -400, 120}, 10, world, result));
	assert(result.z == 80);
	for (unsigned hz : {30u, 60u, 75u, 144u}) {
		state = {};
		world.roof = 10000;
		Remember(state, 1, 1, {}, {0, -400, 0}, true);
		float dt = 1.0f / hz;
		for (unsigned frame = 2; frame < hz * 2; ++frame) {
			Point old = state.position;
			result = Recover(state, 1, frame, dt, {}, {0, -596, 0}, world);
			assert(Length(result - old) <= 180 * dt + .001f);
			if ((frame - 1) * dt < .15f) assert(Length(result - old) == 0);
			Remember(state, 1, frame, {}, result, false);
			Point duplicate = Recover(state, 1, frame, dt, {}, {0, -596, 0}, world);
			assert(Length(duplicate - result) < .001f);
		}
		assert(Length(result - Point{0, -596, 0}) < .001f);
	}
}

static void TestNativeRetraction()
{
	namespace Clearance = Drivables::DrivingCameraClearancePolicy;
	Clearance::State state;
	Clearance::Advance(state, 1, 1, .013333f, 596, 596, true, false);
	state = {1, 2, 5, 0, true, true};
	assert(Clearance::Advance(state, 1, 3, .013333f, 596, 413, true, true) == 5);
	for (unsigned frame = 4; frame < 15; ++frame)
		assert(Clearance::Advance(state, 1, frame, .013333f, 596, 596, true, false) == 5);
	float recovered = Clearance::Advance(state, 1, 15, .013333f, 596, 596, true, false);
	assert(recovered > 5 && recovered <= 7.401f);
}

static void TestAim()
{
	for (unsigned hz : {30u, 60u, 75u, 144u}) {
		AimState state;
		Point forward{0, 1, 0};
		Aim(state, 1, 1, 1.0f / hz, forward, forward);
		for (unsigned frame = 2; frame < hz; ++frame) {
			float oldYaw = state.yaw, oldPitch = state.pitch;
			Point target = frame % 2 ? Point{0, -1, -.1f} : Point{0, .01f, -1};
			Point direction = Aim(state, 1, frame, 1.0f / hz, forward, target);
			assert(std::fabs(Wrap(state.yaw - oldYaw)) <= 1.570797f / hz + .00001f);
			assert(std::fabs(state.pitch - oldPitch) <= 1.570797f / hz + .00001f);
			assert(std::fabs(Length(direction) - 1) < .0001f);
			Point duplicate = Aim(state, 1, frame, 1.0f / hz, forward, target);
			assert(Length(duplicate - direction) < .0001f);
		}
		state = {};
		Aim(state, 1, 1, .01f, forward, forward);
		Point mouseTurn = Aim(state, 1, 2, .01f, {1, 0, 0}, {1, 0, 0});
		assert(Length(mouseTurn - Point{1, 0, 0}) < .0001f);
		state.pitch = 1;
		Point vertical = Aim(state, 1, 3, .01f, {0, .1f, 1}, {0, .1f, 1});
		assert(vertical.y > 0);
	}
}

int main()
{
	TestFallback();
	TestRoofAndRecovery();
	TestNativeRetraction();
	TestAim();
	std::puts("PASS camera obstruction: current-world clearance, moving anchor, roof fallback, bounded search, recovery, owner reset and stable aim");
}
