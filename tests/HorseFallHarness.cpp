#include "drivables/HorseFall.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

using namespace HorseFall;
static bool Near(float a, float b) { return std::fabs(a-b) < 0.001f; }
static Sample Airborne(float speed)
{
	Sample s;
	s.controller = 1; s.proxy = 2; s.cell = 3; s.ref = 4; s.epoch = 5;
	s.state = 2; s.support = 0; s.velocity = {0, 10, -speed};
	s.normal = {0, 0, 1}; s.gravity = 1; s.valid = s.continuous = true;
	return s;
}
static void CheckFlight(float hz)
{
	float dt = 1/hz;
	for (float launch : {0.0f, 5.0f, 20.0f}) {
		auto before = Airborne(-launch);
		bool qualified = false;
		for (unsigned i = 1; i < unsigned(5*hz); ++i) {
			float t = i*dt;
			auto after = before;
			after.position.z = launch*t - 0.5f*9.81f*t*t;
			after.velocity.z = launch - 9.81f*t;
			after.flight = TrackFlight(before, after, dt);
			if (after.flight.falling) {
				assert(t >= 0.6f && after.velocity.z <= -5);
				if (launch == 20) {
					assert(after.position.z > 0 && after.flight.descentSeconds >= 1);
				} else assert(after.position.z <= -3);
				qualified = true;
				break;
			}
			//the logged 5 m/s jump landed after 1.26s, before a genuine fall.
			if (launch == 5 && t >= 1.26f) break;
			before = after;
		}
		assert(qualified == (launch != 5));
	}
	auto before = Airborne(5), after = before;
	before.flight = {10, 10, 5, 0.59f-dt, true, false, 0.1f};
	after.position.z = 5;
	before.position.z = 5;
	assert(!TrackFlight(before, after, dt).falling);
	before.flight.seconds = 0.6f;
	assert(TrackFlight(before, after, dt).falling);
	after.velocity.z = -4.99f;
	assert(!TrackFlight(before, after, dt).falling);
	after.velocity.z = -5; after.position.z = 7.01f; before.position.z = 7.01f;
	assert(!TrackFlight(before, after, dt).falling);
	after.position.z = before.position.z = 7;
	assert(TrackFlight(before, after, dt).falling);
	after.position.z = before.position.z = 15;
	before.flight.descentSeconds = 1;
	assert(TrackFlight(before, after, dt).falling);
	after.velocity.z = 1;
	auto rising = TrackFlight(before, after, dt);
	assert(!rising.falling && rising.descentSeconds == 0);
	after.supported = true;
	assert(!TrackFlight(before, after, dt).active);

	Presentation presentation;
	before = Airborne(7);
	Flight flight{0, 0, 4, 1.2f, true, true, 0.8f};
	unsigned queries = 0;
	auto soon = [&]() { ++queries; return kSoon; };
	for (unsigned i = 0; i < unsigned(hz); ++i) {
		flight.seconds += dt;
		assert(!PresentFall(presentation, before, flight, dt, soon));
	}
	assert(queries >= 15 && queries <= 21);
	for (unsigned i = 0; i < unsigned(hz); ++i) {
		flight.seconds += dt;
		PresentFall(presentation, before, flight, dt, [&]() { ++queries; return kClear; });
	}
	assert(presentation.falling);
	unsigned previousQueries = queries;
	flight.falling = false;
	assert(PresentFall(presentation, before, flight, dt, soon));
	assert(queries == previousQueries);
	before.supported = true;
	assert(!PresentFall(presentation, before, flight, dt, soon));
	before.supported = false;
	flight.falling = true;
	assert(!PresentFall(presentation, before, flight, dt, []() { return kUnknown; }));
	//the lookahead owns only animation entry; a near-ground hard impact still crashes.
	presentation = {};
	before = Airborne(14);
	assert(!PresentFall(presentation, before, flight, dt, soon));
	after = before;
	after.state = kOnGround; after.supported = after.landed = true;
	after.flight = flight;
	assert(Landing(before, after, dt).severity == kCrash);
	assert(Near(RiderDamage(Landing(before, after, dt).speed), 84.375f));
	assert(!PresentFall(presentation, before, flight, 0.25f, soon));
	assert(!presentation.previous.valid);
	assert(PresentFall(presentation, before, flight, dt, []() { return kClear; }));
	before.cell++;
	assert(!PresentFall(presentation, before, flight, dt, []() { return kUnknown; }));
}
int main()
{
	for (float vertical : {-4.f, -3.f, -1.f, 0.f, 1.f, 2.f, 5.f}) {
		for (bool nearGround : {false, true}) {
			for (float recovery : {0.f, 1.f}) {
				auto sample = Airborne(-vertical);
				LivingMount::State state{};
				state.yawRate = 30;
				LivingMount::Input command{1, 0, 1, .5f, true, false};
				Control(state, command, sample, true, recovery, 140, 900, nearGround);
				bool assisted = nearGround && recovery == 0 && vertical >= -3 && vertical <= 1;
				assert(command.coast && !command.forward && !command.reverse && !command.brake && !command.sprint);
				assert(command.steer == (assisted ? .5f : 0));
				assert(state.yawRate == (assisted ? 30 : 0));
				assert(Near(state.speed, 700));
				assert(sample.velocity.z == vertical);
			}
		}
	}
	Impact shallow;
	shallow.heavy = true;
	Flight shallowFlight{0, 0, 1.93f, 0.62f, true, false};
	assert(!WantsLandingPresentation(shallow, shallowFlight));
	shallowFlight.falling = true;
	assert(WantsLandingPresentation(shallow, shallowFlight));
	//native in-air update can publish landing before the proxy velocity changes.
	for (float speed : {7.44f, 7.99f, 8.0f, 10.99f, 11.0f, 14.0f}) {
		auto before = Airborne(speed), after = before;
		after.state = 0; after.supported = after.landed = true;
		assert(Landing(before, after, 1/60.0f).severity == (speed >= 11 ? kCrash : speed >= 8 ? kStumble : kClean));
		assert(Near(Landing(before, after, 1/60.0f).speed, speed));
	}
	for (float hz : {30.0f, 60.0f, 144.0f}) {
		CheckFlight(hz);
		float dt = 1/hz;
		//the same six-metre airborne drop can meet flat ground hard or meet a
		//descending surface tangentially. height must respect that contact contract.
		{
			auto a = Airborne(6), b = a;
			b.state = kOnGround; b.supported = b.landed = true;
			b.flight = {0, 0, 6, 1.2f, true, true};
			auto impact = Landing(a, b, dt);
			assert(impact.speed == 6 && impact.severity == kClean);
			b.flight.drop = 3;
			assert(Landing(a, b, dt).severity == kClean);
			b.flight.drop = 1;
			assert(Landing(a, b, dt).severity == kClean && Landing(a, b, dt).heavy);
			b.flight.drop = 6;
			b.normal = {0, 0.4472136f, 0.8944272f};
			assert(Landing(a, b, dt).severity == kClean);
			b.normal = {0, 0, 1}; b.surfaceVelocity = a.velocity;
			assert(Landing(a, b, dt).severity == kClean);
			b.surfaceVelocity = {}; b.landed = false;
			assert(Landing(a, b, dt).severity == kClean);
			b.landed = true; b.flight.active = false;
			assert(Landing(a, b, dt).severity == kClean);
			b.flight.active = true; a.continuous = false;
			assert(Landing(a, b, dt).severity == kClean);
		}
		for (float speed : {2.0f, 4.0f, 6.0f, 8.0f, 10.0f, 12.0f, 20.0f}) {
			auto before = Airborne(speed), after = before;
			after.state = 0; after.support = 2; after.supported = true; after.velocity.z = 0;
			after.position = {0, 10*dt, -speed*dt};
			auto impact = Landing(before, after, dt);
			assert(impact.severity == (speed >= 11 ? kCrash : speed >= 8 ? kStumble : kClean));
			assert(Near(impact.speed, speed));
			//native collision response may precede the supported-state publication.
			after.state = 2; after.support = 0; after.supported = false;
			assert(Landing(before, after, dt).severity == impact.severity);
		}
		//a half-second ordinary fall builds gravity, never a collision impulse.
		auto falling = Airborne(0);
		for (int frame = 0; frame < hz/2; ++frame) {
			auto after = falling;
			after.velocity.z -= 9.81f*dt;
			after.position.y += 10*dt;
			after.position.z += after.velocity.z*dt;
			assert(Landing(falling, after, dt).severity == kClean);
			falling = after;
		}
		for (float angle : {0.0f, 0.3f, 0.6f, 0.9f}) {
			auto before = Airborne(0), after = before;
			before.velocity = {0, 18*std::cos(angle), -18*std::sin(angle)};
			after.velocity = before.velocity;
			after.normal = {0, std::sin(angle), std::cos(angle)};
			after.velocity.y += after.normal.y * 2.5f;
			after.velocity.z += after.normal.z * 2.5f;
			after.state = 0; after.support = 2;
			assert(Landing(before, after, dt).severity == kClean);
			//native landing uses closing speed against the slope, even with stale velocity.
			after.velocity = before.velocity; after.supported = after.landed = true;
			assert(Landing(before, after, dt).severity == kClean);
			assert(Landing(before, after, dt).landing);
			after.surfaceVelocity = before.velocity;
			assert(Near(Landing(before, after, dt).speed, 0));
			//add a real impact perpendicular to that same slope.
			after.surfaceVelocity = {};
			before.velocity.y -= 14 * after.normal.y;
			before.velocity.z -= 14 * after.normal.z;
			after.velocity = before.velocity;
			assert(Landing(before, after, dt).severity == kCrash);
			assert(Near(Landing(before, after, dt).speed, 14));
		}
		auto ground = Airborne(4), air = ground;
		ground.state = 0; ground.support = 2;
		air.velocity.z = -9.81f*dt;
		assert(Near(RestoredDescent(ground, air, dt, false), -4 - 9.81f*dt));
		assert(Near(RestoredDescent(ground, air, dt, true), air.velocity.z));
		air.velocity.z = -4 - 9.81f*dt;
		assert(Near(RestoredDescent(ground, air, dt, false), air.velocity.z));
		air.velocity.z = 7;
		assert(Near(RestoredDescent(ground, air, dt, false), 7));
		air.velocity.z = -0.1f; air.gravity = 0;
		assert(Near(RestoredDescent(ground, air, dt, false), -0.1f));
		LivingMount::Params params{900,100,200,90,240,180,900,800,400,350,60,0.8f,0.5f,0.55f,600,550};
		LivingMount::State state{}; state.speed = 840; state.yawRate = 90;
		auto sample = Airborne(3); sample.velocity.y = 12;
		for (int frame = 0; frame < hz; ++frame) {
			LivingMount::Input input{1,1,1,1,true,false,90};
			Control(state, input, sample, true, 0, 150, params.topSpeed);
			LivingMount::Step(state, params, input, 150, dt);
			assert(Near(state.speed, 840) && Near(state.heading, 0) && Near(state.yawRate, 0));
		}
		sample.state = 0; sample.support = 2; sample.velocity.y = 3;
		LivingMount::Input input{1,0,0,0,true,false,0};
		Control(state, input, sample, true, 0, 150, params.topSpeed);
		assert(Near(state.speed, 210));
		Control(state, input, sample, false, 1, 150, params.topSpeed);
		LivingMount::Step(state, params, input, 150, dt);
		assert(state.speed <= 150 && !state.sprinting);
		//a rejected airborne reading cannot restore throttle or preserve a runaway command.
		sample.state = 2; sample.valid = false; state.speed = 5253.3f;
		input = {1,1,1,1,true,false,90};
		Control(state, input, sample, true, 0, 150, params.topSpeed);
		assert(state.speed == 0 && input.coast && !input.sprint && !input.forward && !input.steer);
		//landing, pause and save recovery cannot feed overspeed back into ground movement.
		sample.state = 0; state.speed = 5253.3f;
		Control(state, input, sample, false, 0, 150, params.topSpeed);
		assert(state.speed == params.topSpeed);
		state.speed = std::numeric_limits<float>::quiet_NaN();
		Control(state, input, sample, false, 0, 150, params.topSpeed);
		assert(state.speed == 0);
	}
	auto before = Airborne(14), after = before;
	after.state = 0; after.support = 2; after.velocity.z = 0;
	for (float dt : {0.0f, -0.1f, 0.25f, std::numeric_limits<float>::quiet_NaN()})
		assert(Landing(before, after, dt).severity == kClean);
	for (int change = 0; change < 7; ++change) {
		auto bad = after;
		switch (change) {
		case 0: bad.controller++; break;
		case 1: bad.proxy++; break;
		case 2: bad.cell++; break;
		case 3: bad.epoch++; break;
		case 4: bad.valid = false; break;
		case 5: bad.position.z = 100; break;
		case 6: bad.state = 3; break;
		}
		before.flight = {0, 0, 6, 1.2f, true, true};
		assert(!TrackFlight(before, bad, 1/60.0f).active);
		assert(Landing(before, bad, 1/60.0f).severity == kClean);
	}
	before.continuous = false;
	assert(Landing(before, after, 1/60.0f).severity == kClean);
	before = Airborne(14); after.velocity.z = -8; after.surfaceVelocity.z = -8;
	after.supported = true;
	assert(Landing(before, after, 1/60.0f).severity == kClean);
	before = Airborne(4); before.velocity.x = 14; before.velocity.y = 0;
	after = before; after.velocity.x = 0; after.velocity.z -= 0.16f;
	assert(Landing(before, after, 1/60.0f).severity == kCrash);
	before.velocity.x = 7;
	assert(Landing(before, after, 1/60.0f).severity == kClean);
	assert(RiderDamage(20) > RiderDamage(12) && RiderDamage(4) == 0);
	before = Airborne(14); after = before;
	before.state = kJumping; after.velocity.z = 3;
	assert(Landing(before, after, 1/60.0f).severity == kClean);
	before.state = kInAir; after.state = kJumping;
	assert(Landing(before, after, 1/60.0f).severity == kClean);
	//fake support and a retained landing flag cannot invent a new contact.
	after = before; after.state = kOnGround;
	assert(!Landing(before, after, 1/60.0f).landing);
	after.landed = true;
	assert(!Landing(before, after, 1/60.0f).landing);
	after.supported = true; after.normal = {};
	assert(Landing(before, after, 1/60.0f).severity == kClean);
	after.normal = {0,0,1}; before.state = kOnGround;
	assert(Landing(before, after, 1/60.0f).severity == kClean);
	std::puts("horse fall policy: trajectories, slope tangents, impacts, controls and discontinuities passed");
}
