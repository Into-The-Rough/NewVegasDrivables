#pragma once
#include "Config.h"
#include "dynamics/AiSteering.h"

class TESObjectREFR;

//a hunter steers by sight, pure pursuit while the target is seen, road and ground routing while it is not

namespace Drivables::HuntRouting {
	constexpr float kSightPeriod = 0.25f; //seconds between sight rays
	constexpr float kUnseenHold = 1.5f; //seconds unseen before the hunt routes again
	constexpr float kEyeLift = 80.0f;
	constexpr float kTargetLift = 60.0f;
	constexpr float kClearFraction = 0.98f; //a ray reaching this far counts as unblocked
	constexpr float kProbeReach = 420.0f; //units ahead the far ground probes land
	constexpr float kDropDepth = 150.0f; //ground this far below the ride reads as a drop
	constexpr float kBadFeeler = 0.25f; //clear fraction a wall or drop ahead reads as
	constexpr float kArriveRadius = 150.0f; //routing this close to an unseen target hands to pursuit
	constexpr float kCellSize = 4096.0f;
	constexpr float kSimShare = 0.9f; //of the loaded grid's half width a hunter may fall behind before a haul
	constexpr float kVoidTime = 3.0f; //seconds without ground under any wheel before a haul
	constexpr float kHaulShare = 0.4f; //of the leash, how far behind the player the hunter reappears
	constexpr float kHaulCooldown = 10.0f;
	constexpr float kHaulTargetNear = 2000.0f; //the haul lands behind the player, so the target must be near them

	struct Haul {
		float voidTime = 0;
		float cooldown = 0;
	};

	//a car hunter routes by road and ground when it cannot see its target, everything else only pursues
	inline bool GroundHunter(const Config& c)
	{
		return IsMotorized(c) && !c.boat && !c.fixedWing && !UsesRotorcraftPresentation(c) && !IsVtolAircraft(c);
	}

	struct Sight {
		bool seen = false;
		bool lastClear = false;
		float timer = 0;
		float unseen = 0;
	};

	//the switch rule, sampled says a ray ran this tick and clear is its result
	inline void Observe(Sight& s, bool sampled, bool clear, float dt)
	{
		if (sampled) s.lastClear = clear;
		if (s.lastClear) {
			s.seen = true;
			s.unseen = 0;
			return;
		}
		s.unseen += dt;
		if (s.unseen >= kUnseenHold) s.seen = false;
	}

	//runs the sight ray on its period and returns whether the target is seen
	bool Update(Sight& s, TESObjectREFR* veh, const TESObjectREFR* target, float dt);
	//the far ground ahead folded into the pursuit feelers, a wall or a drop reads as an obstacle
	void FoldGround(TESObjectREFR* veh, float heading, AiSteering::PursuitFeelers& feelers);
	//a hunter outside the simulated cells, or standing on nothing, is put back behind the player out of view
	bool HaulBack(Haul& h, TESObjectREFR* veh, UInt32 targetID, float leash, const bool grounded[4], float dt);
}
