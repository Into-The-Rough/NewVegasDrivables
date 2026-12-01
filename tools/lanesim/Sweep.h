#pragma once
#include "Fleet.h"
#include "StaticGrid.h"
#include "World.h"
#include <vector>

//the engine's sweep: the hull cast to the pursuit point, then on to a lane point as far as the ride needs to stop, each
//chord kept near the lane. rides the lanes placed are passed through, everything else meets it, statics the lanes route
//round included unless a scenario asks for the routed filter the engine had before 0ba19675c
namespace Sim {
	constexpr float kSweepReach = 3000.0f, kSweepStep = 150.0f, kSweepStray = 60.0f; //as drivables/LaneRuntime.cpp
	constexpr float kVehicleHeight = 150.0f;

	struct SweepHit {
		float swept = Lanes::kFar;
		int32_t statik = -1, car = -1;
		Lanes::Point point;
		//how the far chord went: 0 not tried, 1 cast, 2 given up as the lane bent away from the chord, 3 no room past the pursuit point
		uint8_t far = 0;
	};

	inline bool HeightHit(const Box& s, float z) { return s.zHigh > z + Lanes::kStep && s.zLow < z + kVehicleHeight; }

	//travel of the hull from from to target before it meets anything, range when clear
	inline float Cast(const World& world, const StaticGrid& grid, const std::vector<Car>& cars, const Car& c, Lanes::Point from, Lanes::Point target,
		bool seeKnownRides, SweepHit& hit, float halfWidth = 0)
	{
		float dx = target.x - from.x, dy = target.y - from.y, run = std::hypot(dx, dy);
		if (!(run > 1)) return run;
		float ux = dx / run, uy = dy / run;
		Box me = MakeBox(from.x, from.y, c.body.heading, c.cls->front, c.cls->rear, halfWidth > 0 ? halfWidth : c.cls->halfWidth);
		float best = run;
		for (const Car& o : cars) {
			//the lanes keep rides apart along the road: one far along it yet close on the ground, on another leg of a hairpin, is
			//the sweep's to see
			const bool known = o.ride.located && !o.suspended && (o.road != c.road || std::fabs(o.ride.along - c.ride.along) <= kSweepReach);
			if (!o.active || o.id == c.id || (!seeKnownRides && known)) continue;
			//bodies already touching hold the ride where it is, physics would
			float s = std::max(0.0f, Sweep(me, ux, uy, run, o.Shape()));
			if (s < best) {
				best = s;
				hit.car = int32_t(o.id);
				hit.statik = -1;
			}
		}
		grid.Query(me.cx + ux * run * .5f, me.cy + uy * run * .5f, me.radius + run * .5f, [&](uint32_t k) {
			const Static& s = world.statics[k];
			//the cast follows the ground, so a static is judged against the road height along the chord where it stands
			float t = std::clamp(((s.box.cx - from.x) * ux + (s.box.cy - from.y) * uy) / run, 0.0f, 1.0f);
			if (!HeightHit(s.box, from.z + (target.z - from.z) * t)) return;
			float d = std::max(0.0f, Sweep(me, ux, uy, run, s.shape));
			if (d < best) {
				best = d;
				hit.statik = int32_t(k);
				hit.car = -1;
			}
		});
		if (best < run) hit.point = {from.x + ux * best, from.y + uy * best, c.body.z};
		return best;
	}

	//the lane point the ride could still stop short of, beyond the pursuit point, brought nearer while its chord strays
	inline bool FarPoint(const Lanes::Road& road, const Car& c, float speed, float nearRun, Lanes::Point from, bool backward, Lanes::Point& out, uint8_t& why)
	{
		why = 3;
		const Lanes::Plan& plan = c.plan;
		if (backward) speed = std::max(std::fabs(speed), Lanes::kReversePace);
		float braking = std::max(c.body.brake, .5f);
		float stopping = speed * speed / (2 * braking) * Lanes::kUnitsPerMetre + Lanes::kStandoff + (backward ? c.cls->rear : c.cls->front);
		float reach = std::min(kSweepReach, stopping) - nearRun;
		if (!(reach > kSweepStep)) return false;
		const float own = Lanes::Own(road, c.direction, c.station.along);
		auto lateral = [&](float ahead) {
			if (backward) return plan.lateral[0];
			float k = std::max(0.0f, ahead / std::max(plan.profileStep, 1.0f));
			uint32_t i = std::min(uint32_t(k), Lanes::kProfile - 2);
			float t = std::min(1.0f, k - float(i));
			return plan.lateral[i] + (plan.lateral[i + 1] - plan.lateral[i]) * t;
		};
		auto at = [&](float ahead) {
			float o = backward ? std::max(0.0f, own - ahead) : std::min(road.length, own + ahead);
			return Lanes::Place(road, Lanes::Forward(road, c.direction, o), lateral(ahead));
		};
		why = 2;
		for (uint32_t tries = 0; tries < 4 && reach > kSweepStep; ++tries, reach *= .5f) {
			Lanes::Point end = at(nearRun + reach), mid = at(nearRun + reach * .5f);
			float cx = (from.x + end.x) * .5f - mid.x, cy = (from.y + end.y) * .5f - mid.y;
			if (std::hypot(cx, cy) > kSweepStray) continue;
			out = end;
			return true;
		}
		return false;
	}

	//the engine's two chord sweep, ahead when driving and behind when the plan reverses, kFar when clear
	inline SweepHit LaneSweep(const World& world, const StaticGrid& grid, const std::vector<Car>& cars, const Car& c, const Lanes::Command& aim, bool passRouted = false)
	{
		SweepHit hit;
		const Lanes::Plan& plan = c.plan;
		if (plan.recovery == Lanes::Recovery::GiveUp) return hit;
		bool backward = aim.backing;
		if (!backward && !(aim.throttle > 0 || std::fabs(c.body.v) > .3f)) return hit;
		const Lanes::Road& road = world.roads[c.road];
		//a static the lanes already route round on the ride's road, passed only with the routed filter
		auto routed = [&](const SweepHit& h) {
			if (!passRouted || h.statik < 0) return false;
			for (const Lanes::Blocker& b : world.blockers[c.road])
				if (b.ref == world.statics[h.statik].print.ref) return true;
			return false;
		};
		Lanes::Point at{c.body.x, c.body.y, c.body.z};
		float nearRun = std::hypot(aim.target.x - at.x, aim.target.y - at.y);
		//the lanes keep rides apart along their lanes, backing included: a ride turning round leaves them and sweeps every ride
		const bool seeRides = aim.turn != Lanes::Turn::None;
		float first = Cast(world, grid, cars, c, at, aim.target, seeRides, hit, aim.sweepHalf);
		if (first < nearRun && routed(hit)) {
			hit = SweepHit{};
			first = nearRun;
		}
		if (first < nearRun) {
			hit.swept = first;
			return hit;
		}
		Lanes::Point beyond;
		uint8_t far = 0;
		if (aim.turn != Lanes::Turn::None || !FarPoint(road, c, std::fabs(c.body.v), nearRun, aim.target, backward, beyond, far)) {
			hit.far = far;
			return hit;
		}
		SweepHit next;
		next.far = hit.far = 1;
		float second = Cast(world, grid, cars, c, aim.target, beyond, seeRides, next, aim.sweepHalf);
		if (second < std::hypot(beyond.x - aim.target.x, beyond.y - aim.target.y) && !routed(next)) {
			next.swept = nearRun + second;
			return next;
		}
		return hit;
	}

	//the earlier diagnostic: a straight cast along the heading over 1.5 s of travel that sees every ride, statics only when hidden
	inline SweepHit StraightSweep(const World& world, const StaticGrid& grid, const std::vector<Car>& cars, const Car& c)
	{
		SweepHit hit;
		if (c.body.v < 0) return hit;
		Box me = c.Shape();
		float ux = std::sin(c.body.heading), uy = std::cos(c.body.heading);
		float range = std::max(300.0f, c.body.v * 1.5f * Lanes::kUnitsPerMetre);
		float best = range;
		for (const Car& o : cars) {
			if (!o.active || o.id == c.id) continue;
			float s = Sweep(me, ux, uy, range, o.Shape());
			if (s >= 0 && s < best) {
				best = s;
				hit.car = int32_t(o.id);
			}
		}
		grid.Query(me.cx, me.cy, me.radius + range, [&](uint32_t k) {
			const Static& s = world.statics[k];
			if (!s.hidden || !HeightHit(s.box, c.body.z)) return;
			float d = Sweep(me, ux, uy, range, s.shape);
			if (d >= 0 && d < best) {
				best = d;
				hit.statik = int32_t(k);
				hit.car = -1;
			}
		});
		if (best < range) hit.swept = best;
		return hit;
	}
}
