#pragma once

class Actor;
class InterfaceManager;
class OSInputGlobals;
class PlayerCharacter;
class TESObjectREFR;
struct NVSESerializationInterface;
struct NiVector3;

namespace Drivables::CowboyLasso {
	void Bind(UInt8 modIndex);
	UInt32 WeaponRefID();
	bool IsLassoWeapon(UInt32 formID);
	bool EquippedAndDrawn(PlayerCharacter* pc);
	bool Active();
	bool ProtectedActor(Actor* actor);
	bool HorseHasStowedCaptive(UInt32 horseRefID);
	bool Carrying();
	//the tied captive lying in this car's boot, zero for none
	bool InBoot(UInt32 actorID);
	UInt32 BootCaptive(UInt32 vehicleRefID);
	Actor* BootActor(UInt32 vehicle, bool detach);
	void Stored(UInt32 vehicle, UInt32 captive, bool disabled, bool addedPersistence);
	bool BootPersistence(UInt32 vehicle);
	bool BootStored(UInt32 vehicle);
	void OweHorse(UInt32 id, UInt32 base, bool rollback);
	bool StowCarriedInBoot(TESObjectREFR* vehicle);
	bool OwnsHorseMovement(UInt32 horseRefID);
	bool ApplyHorseMove(Actor* horse, float dt, NiVector3* delta);
	void LimitPlayerStep(Actor* actor, NiVector3* delta);

	void InjectInput(OSInputGlobals* input);
	void UpdateMounted(PlayerCharacter* pc, bool aimHeld, bool fireHeld,
		bool firePressed, float dt, bool suppressAim);
	void Update(float dt, InterfaceManager* ui);
	void ApplyPoseAndVisuals(PlayerCharacter* pc);

	bool TryActivateNpc(Actor* npc);
	bool TryActivateHorse(Actor* horse);
	void UpdateCrosshairPrompt(TESObjectREFR* xref);

	void Forget(UInt32 refID);
	void OnVehicleDestroyed(UInt32 vehicleRefID, bool explosive);
	void BeginLoad();
	void OnPostLoad(bool succeeded);
	void OnWorldReset();
	void LoadReleases(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void LoadCatch(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
}
