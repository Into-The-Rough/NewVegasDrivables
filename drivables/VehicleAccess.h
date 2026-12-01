#pragma once

class TESObjectREFR;
class TESForm;
class Actor;
struct NVSESerializationInterface;

namespace Drivables::VehicleAccess
{
	const char* MountRefusal(UInt32 refID);
	bool SetFault(UInt32 refID, const char* text);
	bool SetRestoration(UInt32 refID, TESForm* part, UInt32 repair);
	UInt32 RestorationPart(UInt32 refID, UInt32& repair);
	const char* Fault(UInt32 refID);
	const char* Prompt(TESObjectREFR* vehicle, const char* normal);
	//the owner the player took this ride from, a car's own entry or the horse ledger, 0 when not stolen
	UInt32 StolenFrom(UInt32 refID);
	bool NpcMayUse(TESObjectREFR* vehicle, Actor* driver);
	//a script may put the player's companion at the wheel of a ride the player owns
	bool LentToCompanion(TESObjectREFR* vehicle, Actor* driver);
	bool IsRetained(UInt32 refID);
	void Mounted(UInt32 refID);
	bool GiveToPlayer(UInt32 refID);
	void Update();
	UInt32 CopyRetainedAfter(UInt32 after, UInt32* ids, UInt32 capacity);
	void Forget(UInt32 refID);
	void Save(NVSESerializationInterface* ser);
	bool IsLegacyRecord(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void PrepareLoad();
	void OnWorldReset(bool loadingSave);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loadingSave);
}
