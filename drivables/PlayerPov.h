#pragma once

#include "nvse/GameObjects.h"

namespace Drivables {
	//0x951a10 skips the switch, leaving +0x64b on first person, when the third-person body already shows over a hidden first-person node
	inline void RequestThirdPerson(PlayerCharacter* pc)
	{
		NiNode* body = pc->GetRefNiNode();
		NiNode* firstPerson = pc->node1stPerson;
		bool shown = !pc->byte64C && body && firstPerson && !(body->m_flags & 1) && (firstPerson->m_flags & 1);
		if (shown) body->SetHidden(true);
		pc->ToggleFirstPerson(false);
		if (shown) body->SetHidden(false);
	}
}
