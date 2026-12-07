#pragma once

struct NVSESerializationInterface;
namespace Drivables::HullPersistence
{
	constexpr UInt32 kRecordVersion = 4;
	float UpgradeHealth(UInt32 version, UInt32 builtinLow, float hp, float currentMax, float actorMax = 0);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 type, UInt32 version, UInt32 length);
}
