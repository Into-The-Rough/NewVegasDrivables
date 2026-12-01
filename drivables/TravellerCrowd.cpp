#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "NativeTravellerFollow.h"
#include "TravellerCrowd.h"
#include "Log.h"
#include <cstddef>

namespace Drivables::TravellerCrowd
{
	struct PathHandler
	{
		void* vtable;
		Actor* actor;
	};
	//detailedactorpathhandler::checkactoravoidance reads its actor at +4
	static_assert(offsetof(PathHandler, actor) == 0x04);
	using AvoidanceFn = unsigned(__thiscall*)(PathHandler*, float);
	static CallDetour s_hooks[2];

	template<unsigned Site> static unsigned __fastcall CheckActors(PathHandler* handler, void*, float dt)
	{
		//0x9e5ae0: ecx handler, float dt, eax avoidance result, ret 4; zero means no actor detour
		if (handler && handler->actor && NativeTravellerFollow::Active(handler->actor->refID)) return 0;
		return reinterpret_cast<AvoidanceFn>(s_hooks[Site].GetOverwrittenAddr())(handler, dt);
	}

	void InitHooks()
	{
		static bool initialized = false;
		if (initialized) return;
		initialized = true;
		const UInt32 sites[] = {0x9E0E11, 0x9E0FCB};
		const UInt32 hooks[] = {reinterpret_cast<UInt32>(CheckActors<0>), reinterpret_cast<UInt32>(CheckActors<1>)};
		unsigned installed = 0;
		for (; installed < 2; ++installed)
			if (!s_hooks[installed].ReplaceCall(sites[installed], hooks[installed])) break;
		if (installed != 2) {
			for (unsigned i = 0; i < installed; ++i) WriteRelCall(sites[i], s_hooks[i].GetOverwrittenAddr());
			Log("travellers: crowd hooks unavailable at %u/2; rolled back", installed);
			return;
		}
		Log("travellers: crowd hooks installed; actor detours off, collision on; npc horse trampling off");
	}
}
