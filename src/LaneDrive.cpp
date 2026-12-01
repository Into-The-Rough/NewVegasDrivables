#include "LaneDrive.h"
#include <algorithm>
#include <cmath>

namespace Lanes {
	namespace {
		constexpr float kPi = 3.14159265358979f;
		constexpr uint32_t kShortenings = 5;
		constexpr uint32_t kChordSamples = 8;
		constexpr float kChordWindow = 300.0f;
		constexpr float kRejoinAhead = 400.0f;
		constexpr float kBrakeGain = .8f, kThrottleGain = .6f;
		constexpr float kStill = .05f;
		constexpr float kReverseThrottle = .5f;
		constexpr float kForwardCreep = .5f; //m/s forward under which a ride told to back may start backing

		float Clamp(float v, float lo, float hi) { return (std::max)(lo, (std::min)(hi, v)); }

		float LateralAt(const Plan& plan, float ahead)
		{
			float step = plan.profileStep > 1 ? plan.profileStep : 100.0f;
			float index = Clamp(ahead / step, 0, float(kProfile - 1));
			uint32_t i = (std::min)(uint32_t(index), kProfile - 2);
			float t = index - float(i);
			return plan.lateral[i] + (plan.lateral[i + 1] - plan.lateral[i]) * t;
		}

		//rack position toward target, from a heading the ride travels along, a rate of turn on a living mount's rein
		float Pursue(const Pose& pose, float heading, Point target, const Vehicle& vehicle, float speed)
		{
			float dx = target.x - pose.point.x, dy = target.y - pose.point.y, distance = std::hypot(dx, dy);
			if (distance < 1) return 0;
			float error = std::remainder(std::atan2(dx, dy) - heading, 2 * kPi);
			if (ReinLaw::Reined(vehicle.turn)) return ReinLaw::Steer(vehicle.turn, error, ReinLaw::Arc(speed * 70, error, distance));
			float limit = (std::max)(.05f, vehicle.steerLimit);
			return Clamp(std::atan(2 * (std::max)(1.0f, vehicle.wheelbase) * std::sin(error) / distance) / limit, -1, 1);
		}

		void Wind(DriveState& state, float desired, float dt) { state.steer += Clamp(desired - state.steer, -kSteerRate * dt, kSteerRate * dt); }

		//the reverse throttle: the base, the grade carried, and more for as long as the body asked to back does not move
		float ReverseThrottle(DriveState& state, const Plan& plan, const Vehicle& vehicle, float speed, float dt)
		{
			state.reverseBoost = std::fabs(speed) < kStill ? (std::min)(1.0f, state.reverseBoost + kReverseBoostRate * dt) : (std::max)(0.0f, state.reverseBoost - kReverseBoostRate * dt);
			return Clamp(kReverseThrottle + state.reverseBoost + (plan.grade < 0 ? 9.81f * std::sin(std::atan(-plan.grade)) / (std::max)(.1f, vehicle.accel) : 0.0f), 0, 1);
		}

		//a three point turn: forward at full lock toward the roomier side, back at the opposite lock, forward again, each leg
		//run to the verge's edge, a sweep hit or its time, until the body faces the way back
		Command TurnRound(DriveState& state, const Road& road, uint8_t direction, const Plan& plan, const Station& at, const Pose& pose, float speed,
			const Vehicle& vehicle, float swept, float dt)
		{
			Command c;
			c.sweepHalf = vehicle.halfWidth;
			const float braking = (std::max)(.1f, vehicle.braking);
			//the way has flipped on the turn reported, the plan has not caught up yet: stood until it does
			if (state.turning && direction != state.turnDirection) {
				state.turning = false;
				state.pace = 0;
				c.steer = state.steer;
				c.turn = Turn::Turning;
				c.reason = "turned";
				return c;
			}
			if (!state.turning) {
				state.turning = true;
				state.turnBacking = false;
				state.turnDirection = direction;
				state.legs = 1;
				state.legTime = 0;
				state.legStill = 0;
				state.legFrom[0] = pose.point.x;
				state.legFrom[1] = pose.point.y;
				state.turnHeading = std::remainder(at.heading + (direction ? 0.0f : kPi), 2 * kPi);
				float roomLeft = direction ? at.right - at.across : at.across + at.left;
				float roomRight = direction ? at.across + at.left : at.right - at.across;
				state.turnWind = roomLeft >= roomRight ? -1.0f : 1.0f;
			}
			c.turn = Turn::Turning;
			c.steer = state.steer;
			state.pace = 0;
			if (state.legs > kTurnLegs) {
				c.turn = Turn::Failed;
				c.reason = "turn failed";
				return c;
			}
			if (std::fabs(std::remainder(state.turnHeading - pose.heading, 2 * kPi)) <= kTurnDone) {
				c.turn = Turn::Turned;
				c.reason = "turned";
				return c;
			}
			state.legTime += dt;
			state.legStill = std::fabs(speed) < kStill ? state.legStill + dt : 0.0f;
			const bool backing = state.turnBacking;
			const float sx = std::sin(pose.heading), sy = std::cos(pose.heading);
			//the corners leading this leg and their room to the verge's edge
			const float reach = backing ? -vehicle.rear : vehicle.front;
			float room = kFar;
			for (int side = -1; side <= 1; side += 2) {
				Point p{pose.point.x + sx * reach + sy * vehicle.halfWidth * side, pose.point.y + sy * reach - sx * vehicle.halfWidth * side, pose.point.z};
				room = (std::min)(room, Clearance(road, p, at.along, kChordWindow) + kVerge - kTurnEdge);
			}
			//a leg runs its length and no more, so the swing stays near where the turn began
			const float legRun = kLegLengths * (vehicle.front + vehicle.rear);
			const float travelled = std::hypot(pose.point.x - state.legFrom[0], pose.point.y - state.legFrom[1]);
			const float allowed = (std::min)(kTurnPace, (std::min)(StoppableSpeed(room, braking), (std::min)(StoppableSpeed(swept - kStandoff, braking), StoppableSpeed(legRun - travelled, braking))));
			//a ride whose rein is a rate of turn turns where it stands: a leg with no room pivots it toward the way back, ended by its time alone
			if (ReinLaw::Reined(vehicle.turn) && allowed <= kStill) {
				if (state.legTime >= kLegTime) {
					++state.legs;
					state.turnBacking = !backing;
					state.legTime = 0;
					state.legStill = 0;
					state.legFrom[0] = pose.point.x;
					state.legFrom[1] = pose.point.y;
				}
				Wind(state, ReinLaw::Steer(vehicle.turn, std::fabs(std::remainder(state.turnHeading - pose.heading, 2 * kPi)) * state.turnWind), dt);
				c.steer = state.steer;
				c.brake = 1;
				c.reason = "turning";
				return c;
			}
			const bool spent = allowed <= kStill && std::fabs(speed) < kStill;
			if (spent || state.legTime >= kLegTime || (state.legStill >= kLegStill && state.legTime > kLegStill)) {
				++state.legs;
				state.turnBacking = !backing;
				state.legTime = 0;
				state.legStill = 0;
				state.legFrom[0] = pose.point.x;
				state.legFrom[1] = pose.point.y;
				c.reason = "turning";
				return c;
			}
			//the sweep looks along the chord of the arc the leg drives at full lock
			c.backing = backing;
			const float radius = (std::max)(1.0f, vehicle.wheelbase) / std::tan(Clamp(vehicle.steerLimit, .05f, kPi * .5f - .01f));
			const float arc = (std::min)(kPi * .5f, (std::max)(kTurnLook, legRun - travelled) / radius);
			c.look = 2 * radius * std::sin(arc * .5f);
			const float aim = pose.heading + (backing ? kPi : 0.0f) + state.turnWind * arc * .5f;
			c.target = {pose.point.x + std::sin(aim) * c.look, pose.point.y + std::cos(aim) * c.look, pose.point.z};
			c.sweepHalf = (std::max)(vehicle.halfWidth, vehicle.halfWidth + std::fabs(reach) * std::sin(arc));
			Wind(state, backing ? -state.turnWind : state.turnWind, dt);
			c.steer = state.steer;
			c.reason = "turning";
			if (backing) {
				c.pace = -allowed;
				c.brake = 0;
				if (speed > kForwardCreep) c.brake = Clamp(speed * kBrakeGain, 0, 1);
				else if (allowed <= kStill) c.brake = 1;
				else if (-speed < allowed) c.reverse = ReverseThrottle(state, plan, vehicle, speed, dt);
				else c.brake = Clamp((-speed - allowed) * kBrakeGain, 0, 1);
				return c;
			}
			c.pace = allowed;
			if (speed < -kForwardCreep || allowed <= kStill) {
				c.brake = 1;
				return c;
			}
			c.brake = Clamp((speed - allowed) * kBrakeGain, 0, 1);
			c.throttle = c.brake == 0 ? Clamp((allowed - speed) * kThrottleGain + (plan.grade > 0 ? 9.81f * std::sin(std::atan(plan.grade)) / (std::max)(.1f, vehicle.accel) : 0.0f), 0, 1) : 0.0f;
			return c;
		}

		//the chord to the pursuit point keeps inside the road's edges less the half width, eased in from the clearance the ride
		//has now
		bool ChordInside(const Road& road, uint8_t direction, const Station& at, const Pose& pose, Point target, float look, float halfWidth)
		{
			const float own = Own(road, direction, at.along);
			float clearance = Clamp((std::min)(at.right - at.across, at.across + at.left), 0, halfWidth);
			for (uint32_t k = 1; k <= kChordSamples; ++k) {
				float t = float(k) / kChordSamples;
				Point p{pose.point.x + (target.x - pose.point.x) * t, pose.point.y + (target.y - pose.point.y) * t,
					pose.point.z + (target.z - pose.point.z) * t};
				if (Clearance(road, p, Forward(road, direction, own + look * t), kChordWindow) < clearance + (halfWidth - clearance) * t) return false;
			}
			return true;
		}
	}

	float PursuitSteer(const Pose& pose, Point target, const Vehicle& vehicle, float speed) { return Pursue(pose, pose.heading, target, vehicle, speed); }

	float StoppableSpeed(float room, float braking) { return std::sqrt(2 * (std::max)(0.0f, braking) * (std::max)(0.0f, room) / kUnitsPerMetre); }

	Command Drive(DriveState& state, const Road& road, uint8_t direction, const Plan& plan, const Station& at, const Pose& pose, float speed,
		const Vehicle& vehicle, float swept, float dt)
	{
		Command c;
		c.sweepHalf = vehicle.halfWidth;
		dt = std::isfinite(dt) ? Clamp(dt, 0, .2f) : 0.0f;
		if (!road.ready || !std::isfinite(speed)) {
			c.reason = "no road";
			return c;
		}
		const float own = Own(road, direction, at.along);
		const float braking = (std::max)(.1f, vehicle.braking);
		const float wheelbase = (std::max)(1.0f, vehicle.wheelbase);
		//a mount winds its own turn on and off
		auto wind = [&](float desired) {
			state.steer = ReinLaw::Reined(vehicle.turn) ? desired : state.steer + Clamp(desired - state.steer, -kSteerRate * dt, kSteerRate * dt);
			c.steer = state.steer;
		};
		if (plan.recovery == Recovery::GiveUp) {
			state.pace = 0;
			c.steer = state.steer;
			c.reason = "given up";
			return c;
		}
		if (plan.recovery == Recovery::TurnBack) return TurnRound(state, road, direction, plan, at, pose, speed, vehicle, swept, dt);
		state.turning = false;
		if (!plan.reverse) state.reverseBoost = 0;
		if (plan.reverse) {
			//backing leads with the rear axle, half a wheelbase behind the pose, and pursues its lane behind it
			const float half = wheelbase * .5f, look = (std::max)(kShortestLook, kSteadyLook * wheelbase);
			Pose axle = pose;
			axle.point.x -= std::sin(pose.heading) * half;
			axle.point.y -= std::cos(pose.heading) * half;
			//straight back along the road at the across it stands, so backing beside a static does not swing into it
			float back = Forward(road, direction, (std::max)(0.0f, own - half - look));
			c.target = Place(road, back, at.across);
			c.look = look;
			wind(-Pursue(axle, pose.heading + kPi, c.target, vehicle, speed));
			state.pace = 0;
			float backing = -speed;
			float allowed = (std::min)(kReversePace, StoppableSpeed(swept - kStandoff, braking));
			c.pace = -allowed;
			c.backing = true;
			c.brake = 0;
			if (speed > kForwardCreep) c.brake = Clamp(speed * kBrakeGain, 0, 1);
			else if (allowed <= kStill) c.brake = 1;
			//backing uphill its own way, gravity pulls it on, so the reverse throttle carries the grade
			else if (backing < allowed) c.reverse = ReverseThrottle(state, plan, vehicle, speed, dt);
			else c.brake = Clamp((backing - allowed) * kBrakeGain, 0, 1);
			c.reason = allowed < kReversePace ? "swept hit" : "reversing";
			return c;
		}
		const bool onRoad = at.across <= at.right && at.across >= -at.left;
		//the pursuit point never comes nearer than a wheelbase at rest, two at speed, so a creeping ride can hold a line that
		//shifts within a few lengths. pursuit cuts a bend by look² / 2R, on a tight one the point comes in until the cut is
		//small, never nearer than steady
		float look = PursuitLook(speed, wheelbase);
		look = PursuitBendLook(look, wheelbase, std::fabs(std::remainder(At(road, Forward(road, direction, own + look)).heading - At(road, Forward(road, direction, own)).heading, 2 * kPi)));
		if (!onRoad) {
			look = kRejoinAhead;
			c.target = Place(road, Forward(road, direction, (std::min)(road.length, own + look)), LateralAt(plan, look));
		} else {
			for (uint32_t k = 0;; ++k) {
				c.target = Place(road, Forward(road, direction, (std::min)(road.length, own + look)), LateralAt(plan, look));
				float steady = (std::max)(kShortestLook, kSteadyLook * wheelbase);
				if (k == kShortenings || look <= steady || ChordInside(road, direction, at, pose, c.target, look, vehicle.halfWidth)) break;
				look = (std::max)(steady, look * .5f);
			}
		}
		c.look = look;
		wind(Pursue(pose, pose.heading, c.target, vehicle, speed));
		float stopLimit = StoppableSpeed(plan.stop - kStandoff, braking);
		float sweptLimit = StoppableSpeed(swept - kStandoff, braking);
		float wanted = (std::min)((std::min)(plan.speed, stopLimit), sweptLimit);
		if (!onRoad) wanted = (std::min)(wanted, kRejoinPace);
		state.pace = (std::min)(wanted, state.pace + kPaceRise * dt);
		c.pace = state.pace;
		if (wanted <= kStill) {
			c.brake = 1;
			c.throttle = 0;
		} else {
			c.brake = Clamp((speed - state.pace) * kBrakeGain, 0, 1);
			//the asked accel fed forward, so the pace is not chased from behind and a grade does not roll it back
			float feed = wanted >= plan.speed - kStill ? (std::max)(0.0f, plan.accel) / (std::max)(.1f, vehicle.accel) : 0.0f;
			c.throttle = c.brake == 0 ? Clamp((state.pace - speed) * kThrottleGain + feed, 0, 1) : 0.0f;
		}
		if (plan.wait == Wait::Arrived) c.reason = "arrived";
		else if (sweptLimit < (std::min)(plan.speed, stopLimit)) c.reason = "swept hit";
		else if (!onRoad) c.reason = "rejoining";
		else if (wanted <= kStill || plan.wait == Wait::Oncoming || plan.wait == Wait::Exit || plan.wait == Wait::Closed || plan.wait == Wait::Merge)
			c.reason = "holding";
		else c.reason = "lane";
		return c;
	}
}
