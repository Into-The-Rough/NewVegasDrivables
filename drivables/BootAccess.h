#pragma once

class Actor;
class OSInputGlobals;
class TESObjectREFR;
struct NVSESerializationInterface;

//the player's use of a car's boot: the lid lifted by hand, the car's storage under it, and one body lying in it.
//a tied captive is the lasso's, laid in from the shoulder. a dead body is let go of over the open boot and held there
//by the seated corpse's springs
namespace Drivables::BootAccess {
	bool Pin(Actor* actor);
	void Unpin(Actor* actor);
	bool Occupied(UInt32 vehicle);
	bool Holding(UInt32 actorID);
	bool Pending(UInt32 vehicle);
	bool RestoreOrphan(Actor* actor, bool addedPersistence);
	bool Store(UInt32 vehicle);
	void CancelStore(UInt32 vehicle);
	bool Restore(UInt32 vehicle);
	UInt32 Contents(UInt32 vehicle);
	bool PrepareScrap(TESObjectREFR* vehicle, TESObjectREFR* releaseAt = nullptr);
	bool Scrap(TESObjectREFR* vehicle);
	void CancelScrap(TESObjectREFR* vehicle);
	bool Scrapping(UInt32 vehicle);
	bool Escape(UInt32 vehicle, UInt32 captive);
	//the player activated this hull, true when the boot took the press
	bool Activate(TESObjectREFR* vehicle);
	void Prompt(TESObjectREFR* crosshair);
	void InjectInput(OSInputGlobals* input);
	void Update(float dt);
	void Forget(UInt32 refID);
	void BeginLoad();
	void OnPostLoad(bool succeeded);
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
}
