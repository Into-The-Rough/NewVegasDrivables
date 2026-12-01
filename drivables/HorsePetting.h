#pragma once

struct NVSESerializationInterface;
namespace Drivables
{
	const char* HorsePettingReason(Actor* horse);
	void InjectHorsePettingInput(OSInputGlobals* input);
	void LimitHorsePetApproachStep(Actor* actor, NiVector3* delta);
	void StopHorsePetting(bool completed, const char* reason);
	bool BeginHorsePetting(Actor* horse, bool taming = false);
	void UpdateHorsePetting(float dt, InterfaceManager* ui);
	bool HorsePettingActive(UInt32 refID);
	UInt32 HorsePettingRefID();
	void InterruptHorsePetting(UInt32 refID);
	void ClearSavedHorsePetting();
	void ResetHorsePetIdleStop();
	void SaveHorsePetting(NVSESerializationInterface* ser);
	void LoadHorsePetting(NVSESerializationInterface* ser);
	void FinishHorsePetLoad(bool succeeded);
	void SuppressMappedControl(OSInputGlobals* input, ControlCode control);
	void SuppressMappedControlDevices(OSInputGlobals* input, ControlCode control,
		bool keyboard, bool mouseInput, bool controller);
}
