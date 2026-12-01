#pragma once

#include <cmath>
#include <cstdint>

namespace RotorWashActorsPolicy
{
	constexpr float kInterval = 0.25f;
	constexpr float kRadius = 750;
	constexpr float kCooldown = 15;
	constexpr unsigned kNPCChance = 25;
	constexpr unsigned kCapacity = 128;
	constexpr unsigned kMaxQueries = 8;
	constexpr unsigned kMaxPushes = 2;

	inline bool InWash(float dx, float dy, float dz, float clearance, float strength)
	{
		return std::isfinite(dx) && std::isfinite(dy) && std::isfinite(dz)
			&& std::isfinite(clearance) && std::isfinite(strength)
			&& clearance >= 60 && clearance <= 700 && strength >= 0.65f
			&& std::fabs(dz) <= 65 && dx * dx + dy * dy < kRadius * kRadius;
	}

	inline bool SmallCreature(float x, float y, float z)
	{
		return x > 0 && x <= 45 && y > 0 && y <= 65 && z > 0 && z <= 50;
	}

	struct Exposure
	{
		std::uint32_t id = 0;
		float cooldown = 0;
		float absent = 0;
		bool entered = false;
		bool seen = false;
	};

	struct Encounters
	{
		Exposure entries[kCapacity];

		void Begin(float dt)
		{
			for (auto& e : entries) {
				e.seen = false;
				e.cooldown = e.cooldown > dt ? e.cooldown - dt : 0;
			}
		}

		Exposure* Touch(std::uint32_t id)
		{
			if (!id) return nullptr;
			Exposure* empty = nullptr;
			Exposure* found = nullptr;
			for (auto& e : entries) {
				if (e.id == id) { found = &e; break; }
				if (!e.id && !empty) empty = &e;
			}
			if (!found) {
				if (!empty) return nullptr;
				found = empty;
				found->id = id;
			}
			found->seen = true;
			found->absent = 0;
			return found;
		}

		bool Ready(std::uint32_t id)
		{
			Exposure* found = Touch(id);
			return found && !found->entered && found->cooldown <= 0;
		}

		bool Enter(std::uint32_t id)
		{
			Exposure* found = Touch(id);
			if (!found) return false;
			if (found->entered || found->cooldown > 0) return false;
			found->entered = true;
			found->cooldown = kCooldown;
			return true;
		}

		void End(float dt)
		{
			for (auto& e : entries) {
				if (!e.id || e.seen) continue;
				e.absent += dt;
				if (e.absent >= 2) {
					e.entered = false;
					if (!e.cooldown) e = Exposure();
				}
			}
		}
	};
}
