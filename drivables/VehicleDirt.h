#pragma once

struct NVSESerializationInterface;
class TESObjectREFR;

namespace Drivables::VehicleDirt
{
	//a driven step's wheel contacts, from any session thread
	void Drive(UInt32 refID, float x, float y, float z, unsigned dustyWheels, unsigned groundedWheels, float dt);
	void Update(float dt, bool enabled);
	//the vehicle's model carries a dust skin
	bool Supports(TESObjectREFR* vehicle);
	//a part shot off a car keeps the car's dust until the part is gone, never saved
	void Inherit(UInt32 partRefID, UInt32 vehicleRefID);
	float Amount(UInt32 refID);
	//console/main thread; the normal update applies the new saved amount
	bool SetForDebug(UInt32 refID, float percent);
	bool Wash(UInt32 refID);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void Reset();
}
