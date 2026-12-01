#pragma once

#include <cmath>
#include <cstdint>

namespace HorseIdlePolicy
{
	enum Clip : std::uint8_t
	{
		kHeadShake,
		kLook,
		kLookOpposite,
		kStep,
		kEat,
		kDrink,
		kHop,
		kSleep,
		kClipCount,
		kNoClip = 0xFF
	};

	inline std::uint32_t Mix(std::uint32_t value)
	{
		value ^= value >> 16;
		value *= 0x7FEB352Du;
		value ^= value >> 15;
		value *= 0x846CA68Bu;
		return value ^ (value >> 16);
	}

	inline float Delay(std::uint32_t refID, std::uint32_t cycle, bool first)
	{
		std::uint32_t value = Mix(refID ^ ((cycle + 1) * 0x9E3779B9u));
		float unit = static_cast<float>(value & 0xFFFF) / 65535.0f;
		return first ? 2.0f + unit * 3.0f : 5.0f + unit * 7.0f;
	}

	inline std::uint8_t Select(std::uint32_t refID, std::uint32_t cycle,
		std::uint8_t previous)
	{
		//small gestures dominate; hopping and lying down stay uncommon
		static constexpr std::uint8_t weights[kClipCount] = { 5, 5, 5, 2, 5, 1, 1, 1 };
		std::uint32_t total = 0;
		for (std::uint8_t weight : weights) total += weight;
		std::uint32_t pick = Mix(refID + (cycle + 1) * 0x6D2B79F5u) % total;
		std::uint8_t selected = 0;
		for (; selected < kClipCount; ++selected) {
			if (pick < weights[selected]) break;
			pick -= weights[selected];
		}
		if (selected >= kClipCount) selected = kHeadShake;
		if (selected == previous)
			selected = static_cast<std::uint8_t>((selected + 1
				+ (Mix(refID ^ cycle) & 1)) % kClipCount);
		return selected;
	}

	inline bool HasMovementIntent(std::uint32_t flags)
	{
		constexpr std::uint32_t directional = 0x3F;
		constexpr std::uint32_t transient = 0x1000 | 0x2000 | 0x4000 | 0x8000;
		return (flags & (directional | transient)) != 0;
	}

	inline bool TransformMoved(float oldX, float oldY, float oldZ, float oldYaw,
		float x, float y, float z, float yaw)
	{
		if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)
			|| !std::isfinite(yaw)) return true;
		float dx = x - oldX, dy = y - oldY, dz = z - oldZ;
		float angle = std::remainder(yaw - oldYaw, 6.28318530718f);
		return dx * dx + dy * dy + dz * dz > 0.0625f
			|| std::fabs(angle) > 0.003f;
	}
}
