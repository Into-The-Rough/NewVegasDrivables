#include "nvse/GameAPI.h"
#include "nvse/PluginAPI.h"
#include "Config.h"
#include "OneBody.h"
#include "VehiclePersistence.h"
#include "Log.h"
#include <map>
#include <set>
#include <cstdlib>
#include <cmath>

namespace Drivables
{
	static std::map<UInt32, VehPersist> s_persist;
	static std::set<UInt32> s_lockedVehicles;

	bool HasVehicleHistory(UInt32 refID)
	{
		return s_persist.count(refID) != 0;
	}

	VehPersist& Persist(UInt32 refID, const Config& c)
	{
		//onebody fuel and tier belong to the persistent hull
		if (c.oneBody)
			if (UInt32 hullID = OneBody::HullFor(refID)) refID = hullID;
		auto it = s_persist.find(refID);
		if (it == s_persist.end()) {
			VehPersist p;
			float range = c.fuelCap - 34.0f;
			if (range < 0) range = c.fuelCap * 0.5f;
			p.fuel = 4.0f + (rand() % 1000) * 0.001f * range;	//random reserve from 4 to capacity minus 30
			p.tier = 1;
			it = s_persist.insert({ refID, p }).first;
		}
		if (c.reactorCoolant && !it->second.coolantInitialized) {
			//legacy fuel was unused on the corvega; initialise coolant only once
			it->second.fuel = c.fuelCap;
			it->second.coolantInitialized = true;
			Log("coolant: initialised %08X to %.1f", refID, c.fuelCap);
		}
		return it->second;
	}

	bool IsVehicleLocked(UInt32 vehRefID)
	{
		return s_lockedVehicles.count(vehRefID) != 0;
	}

	void VehiclePersistence::RefundFuel(UInt32 ownerID, float amount, float capacity)
	{
		auto found = s_persist.find(ownerID);
		if (found == s_persist.end() || !std::isfinite(amount) || amount <= 0
			|| !std::isfinite(capacity) || !std::isfinite(found->second.fuel)) return;
		float room = capacity - found->second.fuel;
		if (room > 0) found->second.fuel += amount < room ? amount : room;
	}

	bool VehiclePersistence::EmptyFuel(UInt32 refID)
	{
		auto found = s_persist.find(refID);
		return found != s_persist.end() && found->second.fuel == 0;
	}

	void VehiclePersistence::SetLocked(UInt32 refID, bool locked)
	{
		if (locked) s_lockedVehicles.insert(refID);
		else s_lockedVehicles.erase(refID);
	}

	void VehiclePersistence::Forget(UInt32 refID)
	{
		s_persist.erase(refID);
	}

	void VehiclePersistence::Transfer(UInt32 source, UInt32 destination)
	{
		auto found = s_persist.find(source);
		if (found == s_persist.end()) return;
		s_persist[destination] = found->second;
		s_persist.erase(found);
	}

	void VehiclePersistence::Clear()
	{
		s_persist.clear();
		s_lockedVehicles.clear();
	}

	bool VehiclePersistence::Save(NVSESerializationInterface* ser)
	{
		if (!ser->OpenRecord('DRVP', 3)) return false;
		ser->WriteRecord32((UInt32)s_persist.size());
		for (auto& kv : s_persist) {
			ser->WriteRecord32(kv.first);
			ser->WriteRecordData(&kv.second.fuel, 4);
			ser->WriteRecord8(kv.second.tier);
			ser->WriteRecord8(kv.second.coolantInitialized ? 1 : 0);
			ser->WriteRecord8(kv.second.nuclearRounds);
		}
		if (ser->OpenRecord('DRVL', 1)) {
			ser->WriteRecord32((UInt32)s_lockedVehicles.size());
			for (UInt32 id : s_lockedVehicles) ser->WriteRecord32(id);
		}
		return true;
	}

	void VehiclePersistence::LoadFuel(NVSESerializationInterface* ser, UInt32 length, UInt32 version)
	{
		if (version != 1 && version != 2 && version != 3) {
			Log("persist: rejected DRVP version %u", version);
			return;
		}
		if (length < sizeof(UInt32)) {
			Log("persist: rejected truncated DRVP record length %u", length);
			return;
		}
		UInt32 count = ser->ReadRecord32();
		const UInt32 rowSize = sizeof(UInt32) + sizeof(float) + sizeof(UInt8) + (version >= 2 ? 1 : 0) + (version >= 3 ? 1 : 0);
		if (count > (length - sizeof(UInt32)) / rowSize) {
			Log("persist: rejected malformed DRVP count %u length %u", count, length);
			return;
		}
		for (UInt32 i = 0; i < count; i++) {
			UInt32 refID = ser->ReadRecord32();
			VehPersist p;
			ser->ReadRecordData(&p.fuel, 4);
			p.tier = ser->ReadRecord8();
			if (version >= 2) p.coolantInitialized = ser->ReadRecord8() != 0;
			if (version >= 3) p.nuclearRounds = ser->ReadRecord8();
			UInt32 resolved;
			if (ser->ResolveRefID(refID, &resolved)) {
				//rows keyed by a migrated creature follow it to its hull
				if (UInt32 hullID = OneBody::MigratedHullFor(resolved))
					resolved = hullID;
				s_persist[resolved] = p;
			}
		}
		Log("loaded %u vehicle persist entries", count);
	}

	void VehiclePersistence::LoadLocks(NVSESerializationInterface* ser, UInt32 length)
	{
		if (length < sizeof(UInt32)) {
			Log("persist: rejected truncated DRVL record length %u", length);
			return;
		}
		UInt32 count = ser->ReadRecord32();
		if (count > (length - sizeof(UInt32)) / sizeof(UInt32)) {
			Log("persist: rejected malformed DRVL count %u length %u", count, length);
			return;
		}
		for (UInt32 i = 0; i < count; i++) {
			UInt32 refID = ser->ReadRecord32();
			UInt32 resolved;
			if (ser->ResolveRefID(refID, &resolved))
				s_lockedVehicles.insert(resolved);
		}
		Log("loaded %u locked vehicles", count);
	}

}
