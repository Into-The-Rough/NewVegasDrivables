#pragma once

namespace Drivables
{
	bool AnySessionDriving(UInt32 refID);

	namespace ExplosionDamageAccess
	{
		bool DamageEnabled();
		float DamageMultiplier();
		void FrightenRiddenMounts(const NiVector3& origin, float radius);
	}
}
