#pragma once
#include <cstdint>

namespace Drivables::PedestrianAvoidance
{
	struct YieldTicket {
		uint32_t vehicle = 0, actor = 0, generation = 0;
		uint64_t serial = 0;
	};
	enum class YieldResult : uint8_t {
		Unavailable,
		Ready,
		Moving,
		Finished,
		Interrupted
	};
	struct YieldObservation {
		uint32_t generation = 0;
		uintptr_t vehicleRoot = 0, actorRoot = 0, process = 0, controller = 0, mover = 0;
		YieldResult result = YieldResult::Unavailable;
		float advance = 0;
	};
	YieldObservation ObserveYield(uint32_t vehicle, uint32_t actor, const YieldTicket& ticket = {});
	YieldTicket RequestYield(uint32_t vehicle, uint32_t actor, bool alternate);
	void CancelYield(const YieldTicket& ticket, bool releaseOwner = true);
	void Update(float dt);
	void Reset();
}
