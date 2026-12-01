#include "HordeWorkBudget.h"
#include <cmath>

namespace Drivables::HordeWorkBudget {
	constexpr float kActorCreditLimit = 3.0f;
	static uint32_t s_respawns = 0, s_probes = 0, s_actors = 0;
	static float s_credit = 0;

	void Begin(float dt)
	{
		s_respawns = s_probes = s_actors = 0;
		if (!std::isfinite(dt) || dt <= 0) return;
		s_credit = std::fmin(s_credit + dt * kActorsPerSecond, kActorCreditLimit);
		s_actors = uint32_t(s_credit);
		if (s_actors > kActorsPerFrame) s_actors = kActorsPerFrame;
		s_respawns = kRespawnsPerFrame;
		s_probes = kProbesPerFrame;
	}

	void Reset()
	{
		s_respawns = s_probes = s_actors = 0;
		s_credit = 0;
	}

	bool TakeRespawn()
	{
		if (!RespawnsLeft()) return false;
		--s_respawns;
		return true;
	}

	bool TakeProbe(bool actor)
	{
		if (s_probes <= (!actor && s_actors ? kActorProbeReserve : 0)) return false;
		--s_probes;
		return true;
	}

	bool TakeActor()
	{
		if (!s_actors) return false;
		--s_actors;
		s_credit -= 1;
		return true;
	}

	uint32_t RespawnsLeft() { return s_probes > (s_actors ? kActorProbeReserve : 0) ? s_respawns : 0; }

	uint32_t ActorsLeft() { return s_actors; }
}
