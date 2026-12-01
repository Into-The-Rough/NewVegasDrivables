#include "internal/prefix.h"
#include "drivables/MotorcycleMudguard.h"
#include <cmath>

namespace Drivables::MotorcycleMudguard
{
	void Sync(NiAVObject* wheel)
	{
		static NiFixedString wheelName = NiFixedString::Intern("WheelFL");
		static NiFixedString rearName = NiFixedString::Intern("WheelRL");
		if (!wheel || !wheel->m_parent) return;
		bool front = wheel->m_blockName == wheelName;
		if (!front && !(wheel->m_blockName == rearName)) return;
		static NiFixedString guardName = NiFixedString::Intern("DrvMotorcycleMudguard");
		static NiFixedString rearGuardName = NiFixedString::Intern("DrvMotorcycleRearSuspension");
		NiAVObject* guard = wheel->m_parent->GetObjectByName(front ? &guardName : &rearGuardName);
		if (!guard || guard->m_parent != wheel->m_parent) return;
		const NiVector3& position = wheel->LocalTranslate();
		if (!std::isfinite(position.x) || !std::isfinite(position.y)
			|| !std::isfinite(position.z)) return;
		NiVector3& target = guard->LocalTranslate();
		if (target.x == position.x && target.y == position.y && target.z == position.z) return;
		//native skinning follows this axle sibling without tyre spin or deflation scale
		target = position;
		static NiUpdateData update;
		guard->UpdateDownwardPass(update, 0);
	}
}
