#pragma once
#include <atomic>
#include <cstdint>

namespace Drivables::MountProxyPair
{
	class Registry
	{
		static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
		//main-thread writes, worker reads; both directions are published together
		static constexpr unsigned kPairs = 32;
		std::atomic<std::uint64_t> pairs[kPairs]{};

		static unsigned Rider(std::uint64_t pair) { return static_cast<unsigned>(pair); }
		static unsigned Horse(std::uint64_t pair) { return static_cast<unsigned>(pair >> 32); }

	public:
		bool Bind(unsigned rider, unsigned horse)
		{
			if (!rider || !horse || rider == horse) return false;
			const auto value = (std::uint64_t(horse) << 32) | rider;
			std::atomic<std::uint64_t>* slot = nullptr;
			for (auto& entry : pairs) {
				auto pair = entry.load();
				if (pair == value) return true;
				if (!pair || Rider(pair) == rider || Horse(pair) == rider
					|| Rider(pair) == horse || Horse(pair) == horse) slot = &entry;
			}
			if (!slot) return false;
			Unbind(rider);
			Unbind(horse);
			slot->store(value);
			return true;
		}

		//a vehicle carries several riders: only the rider's own pairing is replaced, the others on its target stay
		bool BindRider(unsigned rider, unsigned target)
		{
			if (!rider || !target || rider == target) return false;
			const auto value = (std::uint64_t(target) << 32) | rider;
			std::atomic<std::uint64_t>* slot = nullptr;
			for (auto& entry : pairs) {
				auto pair = entry.load();
				if (pair == value) return true;
				if (Rider(pair) == rider) {
					slot = &entry;
					break;
				}
				if (!pair && !slot) slot = &entry;
			}
			if (!slot) return false;
			slot->store(value);
			return true;
		}

		void Unbind(unsigned ref)
		{
			if (!ref) return;
			for (auto& entry : pairs) {
				auto pair = entry.load();
				if (Rider(pair) == ref || Horse(pair) == ref) entry.store(0);
			}
		}

		unsigned Partner(unsigned ref) const
		{
			if (!ref) return 0;
			for (const auto& entry : pairs) {
				auto pair = entry.load();
				if (Rider(pair) == ref) return Horse(pair);
				if (Horse(pair) == ref) return Rider(pair);
			}
			return 0;
		}

		unsigned HorseForRider(unsigned rider) const
		{
			if (!rider) return 0;
			for (const auto& entry : pairs) {
				auto pair = entry.load();
				if (Rider(pair) == rider) return Horse(pair);
			}
			return 0;
		}

		bool Any() const
		{
			for (const auto& entry : pairs)
				if (entry.load()) return true;
			return false;
		}

		void Reset()
		{
			for (auto& entry : pairs) entry.store(0);
		}
	};
}
