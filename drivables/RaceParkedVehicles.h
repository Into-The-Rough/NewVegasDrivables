#pragma once

struct NVSESerializationInterface;

namespace Drivables::RaceParkedVehicles
{
	bool Clear(unsigned id);
	void Restore();
	void Update();
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
}
