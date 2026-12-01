#pragma once

class TESObjectREFR;
struct NVSESerializationInterface;

namespace Drivables
{
	//actors disable now and delete after the process lets go; other refs delete immediately
	bool SafeDeleteSpawnedRef(TESObjectREFR* ref, float fuse = 2.0f);
	//the ref leaves the persistent cell, a no-op on one that is not persistent
	void ReleasePersistence(TESObjectREFR* ref);
	void RetainForRetirement(TESObjectREFR* ref);
	//the save/load flag is up, no actor may be disabled, deleted or moved
	bool SaveLoadWindowOpen();
	UInt32 SpawnedActorWorld();
	void SaveDoomedSurrogates(NVSESerializationInterface* ser, UInt32 base);

	namespace SpawnRetirement
	{
		void Update(float dt);
		void Reset(bool loadingSave);
	}
}
