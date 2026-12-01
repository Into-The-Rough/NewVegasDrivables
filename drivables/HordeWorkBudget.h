#pragma once
#include <cstdint>

namespace Drivables::HordeWorkBudget {
	constexpr uint32_t kRespawnsPerFrame = 16, kProbesPerFrame = 32, kActorsPerFrame = 2;
	constexpr uint32_t kActorProbeReserve = 8;
	constexpr float kActorsPerSecond = 32.0f;

	void Begin(float dt);
	void Reset();
	bool TakeRespawn();
	bool TakeProbe(bool actor = false);
	bool TakeActor();
	uint32_t RespawnsLeft();
	uint32_t ActorsLeft();
}
