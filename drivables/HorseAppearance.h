#pragma once

class TESObjectREFR;
struct NVSESerializationInterface;

namespace Drivables::HorseAppearance
{
	void ClearBases();
	void RegisterBase(UInt32 formID, bool tackVisibleByDefault);
	void FinishBaseRegistration();
	bool IsBase(UInt32 formID);
	void Queue3DLoaded(UInt32 refID, UInt32 rootID);
	void Update();
	//the mount's profile gives it a horse body that wears tack
	bool HasTack(TESObjectREFR* horse);
	bool SetTack(TESObjectREFR* horse, bool visible);
	bool TackVisible(TESObjectREFR* horse);
	//every horse reference seen this session, returns how many of out are set
	unsigned Known(UInt32* out, unsigned capacity);
	bool SetTetherBridle(TESObjectREFR* horse, bool tethered);
	void Forget(UInt32 refID);
	void Save(NVSESerializationInterface* ser);
	bool LoadRecord(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void PrepareLoad();
	void ClearPersistent(bool loadingSave);
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
}
