#pragma once

#include <cstdint>

class TESObjectREFR;
class Projectile;
struct NiVector3;
struct NVSESerializationInterface;

namespace Drivables::RearLights
{
	struct Shot {
		unsigned refID = 0, baseID = 0, generation = 0, mask = 0;
		std::uintptr_t root = 0;
		float damage = 0, distance = 0;
	};
	unsigned Mask(unsigned id);
	Shot CaptureShot(Projectile* projectile, TESObjectREFR* vehicle, const NiVector3& contact);
	Shot CaptureMelee(TESObjectREFR* obstruction, const NiVector3& origin,
		const NiVector3& end, const NiVector3& attacker, float reach, NiVector3& contact);
	Shot CaptureCrash(TESObjectREFR* vehicle, unsigned mask);
	void ApplyShot(const Shot& shot, const char* why = "shot");
	void Apply(TESObjectREFR* vehicle);
	bool SetLampState(TESObjectREFR* vehicle, unsigned state);
	void Update();
	void Repair(TESObjectREFR* vehicle);
	void Forget(unsigned id);
	void Transfer(unsigned source, unsigned destination);
	void Reset();
	void Save(NVSESerializationInterface* ser);
	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length);
}
