#pragma once
#include "dynamics/BodyDent.h"

class TESObjectREFR;
class Projectile;
namespace BumperContact { struct Contact; }

namespace Drivables::BodyDeformation
{
	struct MeleeHit {
		UInt32 id=0, identity=0, baseID=0, root=0, shape=0;
		unsigned tick=0, generation=0;
		BodyDent::Vector point{}, inward{};
	};
	struct Shot {
		MeleeHit surface{};
		float damage=0;
		bool fuelCap=false;
	};
	Shot CaptureShot(Projectile* projectile, TESObjectREFR* vehicle, const NiVector3& contact);
	TESObjectREFR* ResolveFuelCapShot(const Shot& shot);
	TESObjectREFR* ResolveSurface(const MeleeHit& hit);
	void QueueShot(const Shot& shot);
	MeleeHit CaptureMelee(TESObjectREFR* vehicle, const NiVector3& origin,
		const NiVector3& end, const NiVector3& attacker, float reach);
	void QueueMelee(const MeleeHit& hit, float damage);
	void QueueContact(const BumperContact::Contact& contact, unsigned side, float speed);
	bool Supports(unsigned profile);
	void SetEnabled(bool enabled);
	UInt8 HiddenHeadlamps(TESObjectREFR* vehicle);
	void Rebind(TESObjectREFR* vehicle);
	void Repair(UInt32 refID);
	void Relinquish(UInt32 refID);
	void Update();
	void Reset();
}
