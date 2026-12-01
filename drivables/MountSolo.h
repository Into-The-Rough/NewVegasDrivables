#pragma once
#include "LivingMount.h"
struct NiVector3;
#include "HorseMount.h"
class Actor;
class PlayerCharacter;
namespace Drivables { struct Config; }
namespace Drivables::MountSolo
{
	struct State
	{
		UInt8 livingMountSolo = 0xFF;		//horse-only transition or turn clip in flight
		float livingMountSoloTimer = 0;
		float livingMountSoloCooldown = 0;
		UInt8 livingMountSoloHold = 0;		//movement group presented under the solo clip
		float livingMountSoloRate = 0;		//degrees per second the solo turn sweeps
		bool livingMountSoloSweepReleased = false; //a turn sweep ended this frame, its rate is not carried on
		float livingMountSoloFrequency = 1.0f;
		float livingMountSoloLength = 0;
		bool livingMountSoloStruck = false;	//a kick clip has delivered its hit
		bool livingMountKickKeyDown = false;
		float livingMountSinceOverlay = 0;
		const char* livingMountLastOverlay = "none";
		bool livingMountActionWasLocked = false;
	};
	struct Input
	{
		UInt32 mountPhase;
		UInt8 currentGroup;
		UInt32 locomotionGroup;
		bool actionLocked, patActive, onGround, inAir, jumping, swimming, rearReady, viewSteer;
		float panic;
		float viewYaw; //the yaw the reins follow
	};
	float Update(State& state, Actor* mount, PlayerCharacter* rider, const Config& config,
		const LivingMount::State& motion, const LivingMount::Input& command, Input input, float dt);
}
namespace Drivables
{
	inline bool IsMountWalkEndClip(UInt8 clip)
	{
		return clip == HorseMount::kSoloWalkEndLeft || clip == HorseMount::kSoloWalkEndRight;
	}
	inline bool IsMountKickClip(UInt8 clip)
	{
		return clip == HorseMount::kSoloAttackFrontLegs || clip == HorseMount::kSoloAttackBackLeg
			|| clip == HorseMount::kSoloAttackBackLegs || clip == HorseMount::kSoloAttackBackLegRight;
	}
}
