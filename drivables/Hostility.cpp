#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "SceneApi.h"
#include "Hostility.h"
#include "InsaneMode.h"

namespace Drivables::Hostility {
	//0x8B06D0 thiscall (self, other, 0, &reaction, 0) returns whether self treats other as hostile
	constexpr UInt32 kFunc_IsHostileTo = 0x8B06D0;

	bool RunDown(unsigned driverID, unsigned actorID)
	{
		return Attacks(driverID, actorID) || Attacks(actorID, driverID);
	}

	bool Attacks(unsigned actorID, unsigned otherID)
	{
		TESForm* actor = actorID ? LookupForm(actorID) : nullptr;
		TESForm* other = otherID ? LookupForm(otherID) : nullptr;
		if (!actor || !other || actor == other || !actor->IsActor() || !other->IsActor()) return false;
		if (InsaneMode::HostilePair(actorID, otherID)) return true;
		auto hostile = (bool(__thiscall*)(Actor*, Actor*, UInt8, SInt32*, UInt8))kFunc_IsHostileTo;
		SInt32 reaction = 0;
		return hostile((Actor*)actor, (Actor*)other, 0, &reaction, 0);
	}
}
