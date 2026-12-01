#pragma once

struct NVSESerializationInterface;
namespace Drivables
{
	UInt32 DoorProfileID(TESObjectREFR* vehicle);
	UInt8 MissingDoorMask(UInt32 refID);
	void ApplyDoorDamageState(TESObjectREFR* vehicle);
	void RestoreDoorDamageState(TESObjectREFR* vehicle);
	void UpdateDetachedDoorProps(float dt);
	void ClearDetachedDoorProps();
	bool DoorHitCheck(TESObjectREFR* vehicle, const NiVector3& hit, Projectile* projectile);
	void ForgetDoorDamage(UInt32 refID);
	void TransferDoorDamage(UInt32 source, UInt32 destination);
	UInt32 ClearDoorDamage(UInt32* refs = nullptr, UInt32 capacity = 0);
	void SaveDoorDamage(NVSESerializationInterface* ser);
	void LoadDoorDamage(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void ApplyLoadedDoorDamage();
}
