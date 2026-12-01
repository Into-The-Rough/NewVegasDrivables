#pragma once

class Actor;
class TESObjectREFR;
class Projectile;
struct NiVector3;
#include "HullShots.h"

namespace Drivables::SealedCab {
	//a ghosted ai driver seated and paired inside a closed hull: detected, fought, every hit lands on the hull
	void InitHooks(UInt32 mainThreadId);
	bool Seal(Actor* driver, TESObjectREFR* vehicle);
	void Unseal(UInt32 driverID, Actor* driver, const char* reason);
	//a seated passenger body in a closed cab, hit the way the sealed driver is, never offered to the engine's detection
	bool SealOccupant(Actor* occupant, TESObjectREFR* vehicle, UInt32 seat);
	void UnsealOccupant(UInt32 occupantID, const char* reason);
	//an occupant enemies fight in its seat, never ghosted, hit only through an opening
	bool CanSealTarget();
	bool SealTarget(Actor* occupant, TESObjectREFR* vehicle);
	void UnsealTarget(UInt32 occupantID, const char* reason);
	//the driver or a passenger
	bool IsSealed(UInt32 occupantID);
	bool IsSealedVehicle(UInt32 vehicleID);
	//an impact the engine accepted, an opening shot ends unless it is on its sealed occupant
	void ShotContact(Projectile* projectile, TESObjectREFR* ref, const NiVector3& contact);
	//a ray result on a hull, false lets the round on toward the seated occupant it meets first or through an empty opening
	bool RayContact(Projectile* projectile, TESObjectREFR* hull, const NiVector3& origin, const NiVector3& contact,
		const HullShots::RayHits& hits, float fraction, UInt32* occupantOut = nullptr);
	//rounds that reach this occupant of a ride's open seat are spent on its hull, all but the share left over
	void Cover(UInt32 occupantID, UInt32 vehicleID, float share);
	void Reset();
}
