#pragma once

class TESObjectREFR;
class Projectile;
struct NiVector3;
struct NVSESerializationInterface;

namespace BumperContact { struct Overlap; }
namespace Drivables::Bumpers
{
	struct Shot {
		unsigned refID = 0, baseID = 0, profile = 0, generation = 0, side = 0;
		float damage = 0, distance = 0;
	};
	Shot CaptureShot(Projectile* projectile, TESObjectREFR* vehicle, const NiVector3& contact);
	Shot CaptureMelee(TESObjectREFR* obstruction, const NiVector3& origin,
		const NiVector3& end, const NiVector3& attacker, float reach, NiVector3& contact);
	void ApplyShot(const Shot& shot);
	void ApplyMelee(const Shot& hit);
	Shot CaptureCrash(TESObjectREFR* vehicle, const float* local, const float* outward, float speed,
		const BumperContact::Overlap* overlap = nullptr);
	void ApplyContact(const Shot& hit);
	void QueueCrash(TESObjectREFR* vehicle, unsigned side, float speed);
	void Update();
	void Apply(TESObjectREFR* vehicle);
	void Repair(TESObjectREFR* vehicle);
	void Forget(unsigned refID);
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
}
