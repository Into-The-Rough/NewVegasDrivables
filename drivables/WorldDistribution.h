#pragma once
#include "Config.h"

struct NVSESerializationInterface;

namespace Drivables::WorldDistribution
{
	void Bind(UInt8 modIndex);
	void Update(const Config& config);
	void UpdateRecovery(float dt);
	bool RecoverRestored(UInt32 refID, bool commit);
	void Claim(UInt32 refID);
	void Scrap(UInt32 refID);
	//the placed world vehicle whose base is this form, 0 when none is placed
	UInt32 PlacedRefForBase(UInt32 baseFormID);
	UInt32 RepairRequirement(UInt32 refID);
	UInt32 RestorationCount(UInt32 refID, UInt32 partID);
	bool AlienRecovered();
	bool AlienRepairAvailable(UInt32 refID);
	bool FinishAlienRepair(UInt32 refID);
	bool DeathCarRepairAvailable(UInt32 refID);
	bool FinishDeathCarRepair(UInt32 refID);
	bool CoveredRepairAvailable(UInt32 refID);
	bool FinishCoveredRepair(UInt32 refID);
	bool HighwaymanRepairAvailable(UInt32 refID);
	bool FinishHighwaymanRepair(UInt32 refID);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
