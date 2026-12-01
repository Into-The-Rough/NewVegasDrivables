#pragma once

namespace Drivables::ParkedKickFx
{
	float Strength(float hitDamage);
	void Hit(TESObjectREFR* vehicle, const NiVector3& position, float strength);
	void Update(float dt);
	void Forget(UInt32 refID);
	void Reset();
}
