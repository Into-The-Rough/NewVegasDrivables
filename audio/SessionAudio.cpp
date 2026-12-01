#include "nvse/GameAPI.h"
#include "SessionAudio.h"
#include "StartupTrace.h"
#include "src/NpcEngineAudio.h"

namespace Drivables::SessionAudio
{
	unsigned Collect(State& state, Sound** out)
	{
		Sound* all[kLoopCapacity] = {&state.sndIdle, &state.sndLow, &state.sndHigh,
			&state.sndRoad, &state.sndRoadFast, &state.sndRoadDetail, &state.sndWind,
			&state.sndSkid, &state.sndDirt, &state.sndPedal, &state.sndFreewheel,
			&state.sndBrake, &state.sndHoverStrain, &state.sndGunFire,
			&state.sndFlightWind, &state.sndFlightRattle, &state.sndFlightWash,
			&state.sndFlightScrape, &state.sndGearTravel, &state.motorcycleScrapeSound,
			&state.sndRoadOut, &state.sndRoadFastOut, &state.sndRoadDetailOut, &state.sndGrind};
		unsigned count = 0;
		for (unsigned i = 0; i < kLoopCapacity; i++)
			if (all[i]->soundKey != 0xFFFFFFFF) out[count++] = all[i];
		return count;
	}

	void Stop(State& state, bool tracePlayer)
	{
		NpcEngineAudio::Stop(state.npcEngine);
		Sound* live[kLoopCapacity];
		unsigned count = Collect(state, live);
		for (unsigned i = 0; i < count; i++) {
			if (tracePlayer) StartupTrace::Event(live[i]->soundKey, "stop bank", true);
			ThisCall<bool>(kAddr_SoundStop, live[i]);
			*live[i] = Sound();
		}
	}

	void Place(State& state, const NiVector3& position)
	{
		Sound* live[kLoopCapacity];
		unsigned count = Collect(state, live);
		for (unsigned i = 0; i < count; i++) live[i]->SetPos(position);
	}
}
