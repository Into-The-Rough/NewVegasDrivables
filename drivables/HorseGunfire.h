#pragma once

#include <cstdint>

namespace Drivables::HorseGunfire
{
	struct Shot
	{
		std::uint32_t actor;
		std::uint32_t weapon;
	};
	constexpr unsigned kCapacity = 32;
	void InitHooks();
	std::uint32_t Generation();
	void Queue(std::uint32_t actor, std::uint32_t weapon, std::uint32_t generation);
	unsigned Drain(Shot (&shots)[kCapacity]);
	void Reset();
}
