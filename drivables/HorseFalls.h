#pragma once
#include "HorseFall.h"

class Actor;
class bhkCharacterController;
struct NiVector3;
struct NVSESerializationInterface;

namespace Drivables::HorseFalls
{
	constexpr unsigned kEventCapacity = 32;
	struct Event
	{
		HorseFall::Sample before, after;
		HorseFall::Impact impact;
		float restoredZ = 0;
	};
	bool InitHooks(bool knockAnimationGuard);
	//the knockdown checks refuse seated occupants only once the hooks are in
	bool KnockRefusalReady();
	void SetRidden(unsigned refID, bool resume = false);
	HorseFall::Sample BeforeMove(Actor* actor, bhkCharacterController* controller,
		float dt, NiVector3* delta);
	void AfterMove(Actor* actor, bhkCharacterController* controller,
		const HorseFall::Sample& before, float dt, bool jump);
	bool TakeEvent(Actor* horse, Event& event, unsigned& cursor);
	HorseFall::Sample Read(Actor* actor, bhkCharacterController* controller);
	HorseFall::Flight FlightFor(const HorseFall::Sample& sample, float dt);
	bool BeginCrash(Actor* horse);
	bool Holds(unsigned refID);
	bool Ridden(unsigned refID);
	//a ride striking the ridden horse, resolved by the ride as a crash or a stumble
	bool Strike(Actor* horse, HorseFall::Vector launch, bool knock);
	void Push(Actor* actor, HorseFall::Vector velocity, float side, float heading);
	void Update(float dt);
	void OnWorldReset(bool loading);
	void PrepareLoad();
	void Save(NVSESerializationInterface* ser);
	bool IsCrashRecord(unsigned version, unsigned length);
	void LoadRecord(NVSESerializationInterface* ser, unsigned version, unsigned length);
	void OnPostLoad(bool succeeded);
	void ClearPersistent(bool loading);
}
