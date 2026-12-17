#pragma once

class Actor;
class TESObjectREFR;
class InterfaceManager;
class OSInputGlobals;
struct NiVector3;
struct NVSESerializationInterface;

namespace Drivables::HorseLead {
	//the mount has the rein nodes a lead rope hangs from
	bool Leadable(TESObjectREFR* horse);
	const char* BeginReason(Actor* horse);
	bool Begin(Actor* horse);
	void Stop(const char* reason, bool showMessage = false, const char* message = nullptr);
	bool Active();
	bool Active(UInt32 horseRefID);
	UInt32 HorseRefID();
	bool OwnsMovement(UInt32 horseRefID);
	bool ApplyMove(Actor* actor, float dt, NiVector3* delta);
	void InjectInput(OSInputGlobals* input);
	void LimitPlayerStep(Actor* actor, NiVector3* delta);
	void Update(float dt, InterfaceManager* ui);
	bool HitchToPost(TESObjectREFR* post);
	void Interrupt(UInt32 horseRefID, const char* reason);
	void BeginLoad();
	void OnPostLoad(bool succeeded);
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void OnWorldReset();
}
