#pragma once
struct NVSESerializationInterface;
namespace Drivables::HorseDroppings
{
	void Observe(unsigned horseID);
	void Update(float dt, bool gameplay);
	void Completed(unsigned horseID);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void Reset();
}
