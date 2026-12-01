#pragma once

struct NVSESerializationInterface;
namespace Drivables::CompanionParachutes
{
	void Start(const UInt32* refs, UInt32 count);
	void Update(float dt);
	void Reset();
	void Suspend();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
}
