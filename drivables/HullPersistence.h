#pragma once

struct NVSESerializationInterface;
namespace Drivables::HullPersistence
{
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 type, UInt32 version, UInt32 length);
}
