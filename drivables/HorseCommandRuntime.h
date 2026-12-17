#pragma once

struct NVSESerializationInterface;
namespace Drivables
{
	bool HorseCommandCanUseInventory(Actor* horse);
	void ClearHorseFollowPackage(bool stopPackage, const char* reason);
	void ReleaseHorseWaitForThreat(UInt32 refID);
	void EraseHorseWait(UInt32 refID, bool restore);
	void StopHorseFeeding(bool stopAnimation, const char* reason);
	void UpdateHorseCommands(float dt, InterfaceManager* ui);
	void RebuildHorseCommandRuntime();
	void ResetHorseCommandRuntime();
	void ProcessHorseCommandAction(InterfaceManager* ui);
	bool QueueHorseCommandActivation(Actor* horse);
	bool OpenMountedHorseCommandMenu(Actor* horse);
	void UpdatePendingHorseActivation(InterfaceManager* ui);
	UInt32 HorseFollowRefID();
	UInt32 HorseFeedingRefID();
	void ForgetPendingHorseActivation(UInt32 refID);
	void SuspendHorseFollowForWhistle(UInt32 refID);
	void ReleaseHorseWaitForInteraction(UInt32 refID);
	bool HorseWaitOwnsRestraint(UInt32 refID);
	bool HorseActivationPending(UInt32 refID);
	//the player is busy with this horse, mounting, whistling, feeding, petting or riding, a
	//standing hold lets go for the duration
	bool HorseInteractionActive(UInt32 refID);
}
