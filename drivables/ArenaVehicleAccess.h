#pragma once

struct NVSESerializationInterface;

namespace Drivables::ArenaVehicleAccess
{
	constexpr unsigned kRecordType = 'DTDU';
	bool IsLoan(unsigned ref);
	const char* Refusal(unsigned base);
	const char* Status(unsigned base);
	bool MayTravel(unsigned base, unsigned destinationWorld);
	//a loan reference stays in the arena whatever its base
	bool MayTravel(unsigned ref, unsigned base, unsigned destinationWorld);
	void Update();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
