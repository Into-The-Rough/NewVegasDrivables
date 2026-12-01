#pragma once
#include "FormationFollow.h"
#include "WanderSteer.h"
#include <cstdint>

namespace FormationPeople
{
	constexpr float kClear = 1.0e9f;
	constexpr float kMargin = 60.0f;
	constexpr float kSteerReach = 500.0f;
	constexpr float kPatience = 1.5f; //seconds a follower waits on a person in its way before going round
	constexpr float kPassTime = 3.0f; //seconds spent moving past them
	constexpr float kPassTurnTime = 3.0f;
	constexpr float kPassPace = 1.5f; //metres a second it walks past them
	constexpr float kHeldPace = 1.0f; //metres a second below which a person is holding the ride up
	constexpr float kBoxedPatience = 12.0f; //seconds a ride with no clear pivot waits on people alongside before walking straight on

	struct Clearance
	{
		float ahead = kClear, behind = kClear;
		float left = 1, right = 1;
		bool pivotClear = true;
		uint32_t aheadID = 0, behindID = 0;
		//the gap ahead to anyone on the body's own track, no margin, 0 when someone overlaps it
		float track = kClear;
	};

	inline void Fold(Clearance& out, float along, float across, float radius,
		float nose, float tail, float halfWidth, uint32_t id = 0)
	{
		if (!std::isfinite(along) || !std::isfinite(across) || !std::isfinite(radius)
			|| !(radius > 0)) return;
		float turnRadius = std::hypot(std::fmax(nose, tail), halfWidth) + radius;
		if (along * along + across * across < turnRadius * turnRadius) out.pivotClear = false;
		if (std::fabs(across) > halfWidth + radius + kMargin) return;
		float front = along - nose - radius;
		float back = -along - tail - radius;
		if (front > 0) {
			if (front < out.ahead || (front == out.ahead && id < out.aheadID)) {
				out.ahead = front;
				out.aheadID = id;
			}
		} else if (back > 0) {
			if (back < out.behind || (back == out.behind && id < out.behindID)) {
				out.behind = back;
				out.behindID = id;
			}
		} else {
			if (out.ahead > 0 || id < out.aheadID) out.aheadID = id;
			if (out.behind > 0 || id < out.behindID) out.behindID = id;
			out.ahead = out.behind = 0;
		}
		if (back > 0) return;
		if (std::fabs(across) <= halfWidth + radius) out.track = std::fmin(out.track, std::fmax(front, 0.0f));
		float proximity = FormationFollow::Clamp(front / kSteerReach, 0, 1);
		float& side = across < 0 ? out.left : out.right;
		side = std::fmin(side, proximity);
	}

	inline void GiveWay(FormationFollow::State& state, FormationFollow::Command& command,
		const Clearance& people, float speedMS, float decel, float dt)
	{
		if (!std::isfinite(speedMS) || !(decel > 0) || !std::isfinite(dt)) return;
		bool reverse = command.reverse > 0;
		float gap = reverse ? people.behind : people.ahead;
		float limit = WanderSteer::StoppableSpeed(gap, decel);
		float speed = std::fabs(speedMS);
		//a pass with no side takes no pivot
		bool straight = state.passTime > 0 && state.passSide == 0;
		//a back-off is only allowed while it can still stop short of the person behind
		if (reverse) {
			if (gap > WanderSteer::kObstacleStandoff && limit > speed + 0.5f) return;
			command = {};
			command.brake = 1;
		} else if (!straight && speed < kHeldPace && gap <= WanderSteer::kObstacleStandoff && !people.pivotClear) {
			//people alongside the body leave no clear arc for a pivot, past its patience it walks straight on along a clear track
			command = {};
			command.brake = 1;
			state.passTime = 0;
			state.personWait += dt;
			if (state.personWait > kBoxedPatience && people.track > WanderSteer::kObstacleStandoff) {
				state.personWait = 0;
				state.passTime = kPassTime;
				state.passSide = 0;
			}
		} else if (state.passTime > 0) {
			//going round holds one side, the leader's pull would turn the ride back into them
			if (speed >= kHeldPace) {
				state.passTime -= dt;
				state.personWait = 0;
			} else state.personWait += dt;
			//turned away until they leave the lane, then straight on past them
			command.steer = gap < kClear ? state.passSide : 0;
			command.throttle = command.reverse = 0;
			bool walk = (state.passSide != 0 ? gap : people.track) > WanderSteer::kObstacleStandoff;
			command.pace = walk ? kPassPace : 0;
			command.brake = walk ? 0 : 1;
			if (state.personWait >= kPassTurnTime) {
				state.passTime = state.personWait = 0;
				command.steer = 0;
			}
		} else {
			command.steer = FormationFollow::Clamp(command.steer
				+ (people.right - people.left), -1, 1);
			if (gap > WanderSteer::kObstacleStandoff && limit >= command.pace && limit >= speed) {
				state.personWait = 0;
				return;
			}
			//someone standing in the way is waited on briefly, then gone round on the side they leave
			state.personWait = speed < kHeldPace ? state.personWait + dt : 0;
			if (state.personWait > kPatience) {
				state.personWait = 0;
				state.passTime = kPassTime;
				state.passSide = people.right >= people.left ? 1.0f : -1.0f;
				command.steer = state.passSide;
			} else if (speed < kHeldPace) command.steer = 0;
			command.pace = std::fmin(command.pace, limit);
			if (speed > limit || !(limit > 0)) {
				command.throttle = 0;
				float metres = (gap - WanderSteer::kObstacleStandoff) / 70.0f;
				float needed = metres > 0 ? speed * speed / (2 * metres * decel) : 1;
				command.brake = std::fmax(command.brake,
					FormationFollow::Clamp(std::fmax(needed, (speed - limit) * 0.8f), 0, 1));
			}
		}
		//waiting for walkers is not a wedge and must not trigger a reverse into the group
		state.phase = FormationFollow::kFollowing;
		state.stuckTime = state.reverseTime = 0;
	}
}
