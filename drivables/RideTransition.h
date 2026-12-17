#pragma once
#include "Config.h"
#include "drivables/DoorAnimation.h"

class TESObjectREFR;
class OSInputGlobals;
struct NiVector3;

namespace Drivables::RideTransition
{
	constexpr UInt32 kCarDismountAudioPhase = 8;
	struct State
	{
		UInt32 phase = 0;
		float timer = 0;
		UInt32 vehicleID = 0;
		UInt8 doorMask = (UInt8)DoorAnimation::kFrontLeft;
		bool enteringCar = false;
		bool exitingCar = false;
		bool acted = false;
	};
	struct EntrySnapshot
	{
		UInt32 phase;
		float timer;
		bool acted;
		UInt32 vehicleID;
		UInt8 doorMask;
		bool enteringCar;
	};
	void Begin(State& state, TESObjectREFR* vehicle, bool atDoor = false, bool prepared = false);
	void PollReadiness(State& state);
	void Update(State& state, float dt);
	void BeginExit(State& state);
	void ArmExit(State& state);
	bool CompleteCarExit(State& state);
	void Finish(State& state);
	void FinishFrame(State& state, float dt);
	void UpdateAiRecovery(State& state, float dt);
	void FinishAiRecovery(State& state);
	void ApplyCarDoors(const State& state);
	bool OwnsDoors(const State& state);
	void ApplyDoorPose(const State& state, float open);
	bool DoorSoundAllowed(TESObjectREFR* vehicle, UInt8 requestedMask);
	void InjectApproachInput(OSInputGlobals* input);
	bool Requested(const State& state, UInt32 vehicleID);
	bool FromRight();
	float StandingExitYaw();
	float HorseExitPhase(UInt32 vehicleID, NiVector3& landing);
	void SuspendApproach();
	void ResetRequest();
	void ResetForWorld(State& state);
	EntrySnapshot CaptureEntry(const State& state);
	void RestoreEntry(State& state, const EntrySnapshot& entry);
	void ArmRecovery(State& state);
}
