#pragma once

#include "DynamicsCore.h"
#include "PlaneArcade.h"

namespace PlaneTakeoff {
	using namespace PlaneDynamics;

	struct Tune {
		float strength = 0, rotation = 1, grace = 0, reach = kWheelContactGap;
		float climb = 0, height = 0, seconds = 0;
		bool automatic = false;
	};

	inline Tune Resolve(std::uint32_t preset)
	{
		if (preset == DrivingDynamics::kHandlingArcade) return {1, .60f, .35f, 70, 8, 1400, 6, true};
		if (preset == DrivingDynamics::kHandlingBalanced) return {.65f, .90f, .18f, 35, 3, 560, 4, false};
		return {};
	}

	struct State {
		float contact = 0, time = 0, blend = 0;
		bool launching = false;
		std::uint32_t preset = DrivingDynamics::kHandlingSim;
	};

	inline bool Runway(const Tune& tune, const PlaneArcade::Ground& ground)
	{
		if (tune.strength == 0) return ground.Smooth();
		return ground.samples == 3 && !ground.wet && ground.normal > (tune.automatic ? .6f : .8f)
			&& ground.high - ground.low < (tune.automatic ? 560.0f : 175.0f);
	}

	struct Ground {
		PlaneArcade::Ground surface;
		float climb = 0, up = 1, brake = 0;
		bool contact = false;
		Vec normal = {0, 0, 1};
	};

	inline bool Contact(const Tune& tune, float gap, float bite)
	{
		if (tune.strength == 0) return WheelContact(gap, bite);
		return std::isfinite(gap) && std::isfinite(bite) && bite > 0
			&& gap <= tune.reach && gap >= -bite - tune.reach;
	}

	inline float Load(const Tune& tune, float gap, float normalSpeed, float share, float bite)
	{
		if (tune.strength == 0) return WheelLoad(gap, normalSpeed, share, bite);
		if (!Contact(tune, gap, bite) || !std::isfinite(normalSpeed)) return 0;
		return share * Clamp(9.81f - gap * ((200 - 120 * tune.strength) / 70) - normalSpeed * (12 + 10 * tune.strength), 0, 49.05f);
	}

	inline Vec Normal(const Tune& tune, Vec normal, float speed)
	{
		if (tune.strength == 0) return normal;
		float blend = tune.strength * Clamp((speed - 2) / 6, 0, 1) * .85f;
		normal = Add(Scale(normal, 1 - blend), Vec{0, 0, blend});
		return Scale(normal, 1 / std::sqrt(Dot(normal, normal)));
	}

	inline Vec Moment(const Tune& tune, Vec local, float speed)
	{
		if (tune.strength == 0) return local;
		float retain = 1 - tune.strength * Clamp((speed - 2) / 6, 0, 1) * .9f;
		return {local.x * retain, local.y * retain, local.z};
	}

	inline bool Supported(State& state, const Tune& tune, const Aircraft& spec,
		const PlaneDynamics::State& plane, const Input& in, const Ground& ground, float dt)
	{
		if (tune.strength == 0) {
			state = {};
			return ground.contact;
		}
		if (!std::isfinite(dt) || dt <= 0 || dt > .25f) {
			state = {};
			return ground.contact;
		}
		auto preset = tune.automatic ? DrivingDynamics::kHandlingArcade : DrivingDynamics::kHandlingBalanced;
		if (state.preset != preset) {
			state = {};
			state.preset = preset;
		}
		state.contact = ground.contact ? tune.grace : (std::max)(0.0f, state.contact - dt);
		return ground.contact || (plane.grounded && state.contact > 0 && ground.surface.samples && ground.surface.gap < tune.reach && in.velocity.x < spec.rotate * tune.rotation && ground.climb < 2);
	}

	inline void Advance(State& state, const Tune& tune, const Aircraft& spec,
		const PlaneDynamics::State& plane, const Input& in, const Ground& ground, float dt)
	{
		if (tune.strength == 0 || !std::isfinite(dt) || dt <= 0 || dt > .25f
			|| !Finite(in.velocity) || !Finite(in.omega) || !std::isfinite(ground.climb)
			|| !Finite(ground.normal) || !std::isfinite(ground.surface.gap)
			|| !std::isfinite(ground.up) || !std::isfinite(in.pitch) || !std::isfinite(ground.brake)
			|| !std::isfinite(in.bank) || !std::isfinite(in.nose) || !std::isfinite(in.power)
			|| !std::isfinite(plane.gear) || !std::isfinite(plane.throttle) || !std::isfinite(plane.spool)
			|| !std::isfinite(in.wing[0]) || !std::isfinite(in.wing[1])
			|| !in.assisted || !in.powered || in.crashed || in.ceiling || plane.gear < .99f
			|| plane.throttle < .65f || plane.spool < .35f || plane.pushback || ground.brake > .05f
			|| ground.up < .65f || in.pitch < -.15f || in.power < .5f
			|| in.wing[0] < .7f || in.wing[1] < .7f || ground.surface.wet
			|| (!in.grounded && (std::fabs(in.roll) > .25f || (in.rate && in.pitch > .65f)))) {
			state.time = state.blend = 0;
			state.launching = false;
			return;
		}
		float running = 0;
		for (unsigned i = 0; i < spec.engines; ++i) running += in.engine[i];
		if (!std::isfinite(running) || running < spec.engines * .5f) {
			state.time = state.blend = 0;
			state.launching = false;
			return;
		}
		bool nearby = ground.surface.samples && ground.surface.gap < tune.height;
		if (!state.launching && state.blend == 0 && state.contact > 0 && nearby
			&& in.velocity.x >= spec.rotate * tune.rotation && (tune.automatic || in.pitch > .05f)) {
			state.launching = true;
			state.time = 0;
		}
		if (state.launching) state.time += dt;
		if (!nearby || state.time > tune.seconds) state.launching = false;
		state.blend = Approach(state.blend, state.launching ? 1.0f : 0.0f, 2, dt);
	}

	inline void Assist(const State& state, const Tune& tune, const Aircraft& spec,
		const Input& in, const Ground& ground, Vec forward, Vec& acceleration, Output& out)
	{
		if (state.blend <= 0) return;
		float rise = -(ground.normal.x * forward.x + ground.normal.y * forward.y)
			* in.velocity.x / (std::max)(ground.normal.z, .55f);
		float climb = tune.climb + Clamp(rise, 0, 10);
		float extra = Clamp((climb - ground.climb) * 2 - (acceleration.z - 9.81f), 0, 20);
		acceleration.z += extra * state.blend;
		float thrust = Clamp((spec.rotate * 1.2f - in.velocity.x) * 1.2f, 0, tune.automatic ? 8.0f : 2.0f);
		float length = std::sqrt(forward.x * forward.x + forward.y * forward.y);
		if (length > .1f) {
			acceleration.x += forward.x / length * thrust * state.blend;
			acceleration.y += forward.y / length * thrust * state.blend;
		}
		float nose = Clamp(std::atan2(climb, (std::max)(in.velocity.x, 10.0f)) + .05f, .12f, .35f);
		float strength = state.blend * tune.strength;
		out.angularAcceleration.x += (-in.bank * 4 - in.omega.x * 3 - out.angularAcceleration.x) * strength;
		out.angularAcceleration.y += ((in.nose - nose) * 4 - in.omega.y * 3 - out.angularAcceleration.y) * strength;
	}
}
