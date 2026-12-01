#pragma once

namespace Drivables::BonnetDamage
{
	class SpawnScope
	{
		inline static SpawnScope* s_current = nullptr;
		static constexpr unsigned kCapacity = 8;
		SpawnScope* previous = nullptr;
		unsigned vehicles[kCapacity] = {};
		unsigned count = 0;
		bool active;
	public:
		explicit SpawnScope(bool mainThread) : active(mainThread)
		{
			if (active) { previous = s_current; s_current = this; }
		}
		~SpawnScope() { if (active) s_current = previous; }
		SpawnScope(const SpawnScope&) = delete;
		SpawnScope& operator=(const SpawnScope&) = delete;
		static bool Admit(unsigned vehicle)
		{
			if (!s_current) return true;
			for (auto scope = s_current; scope; scope = scope->previous)
				for (unsigned i = 0; i < scope->count; i++)
					if (scope->vehicles[i] == vehicle) return false;
			//nested projectile callbacks belong to the same outer synchronous firing window
			auto owner = s_current;
			while (owner->previous) owner = owner->previous;
			if (owner->count == kCapacity) return false;
			owner->vehicles[owner->count++] = vehicle;
			return true;
		}
	};
}
