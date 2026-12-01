#pragma once

struct NVSESerializationInterface;

namespace Drivables
{
	struct Config;
	constexpr UInt8 kNuclearRackUninitialized = 255;
	struct VehPersist {
		float fuel;
		UInt8 tier;
		bool coolantInitialized = false;
		UInt8 nuclearRounds = kNuclearRackUninitialized;
	};

	VehPersist& Persist(UInt32 refID, const Config& config);
	bool HasVehicleHistory(UInt32 refID);
	bool IsVehicleLocked(UInt32 refID);

	namespace VehiclePersistence
	{
		void RefundFuel(UInt32 ownerID, float amount, float capacity);
		bool EmptyFuel(UInt32 refID);
		void SetLocked(UInt32 refID, bool locked);
		void Forget(UInt32 refID);
		void Transfer(UInt32 source, UInt32 destination);
		void Clear();
		bool Save(NVSESerializationInterface* ser);
		void LoadFuel(NVSESerializationInterface* ser, UInt32 length, UInt32 version = 1);
		void LoadLocks(NVSESerializationInterface* ser, UInt32 length);
	}
}
