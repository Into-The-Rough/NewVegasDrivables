#pragma once

#include "GeneratedDoorProfiles.h"

namespace Drivables
{
	namespace DoorDamage
	{
		constexpr unsigned char kLeft = 1;
		constexpr unsigned char kRight = 2;
		constexpr unsigned char kBoth = kLeft | kRight;
		constexpr unsigned kCount = 4;
		constexpr unsigned char kAll = 15;

		struct State
		{
			float damage[kCount] = {};
			unsigned char missingMask = 0;
		};

		struct DebrisLifecycle
		{
			float age = 0;
			float physicsAge = 0;
			bool physicsInitialized = false;
			bool collisionArmed = false;
		};

		inline unsigned char SideBit(unsigned side)
		{
			return side < kCount ? static_cast<unsigned char>(1u << side) : 0;
		}

		inline unsigned char PresentMask(unsigned char authored,
			unsigned char missing)
		{
			return authored & (unsigned char)~missing;
		}

		inline bool Contains(const GeneratedDoorProfiles::Region& region,
			float x, float y, float z)
		{
			return x >= region.minimum[0] && x <= region.maximum[0]
				&& y >= region.minimum[1] && y <= region.maximum[1]
				&& z >= region.minimum[2] && z <= region.maximum[2];
		}

		inline int HitSide(const GeneratedDoorProfiles::Profile* profile,
			float x, float y, float z)
		{
			if (!profile) return -1;
			for (unsigned pair = 0; pair < kCount; pair += 2) {
				bool left = (profile->presentMask & SideBit(pair)) && Contains(profile->side[pair], x, y, z);
				bool right = (profile->presentMask & SideBit(pair + 1)) && Contains(profile->side[pair + 1], x, y, z);
				if (left || right) return pair + (left == right ? (y >= 0 ? 0 : 1) : (left ? 0 : 1));
			}
			return -1;
		}

		inline bool ApplyHit(State& state, unsigned side, float damage,
			float health)
		{
			if (side >= kCount || damage <= 0 || health <= 0
				|| (state.missingMask & SideBit(side))) return false;
			state.damage[side] += damage;
			if (state.damage[side] < health) return false;
			state.damage[side] = health;
			state.missingMask |= SideBit(side);
			return true;
		}

		inline bool HasDamage(const State& state)
		{
			if (state.missingMask) return true;
			for (float damage : state.damage) if (damage > 0) return true;
			return false;
		}

		inline void AdvanceDebris(DebrisLifecycle& state, float dt)
		{
			if (dt <= 0) return;
			state.age += dt;
			if (state.physicsInitialized && !state.collisionArmed)
				state.physicsAge += dt;
		}

		inline void MarkPhysicsInitialized(DebrisLifecycle& state)
		{
			state.physicsInitialized = true;
			state.physicsAge = 0;
		}

		inline bool ShouldArmCollision(const DebrisLifecycle& state, float delay)
		{
			return state.physicsInitialized && !state.collisionArmed
				&& state.physicsAge >= delay;
		}

		inline bool Expired(const DebrisLifecycle& state, float lifetime)
		{
			return state.age >= lifetime;
		}
	}
}
