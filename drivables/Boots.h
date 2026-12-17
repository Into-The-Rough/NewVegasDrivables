#pragma once

#include <cstdint>

class TESObjectREFR;
class Projectile;
struct NiVector3;
class NiAVObject;
namespace Drivables::BootProfiles {
	struct Profile;
}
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
	enum class Lid : unsigned char {
		None,
		Shut,
		Open,
		Hanging,
		Gone
	};
	Lid LidState(TESObjectREFR* vehicle);
	//a lid lifted by hand, false for a car with none or a lid that no longer latches
	bool SetOpen(TESObjectREFR* vehicle, bool open);
	//the lid stands high enough to reach under
	bool Reachable(TESObjectREFR* vehicle);
	//the lid node and its profile, null for a car with no lid
	NiAVObject* LidNode(TESObjectREFR* vehicle, const BootProfiles::Profile** profile = nullptr);
	//the hull whose lifted lid dropped shut since the last call, zero for none
	unsigned TakeSlam();
	//hulls with a lid lifted, hanging or gone
	unsigned Opened(unsigned* ids, unsigned capacity);
	void Update(float dt);
	void Repair(TESObjectREFR* vehicle);
	void Forget(unsigned id);
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
}
