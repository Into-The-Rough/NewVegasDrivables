#include "nvse/GameAPI.h"
#include "nvse/nvse/SafeWrite.h"
#include "RacePreparation.h"
#include "RaceCrowd.h"
#include "Log.h"
#include <Windows.h>
#include <cstdint>

namespace Drivables::RacePreparation {
	static uint32_t s_thread = 0;
	static bool s_busy = false;

	template<uint32_t Address> class CloseLoading {
		static inline CallDetour s_detour;

		static uint32_t __cdecl Hook()
		{
			//0x705ea0 returns whether the loading menu exists, cdecl with no arguments
			if (GetCurrentThreadId() != s_thread || s_busy || !CdeclCall<uint32_t>(0x705EA0))
				return reinterpret_cast<uint32_t(__cdecl*)()>(s_detour.GetOverwrittenAddr())();

			struct Guard {
				Guard() { s_busy = true; }

				~Guard() { s_busy = false; }
			} guard;

			RaceCrowd::Prepare();
			return reinterpret_cast<uint32_t(__cdecl*)()>(s_detour.GetOverwrittenAddr())();
		}

	public:
		static void Install()
		{
			bool installed = s_detour.ReplaceCall(Address, reinterpret_cast<uint32_t>(Hook));
			Log("race preparation: loading-close site %08X %s", Address, installed ? "chained" : "unavailable");
		}
	};

	void InitHooks()
	{
		if (s_thread) return;
		s_thread = GetCurrentThreadId();
		//tes loading-screen shutdown calls cdecl 0x705e30 before gameplay resumes
		CloseLoading<0x457F26>::Install();
		CloseLoading<0x457F7A>::Install();
	}
}
