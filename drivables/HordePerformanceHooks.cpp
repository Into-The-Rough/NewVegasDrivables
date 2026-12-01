#include "HordePerformance.h"
#include "Log.h"
#include "nvse/nvse/SafeWrite.h"

namespace Drivables::HordePerformance {
	static CallDetour s_physics;
	static bool s_installed = false;

	static uint32_t __cdecl Physics(float delta)
	{
		Scope scope(Section::Physics);
		return reinterpret_cast<uint32_t(__cdecl*)(float)>(s_physics.GetOverwrittenAddr())(delta);
	}

	template<uint32_t Address, Section Stage, typename Result = uint32_t> class MainStage {
		static inline CallDetour s_detour;

		static Result __fastcall Hook(void* self, void*)
		{
			Scope scope(Stage);
			return reinterpret_cast<Result(__thiscall*)(void*)>(s_detour.GetOverwrittenAddr())(self);
		}

	public:
		static void Install(const char* name)
		{
			bool installed = s_detour.ReplaceCall(Address, reinterpret_cast<uint32_t>(Hook));
			Log("horde timing: %s site %08X %s", name, Address, installed ? "chained" : "unavailable");
		}
	};

	void InitHooks()
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (s_installed) return;
		s_installed = true;
		//exterior world dispatch passes a caller-cleaned float to 0x554780
		bool physics = s_physics.ReplaceCall(0x4BA9B0, reinterpret_cast<uint32_t>(Physics));
		Log("horde timing: exterior physics %s (all threads, wall time may overlap main-thread stages)", physics ? "chained" : "unavailable");
		//these main-loop calls take ecx with no stack arguments, cells and cleanup return al
		MainStage<0x86EDE8, Section::Render>::Install("render");
		MainStage<0x86EC9B, Section::Scene>::Install("scene-effects");
		MainStage<0x86EE62, Section::ActorPost>::Install("actor-post");
		MainStage<0x86EE4E, Section::WorkerWait>::Install("worker-wait");
		MainStage<0x86EE6A, Section::Tasks>::Install("frame-tasks");
		MainStage<0x86EB1F, Section::Cells, uint8_t>::Install("cells");
		MainStage<0x86EA49, Section::ActorCleanup, uint8_t>::Install("actor-cleanup-single");
		MainStage<0x86EAA7, Section::ActorCleanup, uint8_t>::Install("actor-cleanup-threaded");
	}
}
