#pragma once
#include "../dynamics/PlaneDynamics.h"
#include "../dynamics/PlaneArcade.h"
#include "../dynamics/PlaneNavigation.h"
#include "../dynamics/PlaneTakeoff.h"
#include "../dynamics/PlaneAim.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace PlaneDynamics;
struct Sim {
	struct Surface {
		float height = 0;
		Vec normal = {0, 0, 1};
	};
	Surface (*surface)(Vec) = nullptr;
	Surface Ground(Vec point) const { return surface ? surface(point) : Surface{}; }
	const Aircraft* spec = &PlaneSpec::kSmallPlane;
	State s;
	Vec position, velocity, omega;
	Vec f = {1, 0, 0}, l = {0, 1, 0}, u = {0, 0, 1};
	float takeoff = -1, landing = -1;
	float wings[2] = {1, 1};
	bool arcade = false;
	bool rate = false;
	std::uint32_t handling = DrivingDynamics::kHandlingSim;
	PlaneTakeoff::State takeoffAssist;
	PlaneNavigation::Cruise cruise;
	PlaneAim::Hold aimHold;
	bool aiming = false, manual = false;
	float touchdownSink = 0;
	Vec World(Vec v) { return Add(Add(Scale(f, v.x), Scale(l, v.y)), Scale(u, v.z)); }
	Vec Local(Vec v) { return {Dot(v, f), Dot(v, l), Dot(v, u)}; }
	Vec Wheel(unsigned i) const { return {spec->wheel[i].x, spec->wheel[i].y, spec->wheel[i].z}; }
	void Step(float dt, float time, float pitch, float roll, bool power, float decrease = 0, float increase = 1, float rudder = 0)
	{
		float up = power ? increase : 0;
		s.throttle = Throttle(s.throttle, up, decrease, dt);
		Advance(*spec, s, power, dt);
		Input in;
		in.velocity = Local(velocity);
		in.omega = omega;
		in.powered = power;
		in.grounded = s.grounded;
		in.mass = spec->mass;
		Pushback(s, decrease > 0 && up == 0, in.velocity.x);
		in.nose = std::asin(Clamp(f.z, -1, 1));
		in.bank = std::atan2(l.z, u.z);
		in.pitch = pitch;
		in.roll = roll;
		in.rudder = rudder;
		in.rate = rate;
		in.wing[0] = wings[0];
		in.wing[1] = wings[1];
		PlaneArcade::Ground ground;
		Vec groundNormal = {};
		if (arcade || handling != DrivingDynamics::kHandlingSim) {
			s.airBrake = s.grounded ? 0 : Approach(s.airBrake, decrease, 5, dt);
			in.airBrake = s.airBrake;
			for (unsigned i = 0; i < PlaneSpec::kWheels; i++) {
				Vec point = Add(position, World(Scale(Wheel(i), 1 / 70.0f)));
				Surface at = Ground(point);
				ground.Add((point.z - at.height) * 70 - spec->wheel[i].radius, at.height * 70, at.normal.z);
				groundNormal = Add(groundNormal, at.normal);
			}
		}
		if (cruise.active) {
			PlaneNavigation::Flight flight{position.z, std::atan2(f.y, f.x), velocity.z, position.z, false};
			PlaneNavigation::Guide(*spec, cruise, s, in, flight, dt);
		}
		Pilot pilot{pitch, roll};
		PlaneAim::Controls(aimHold, pilot, aiming, manual, spec->ManualRate());
		PlaneAim::Advance(aimHold, handling, *spec, s, in,
			{position.z, std::atan2(f.y, f.x), velocity.z, position.z, false}, !cruise.active, dt);
		auto out = Evaluate(*spec, s, in);
		s.airspeed = out.speed;
		auto help = arcade ? PlaneArcade::Landing(*spec, s, in, ground, velocity.z) : PlaneArcade::Approach{};
		PlaneArcade::Stabilize(*spec, help, in, out);
		Vec a = World(out.acceleration);
		a.z -= 9.81f;
		a = Add(a, PlaneArcade::FlareForce(help, ground, velocity.z, a.z + 9.81f));
		Vec torque = {};
		bool supported = false;
		auto tune = PlaneTakeoff::Resolve(handling);
		float base = spec->wheel[0].x - spec->wheel[1].x;
		float front = Clamp((spec->centreX - spec->wheel[1].x) / base, .05f, .5f);
		float shares[] = {front, (1 - front) * .5f, (1 - front) * .5f};
		for (unsigned i = 0; i < PlaneSpec::kWheels; i++) {
			Vec lever = World(Scale(Add(Wheel(i), {-spec->centreX, 0, -spec->centreZ}), 1 / 70.0f));
			Vec point = Add(position, World(Scale(Wheel(i), 1 / 70.0f)));
			Vec pointV = Add(velocity, Cross(World(omega), lever));
			Surface at = Ground(point);
			float gap = (point.z - at.height) * 70 - spec->wheel[i].radius;
			Vec normal = PlaneTakeoff::Normal(tune, at.normal, in.velocity.x);
			float normalSpeed = Dot(pointV, normal);
			bool touching = s.gear > .99f && u.z >= .45f && at.normal.z >= .55f && std::isfinite(normalSpeed) && PlaneTakeoff::Contact(tune, gap, spec->gearBite);
			float load = touching ? PlaneTakeoff::Load(tune, gap, normalSpeed, shares[i], spec->gearBite) : 0;
			supported = supported || (touching && (load > 0 || std::fabs(in.velocity.x) < spec->rotate));
			if (!load) continue;
			float steer = SteerAngle(*spec, rudder);
			Vec along = i ? f : Add(Scale(f, std::cos(steer)), Scale(l, std::sin(steer)));
			along = Add(along, Scale(normal, -Dot(along, normal)));
			along = Scale(along, 1 / std::sqrt(Dot(along, along)));
			Vec across = Cross(normal, along);
			Vec ground = Add(Scale(normal, load), Add(Scale(along, WheelDrive(Dot(pointV, along), shares[i], load, GroundBrake(true, decrease), s.pushback)), Scale(across, Clamp(-Dot(pointV, across) * 5 * shares[i], -load * .8f, load * .8f))));
			a = Add(a, ground);
			torque = Add(torque, Scale(Cross(lever, ground), spec->mass));
		}
		PlaneTakeoff::Ground takeoffGround{ground, velocity.z, u.z, decrease, supported};
		if (ground.samples) takeoffGround.normal = Scale(groundNormal, 1.0f / ground.samples);
		supported = PlaneTakeoff::Supported(takeoffAssist, tune, *spec, s, in, takeoffGround, dt);
		if (s.grounded && !supported && takeoff < 0) takeoff = time;
		if (!s.grounded && supported && takeoff > 0 && time > takeoff + 5) landing = time;
		if (!s.grounded && supported) touchdownSink = (std::max)(touchdownSink, -velocity.z);
		s.grounded = supported;
		if (!supported) s.pushback = false;
		torque = Local(torque);
		if (tune.strength > 0) {
			torque = PlaneTakeoff::Moment(tune, torque, in.velocity.x);
			in.grounded = supported;
			Vec previous = out.acceleration;
			out = Evaluate(*spec, s, in);
			PlaneArcade::Stabilize(*spec, help, in, out);
			a = Add(a, World(Add(out.acceleration, Scale(previous, -1))));
			PlaneTakeoff::Advance(takeoffAssist, tune, *spec, s, in, takeoffGround, dt);
			a.z += 9.81f;
			PlaneTakeoff::Assist(takeoffAssist, tune, *spec, in, takeoffGround, f, a, out);
			a.z -= 9.81f;
		}
		Vec alpha = Add(out.angularAcceleration, {torque.x / spec->inertia[0], torque.y / spec->inertia[1], torque.z / spec->inertia[2]});
		omega = Scale(Add(omega, Scale(alpha, dt)), std::exp(-.03f * dt));
		Vec w = World(omega);
		float speed = std::sqrt(Dot(w, w));
		if (speed > 1e-8f) {
			Vec axis = Scale(w, 1 / speed);
			float c = std::cos(speed * dt), sn = std::sin(speed * dt);
			auto rotate = [&](Vec v) {
				return Add(Add(Scale(v, c), Scale(Cross(axis, v), sn)), Scale(axis, Dot(axis, v) * (1 - c)));
			};
			f = rotate(f);
			l = rotate(l);
			u = rotate(u);
		}
		velocity = Add(velocity, Scale(a, dt));
		position = Add(position, Scale(velocity, dt));
		assert(Finite(position) && Finite(velocity) && Finite(omega));
		assert(position.z > -1);
	}
};
