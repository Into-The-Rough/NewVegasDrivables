#include "nvse/GameObjects.h"
#include "nvse/GameUI.h"
#include "nvse/GameData.h"
#include "nvse/GameOSDepend.h"
#include "internal/havok.h"
#include "WorldClock.h"
#include "WorldClockPolicy.h"
#include "Log.h"

namespace Drivables::WorldClock {
	using namespace WorldClockPolicy;

	//time 0xC66760 planned for the last engine frame's havok step, 0 when it deferred the step
	static const float* const kPlannedStep = reinterpret_cast<const float*>(0x11AFE64);
	//TESObjectCELL::GetHavokWorld, the cell's own world inside, the exterior singleton outside
	constexpr UInt32 kCellHavokWorld = 0x4543C0;

	static State s_state;

	static Sample Read()
	{
		Sample sample;
		sample.planned = *kPlannedStep;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESObjectCELL* cell = pc ? pc->parentCell : nullptr;
		auto world = cell ? ThisCall<bhkWorld*>(kCellHavokWorld, cell) : nullptr;
		auto simulationWorld = world ? static_cast<hkpWorld*>(world->refObject) : nullptr;
		hkpContinuousSimulation* simulation = simulationWorld ? simulationWorld->simulation : nullptr;
		if (!simulation) return sample;
		sample.world = reinterpret_cast<uintptr_t>(simulationWorld);
		sample.time = simulation->currentTime;
		return sample;
	}

	void Begin()
	{
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		OSGlobals* os = OSGlobals::GetSingleton();
		TimeGlobal* time = TimeGlobal::Get();
		Gates gates;
		gates.present = ui && os;
		gates.mode = ui ? ui->currentMode : 0;
		gates.pipBoy = ui ? ui->pipBoyMode : 0;
		gates.freeze = os && os->freezeTime;
		gates.secondsPassed = time->secondsPassed;
		Sample sample = Read();
		UInt32 events = Advance(s_state, gates, sample);
		if (events & kResync) Log("world: resync on %08X at %.3f", (UInt32)sample.world, sample.time);
		if (events & kUnexplainedReport)
			Log("world: havok held %u planned steps of %.4f while the world read live", s_state.missed, sample.planned);
		if (events & (kHoldBegins | kReasonChanged))
			Log("world: hold %s (mode %u pip-boy %u freeze %u dt %.4f unexplained %u)",
				events & kHoldBegins ? "begins" : "continues", gates.mode, gates.pipBoy, gates.freeze ? 1u : 0u,
				gates.secondsPassed, s_state.unexplained ? 1u : 0u);
		if (events & kHoldEnds)
			Log("world: hold ends after %u frames, stepped %.3f", s_state.heldFrames, s_state.heldStepped);
	}

	bool Held() { return s_state.held; }

	float Stepped() { return s_state.stepped; }
}
