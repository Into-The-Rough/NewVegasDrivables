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
	inline bool IsMountMovingTurn(UInt8 clip)
	{
		return clip == HorseMount::kSoloTrotLeft135 || clip == HorseMount::kSoloTrotRight135
			|| clip == HorseMount::kSoloCanterLeft135 || clip == HorseMount::kSoloCanterRight135;
	}

	inline void GatherMountTurn(LivingMount::Input& command, const MountSolo::State& state, float walkSpeed)
	{
		if (!IsMountMovingTurn(state.livingMountSolo) || state.livingMountSoloTimer <= 0 || walkSpeed <= 0) return;
		if (command.cap <= 0 || command.cap > walkSpeed) command.cap = walkSpeed;
	}

	inline bool IsMountWalkEndClip(UInt8 clip)
	{
		return clip == HorseMount::kSoloWalkEndLeft || clip == HorseMount::kSoloWalkEndRight;
	}
	inline bool IsMountKickClip(UInt8 clip)
	{
		return clip == HorseMount::kSoloAttackFrontLegs || clip == HorseMount::kSoloAttackBackLeg
			|| clip == HorseMount::kSoloAttackBackLegs || clip == HorseMount::kSoloAttackBackLegRight;
	}
	inline bool IsMountHornClip(UInt8 clip)
	{
		return clip == HorseMount::kSoloMountHorn || clip == HorseMount::kSoloMountHornRun;
	}
	//the mount plants its feet for a kick or its standing horn clip
	inline bool IsMountStandClip(UInt8 clip)
	{
		return IsMountKickClip(clip) || clip == HorseMount::kSoloMountHorn;
	}
}
