#pragma once

#include <cstdint>

class TESObjectREFR;
class Projectile;
struct NiVector3;
struct NVSESerializationInterface;
namespace BumperContact { struct Binding; }

namespace Drivables::Boots
{
	struct Shot {
		unsigned refID = 0, baseID = 0, generation = 0;
		std::uintptr_t root = 0;
		float damage = 0, distance = 0;
	};
	Shot CaptureShot(Projectile* projectile, TESObjectREFR* vehicle, const NiVector3& contact);
	Shot CaptureMelee(TESObjectREFR* obstruction, const NiVector3& origin,
		const NiVector3& end, const NiVector3& attacker, float reach, NiVector3& contact);
	void ApplyShot(const Shot& shot, bool melee = false);
	void Hit(const BumperContact::Binding& binding, float damage);
	void Apply(TESObjectREFR* vehicle);
	unsigned DamageState(unsigned id);
	void Update(float dt);
	void Repair(TESObjectREFR* vehicle);
	void Forget(unsigned id);
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
}
