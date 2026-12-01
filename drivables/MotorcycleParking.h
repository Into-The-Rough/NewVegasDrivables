#pragma once
class TESObjectREFR;
struct NiVector3;
struct NVSESerializationInterface;

namespace Drivables::MotorcycleParking
{
	bool Ground(TESObjectREFR* vehicle, const NiVector3& point, float& z, bool stand = true);
	bool Park(TESObjectREFR* vehicle);
	bool Seat(TESObjectREFR* vehicle);
	//upright, at rest and on its tyres: it stays where it is with no stance taken
	bool Standing(TESObjectREFR* vehicle);
	bool Mount(TESObjectREFR* vehicle, unsigned riderID);
	bool Settle(TESObjectREFR* vehicle);
	void Present(TESObjectREFR* vehicle);
	void Forget(unsigned id);
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
}
