#include "../drivables/HorseInertiaPolicy.h"
#include "../drivables/HorseLifePolicy.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <initializer_list>

static HorseInertiaPolicy::State Accelerate(float dt, float heading)
{
	HorseInertiaPolicy::State state;
	for (unsigned i = 0; i <= unsigned(std::round(2 / dt)); ++i) {
		float t = i * dt, distance = 150 * t * t;
		state.Step(distance * std::sin(heading), distance * std::cos(heading), heading, dt);
	}
	return state;
}
static float CanterRange(unsigned fps)
{
	HorseInertiaPolicy::CanterFlex flex;
	float dt = 1.f / fps;
	float low = 0, high = 0;
	for (unsigned i = 0; i < 3 * fps; ++i) {
		float angle = .36f + .17f * std::sin(i * dt * 11.31f);
		flex.Step(std::sin(angle), std::cos(angle), dt);
		if (!i) assert(flex.pitch == 0);
		if (i < fps) continue;
		low = std::fmin(low, flex.pitch);
		high = std::fmax(high, flex.pitch);
	}
	for (unsigned i = 0; i < 2 * fps; ++i) flex.Step(.5f, .8660254f, dt);
	assert(std::fabs(flex.pitch) < .0001f);
	flex.Step(std::numeric_limits<float>::quiet_NaN(), .9f, dt);
	assert(!flex.tracking && !flex.pitch);
	flex.Step(.6f, .8f, dt);
	assert(!flex.pitch);
	flex.Step(.4f, .9f, .2f);
	assert(!flex.tracking && !flex.pitch);
	return high - low;
}

static float ShiftRange(unsigned fps, bool trot, float speed, float turn)
{
	HorseInertiaPolicy::WeightShift shift;
	float dt = 1.f / fps;
	float low = 0, high = 0, start = 0;
	for (unsigned i = 0; i < 3 * fps; ++i) {
		float phase = float(i % fps) / fps;
		float previous = shift.roll;
		shift.Step(phase, speed, trot, turn, dt);
		if (i < fps) continue;
		if (i == fps) start = shift.roll;
		assert(std::fabs(shift.roll - previous) < .16f * dt);
		low = std::fmin(low, shift.roll);
		high = std::fmax(high, shift.roll);
	}
	assert(std::fabs(low + high) < .0003f);
	assert(!speed || start > 0);
	for (unsigned i = 0; i < fps / 2; ++i) shift.Step(-1, speed, trot, turn, dt);
	assert(shift.roll == 0);
	return high - low;
}

int main()
{
	float walk = ShiftRange(75, false, 94, 0);
	float trot = ShiftRange(75, true, 217, 0);
	assert(walk < .05f && walk > .03f && trot > .015f && trot < walk);
	assert(!ShiftRange(75, false, 0, 0));
	assert(ShiftRange(75, false, 20, 0) < walk / 2);
	assert(ShiftRange(75, false, 94, .055f) < walk / 2);
	for (unsigned fps : {30u, 60u, 144u}) assert(std::fabs(ShiftRange(fps, false, 94, 0) - walk) < .001f);
	float reference = CanterRange(75);
	assert(reference > .08f && reference < .15f);
	for (unsigned fps : {30u, 60u, 144u}) assert(std::fabs(CanterRange(fps) - reference) < .005f);
	auto coarse = Accelerate(1.f/30, 0), fine = Accelerate(1.f/144, 0), turned = Accelerate(1.f/60, 2);
	assert(coarse.pitch.angle > .06f && std::fabs(coarse.roll.angle) < .00001f);
	assert(std::fabs(coarse.pitch.angle-fine.pitch.angle) < .001f);
	assert(std::fabs(coarse.pitch.angle-turned.pitch.angle) < .001f);
	HorseInertiaPolicy::State turn, brake;
	for (unsigned i = 0; i < 360; ++i) {
		float t = i/60.f, angle = .5f*t;
		turn.Step(600*(1-std::cos(angle)),600*std::sin(angle),angle,1.f/60);
		brake.Step(0,600*t-50*t*t,0,1.f/60);
	}
	assert(turn.roll.angle < -.025f && std::fabs(turn.pitch.angle) < .006f);
	assert(brake.pitch.angle < -.02f);
	for (unsigned i = 0; i < 240; ++i) brake.Step(0,brake.y,0,1.f/60);
	assert(std::fabs(brake.pitch.angle) < .00001f && std::fabs(brake.pitch.velocity) < .00001f);
	fine.Step(100000,0,0,1.f/60); assert(!fine.samples && !fine.pitch.angle);
	coarse.Step(coarse.x,coarse.y,0,0); assert(!coarse.samples && !coarse.pitch.angle);
	turned.Step(0,0,0,.2f); assert(!turned.samples && !turned.pitch.angle);
	turn.Step(std::numeric_limits<float>::quiet_NaN(),0,0,.01f); assert(!turn.samples);
	HorseInertiaPolicy::Spring a,b;
	a.Step(.04f,1);
	for (unsigned i=0;i<120;++i) b.Step(.04f,1.f/120);
	assert(std::fabs(a.angle-b.angle)<.000001f && std::fabs(a.velocity-b.velocity)<.000001f);
	HorseLifePolicy::State life; life.balance=.8f; life.recovery=.7f;
	float weights[4]; life.Weights(true,weights,true);
	assert(weights[1]==0 && weights[2]==0 && std::fabs(weights[3]-.7f)<.00001f);
	life.Weights(false,weights,true); assert(weights[0]==1 && weights[3]==0);
	puts("horse inertia: measured acceleration/braking/turns, frame rates, exact spring, rest, invalid input and authored-balance suppression passed");
}
