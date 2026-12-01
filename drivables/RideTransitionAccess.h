#pragma once
#include "Config.h"

class Actor;
class PlayerCharacter;
class TESObjectREFR;
struct NiVector3;

namespace Drivables::RideTransitionAccess
{
	struct Ride { bool driving, ai; UInt32 vehicleID; };
	Ride ReadRide();
	const Config& CurrentConfig();
	const Config& DefaultConfig();
	bool MenuPaused();
	TESObjectREFR* CrosshairRef();
	bool DeferAiHandover(TESObjectREFR* vehicle, const Config* config);
	bool MountAvailable(Actor* mount);
	void SetRevealFrames(UInt32 frames);
	void CullPlayer(PlayerCharacter* player, bool culled);
	void HoldControls(PlayerCharacter* player);
	void ReleaseControls(PlayerCharacter* player);
	void ShowName(TESObjectREFR* vehicle);
	void ClearRecoveryCompletion();
	void SilenceTyres();
	bool BeginExitAudio();
	float CarDoorOpen(PlayerCharacter* player);
	float CarRate();
	void CommitEntry(TESObjectREFR* vehicle, float dt);
	void CommitExit(PlayerCharacter* player, bool cinematic, const NiVector3* exit, float dt);
	void CommitCarExit(PlayerCharacter* player, const NiVector3* exit, float yaw, bool cameraLerp);
	void CommitRecovery(float progress);
	void CommitAiRecovery();
	void CommitCompanionExit();
}
