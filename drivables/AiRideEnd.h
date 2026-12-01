#pragma once
#include <cmath>

class Actor;
class TESObjectREFR;
struct NiVector3;

namespace Drivables
{
	struct Config;
}

namespace Drivables::AiRideEnd
{
	enum Action : unsigned char { kContinue, kHold, kStepOff, kStop };

	//the one end reason navigation reports for an arrival in its active mode
	inline const char kArrivedReason[] = "arrived";

	struct Pending
	{
		bool reason = false;
		bool driverLost = false;
		bool holdAtDestination = false;
		bool intentEnabled = false;
		bool arrival = false;
		bool dismounting = false;
		bool canStepOff = false;
		//the player sits in this ride as a passenger
		bool playerAboard = false;
	};

	constexpr Action Decide(const Pending& ride)
	{
		if (!ride.reason) return kContinue;
		if (ride.dismounting && ride.canStepOff) return kContinue;
		//a driver carrying the player waits where it arrives, as a package's rider does
		if (ride.arrival && !ride.driverLost && (ride.playerAboard || (ride.holdAtDestination && ride.intentEnabled)))
			return kHold;
		return ride.canStepOff ? kStepOff : kStop;
	}

	struct Pair
	{
		bool livingMount = false;
		bool riderSeated = false;
		bool climbing = false;
		bool riderAlive = false;
		bool mountAlive = false;
		bool submerged = false;
		bool pullingUp = false;
	};

	//a step off needs a seated rider who can stand and a mount standing on something, a vehicle's
	//rider gets out only at the end of a pull up
	constexpr bool CanStepOff(const Pair& pair)
	{
		return (pair.livingMount || pair.pullingUp) && pair.riderSeated && !pair.climbing
			&& pair.riderAlive && pair.mountAlive && !pair.submerged;
	}

	struct Holder
	{
		bool aiRide = false;
		bool rider = false;
		bool companion = false;
		bool race = false;
	};

	//an npc's ride hands over to the player, a companion keeps its temporary horse, a race its mounts
	constexpr bool HandsOver(const Holder& ride)
	{
		return ride.aiRide && ride.rider && !ride.companion && !ride.race;
	}

	//the ride restrains a horse its npc rides, the handover takes it from that state
	constexpr bool Takeable(bool available, bool startStateSupported, bool handsOver)
	{
		return available || (startStateSupported && handsOver);
	}

	//the player's handover outranks every pending reason but a lost driver, whose ride careens
	constexpr bool ClaimsEnd(bool handover, bool driverLost)
	{
		return handover && !driverLost;
	}

	//the player climbs on from the nearer side unless the ini forces the right
	constexpr bool PlayerMountsRight(bool forceRight, float leftDistance2, float rightDistance2)
	{
		return forceRight || rightDistance2 < leftDistance2;
	}

	//a rider handing over steps off on the side the player will not climb from, any other on its climb side
	constexpr bool StepOffRight(bool climbedRight, bool handover, bool playerMountsRight)
	{
		return handover ? !playerMountsRight : climbedRight;
	}

	//units the player may stray from a ride whose rider is stepping off for him
	constexpr float kHandoverReach = 1000.0f;

	struct Claimant
	{
		bool present = false;
		bool alive = false;
		bool riding = false;
		bool mounting = false;
		bool sameSpace = false;
		float distance = 0;
	};

	//the handover mounts a player still on foot beside the ride, otherwise it lapses
	constexpr bool HandoverFires(const Claimant& player)
	{
		return player.present && player.alive && !player.riding && !player.mounting
			&& player.sameSpace && player.distance <= kHandoverReach;
	}

	//reason codes match RideEndReason, stopped is the unresolved default
	constexpr unsigned char ResolveReason(unsigned char reason, bool arrived)
	{
		constexpr unsigned char kArrived = 0, kAborted = 1, kStopped = 2;
		return reason == kStopped ? (arrived ? kArrived : kAborted) : reason;
	}

	constexpr bool Careens(unsigned char reason) { return reason == 3; }

	struct Point { float x = 0, y = 0, z = 0; };
	struct Exit { Point at; float yaw = 0; bool stood = false; };

	constexpr float kStandLift = 5.0f;
	constexpr float kSideLift = 20.0f;
	constexpr float kSideClearance = 40.0f;

	inline Exit Choose(bool standValid, Point stand, float standYaw, Point ride, float heading,
		float sideOffset, bool otherSide = false)
	{
		Exit exit;
		if (standValid) {
			exit.at = { stand.x, stand.y, stand.z + kStandLift };
			exit.yaw = standYaw;
			exit.stood = true;
			return exit;
		}
		float side = sideOffset + kSideClearance;
		if (otherSide) side = -side;
		exit.at = { ride.x + sinf(heading - 1.5708f) * side,
			ride.y + cosf(heading - 1.5708f) * side, ride.z + kSideLift };
		return exit;
	}

	//the rider stands on the higher of the ground and the water surface under the exit
	inline float Settle(float z, bool ground, float groundZ, bool water, float waterZ)
	{
		ground = ground && std::isfinite(groundZ);
		water = water && std::isfinite(waterZ);
		if (!ground && !water) return z;
		float floor = ground ? groundZ : waterZ;
		if (water && waterZ > floor) floor = waterZ;
		return floor + kStandLift;
	}

	//a mount's rider stands where it steps down, a vehicle's where its exit clip left its feet, else beside the ride
	Exit Place(Actor* rider, TESObjectREFR* vehicle, const Config& config,
		const NiVector3& lastRide, float heading, bool mountRight, bool exitClip, bool otherSide = false);
	//the ride whose rider is put down on the far side at its next exit, 0 for none: set round the one stop that needs it
	void ExitOther(unsigned vehicleID);
	//the height a rider stands at over this spot, z kept when nothing is found under it
	float StandHeight(Actor* rider, TESObjectREFR* vehicle, float x, float y, float z);
	//the current bank's mount gets back the life state it had before the ride restrained it
	void RestoreMountLifeState();
	//the save writes the current bank's mount with its own life state, the ride goes on
	void LendMountLifeStateForSave();
	//the ride's restraint, a lent state is taken back without the parking side effects
	void HoldMountRestrained(Actor* mount);
	//the player as a claimant of this ride right now
	Claimant ReadClaimant(unsigned long rideID);
	//the side a rider handing this mount to the player steps off, the climb side when unmeasurable
	bool HandoverStepOffRight(TESObjectREFR* mount, const Config& config, bool climbedRight);
}
