#pragma once

namespace Drivables { struct Config; }

namespace Drivables::VehicleFlames
{
	struct Ray
	{
		NiVector3 origin;
		NiVector3 direction;
		float range;
	};

	bool Burning(UInt32 refID);
	bool UsesCriticalFire(const Config& config);
	float PrepareDamage(UInt32 refID, UInt32 profileForm, float health, float amount);
	void RestoreCritical(TESObjectREFR* vehicle, const Config& config, float healthFraction);
	void IgniteBlast(UInt32 refID, UInt32 now);
	TESObjectREFR* Eligible(TESObjectREFR* ref);
	UInt32 DamageKind(Projectile* projectile, TESForm* projectileBase);
	TESObjectREFR* AtPoint(const NiVector3& position, Projectile* projectile);
	TESObjectREFR* ImpactVehicle(TESObjectREFR* hitRef, const NiVector3& position,
		Projectile* projectile);
	void Contact(TESObjectREFR* vehicle, Projectile* projectile,
		const NiVector3& position, const char* path, const Ray* ray);
	void Update(float dt);
	void Forget(UInt32 refID);
	void Reset();
}
