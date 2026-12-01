#pragma once
#include "LaneTraffic.h"
#include "../dynamics/ReinLaw.h"
#include <algorithm>
#include <cmath>

//turns a ride's plan into its controls: pure pursuit on its lane's point ahead, pace toward the plan's speed
namespace Lanes {
	constexpr float kSteerRate = 2.5f; //full lock per second the steering winds on
	constexpr float kPaceRise = 3.0f; //m/s a second the pace climbs
	constexpr float kRejoinPace = 4.0f; //m/s back onto the lane from beside it
	constexpr float kReversePace = 1.5f;
	constexpr float kStandoff = 100.0f; //short of a hold point or a swept hit the stop ends
	constexpr float kTurnPace = 1.5f; //m/s a ride turning round moves at
	constexpr float kTurnDone = .26f; //rad of the way back a turn round ends within
	constexpr float kTurnEdge = 30.0f; //a leg of a turn ends with its leading corners this short of the verge's edge
	constexpr float kLegTime = 8.0f; //s a leg of a turn runs at most
	constexpr float kLegLengths = 1.2f; //a leg of a turn travels at most this many body lengths, and its sweep looks that far
	constexpr float kLegStill = 1.0f; //s a leg stands pressed on something its sweep missed before the next leg
	constexpr float kTurnLook = 250.0f; //the arc a leg's sweep looks along
	constexpr float kReverseBoostRate = .5f; //reverse throttle per second added while backing is asked for and the body stands
	constexpr uint32_t kTurnLegs = 7; //legs before a turn round is given up
	constexpr float kLookTime = .8f; //s of travel the pursuit point leads by
	constexpr float kShortestLook = 110.0f, kLongestLook = 500.0f;
	constexpr float kMostCut = 40.0f; //most pursuit may cut the inside of a bend
	constexpr float kSteadyLook = 1.25f; //wheelbases the pursuit point never comes closer than, nearer it winds full lock

	//the pursuit point's reach at a speed: a time of travel ahead, never nearer than a wheelbase at rest or two at speed
	inline float PursuitLook(float speed, float wheelbase)
	{
		const float shortest = (std::max)(kShortestLook, wheelbase * (1 + (std::min)(1.0f, std::fabs(speed) / 5.0f)));
		const float look = std::fabs(speed) * kUnitsPerMetre * kLookTime;
		return (std::max)(shortest, (std::min)(look, (std::max)(kLongestLook, shortest)));
	}

	//that reach drawn in on a bend turning this much over it, so the inside cut stays small, never nearer than steady
	inline float PursuitBendLook(float look, float wheelbase, float turn)
	{
		if (turn <= 1e-3f) return look;
		const float radius = look / turn;
		return (std::max)((std::max)(kShortestLook, kSteadyLook * wheelbase), (std::min)(look, std::sqrt(2 * radius * kMostCut)));
	}

	//how far inside a bend turning this much over its reach the pursuit runs, the sagitta of the chord it aims along
	inline float PursuitCut(float look, float turn) { return look * turn * .5f; }

	//a turn round under way, done, or given up with the body still across the road
	enum class Turn : uint8_t {
		None,
		Turning,
		Turned,
		Failed
	};

	struct Vehicle {
		float wheelbase = 260, steerLimit = .42f; //radians of full lock at the current speed
		float halfWidth = 90, front = 150, rear = 150;
		float braking = 4;
		float accel = 2; //m/s² at full throttle, what the asked accel is fed forward against
		ReinLaw::Turn turn; //the ride's own turn when it is a living mount
	};

	struct Pose {
		Point point;
		float heading = 0; //clockwise from +y
	};

	struct DriveState {
		float steer = 0, pace = 0;
		float reverseBoost = 0; //reverse throttle added while a reverse asked for does not move the body, a grade or a scrape
		//the turn round under way: its leg, whether the leg backs, the heading it ends at and which way it winds
		bool turning = false, turnBacking = false;
		uint8_t legs = 0, turnDirection = 0;
		float turnHeading = 0, turnWind = 0, legTime = 0, legStill = 0, legFrom[2] = {};
	};

	struct Command {
		float throttle = 0, brake = 1, reverse = 0, steer = 0, pace = 0;
		Point target;
		float look = 0;
		bool backing = false; //drives in reverse this frame, the sweep looks behind
		float sweepHalf = 0; //half width the sweep casts with, the body's unless the manoeuvre swings its corners wider
		Turn turn = Turn::None;
		const char* reason = "";
	};

	//swept is the distance to the first thing in the way the lanes do not know of along the direction of travel, kFar when
	//clear: ahead when driving, behind when the plan reverses, where it limits the backing speed and stops it kStandoff short
	Command Drive(DriveState& state, const Road& road, uint8_t direction, const Plan& plan, const Station& at, const Pose& pose,
		float speed, const Vehicle& vehicle, float swept, float dt);
	//the steer that pursues a point from this pose, a mount by its rein
	float PursuitSteer(const Pose& pose, Point target, const Vehicle& vehicle, float speed);
	//the m/s a ride can still stop from inside room units at braking m/s²
	float StoppableSpeed(float room, float braking);
}
