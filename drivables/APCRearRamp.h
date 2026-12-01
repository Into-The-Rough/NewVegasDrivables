#pragma once

class TESObjectREFR;
struct NVSESerializationInterface;

namespace Drivables::APCRearRamp
{
	bool Supports(TESObjectREFR* vehicle);
	bool IsOpen(UInt32 vehicleID);
	bool Toggle(TESObjectREFR* vehicle, const char** error = nullptr);
	bool CloseForMount(TESObjectREFR* vehicle, const char** error = nullptr);
	bool BlocksMovement(UInt32 vehicleID);
	void Update(float dt);
	void Forget(UInt32 vehicleID);
	void Reset();
	void Save(NVSESerializationInterface* serialization);
	void Load(NVSESerializationInterface* serialization, unsigned version, unsigned length);
}
