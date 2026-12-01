#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>

namespace Drivables::HorseImpactAudio {
	class LaunchQueue {
		static constexpr unsigned kCapacity = 32;
		enum SlotState : uint32_t { Empty, Writing, Ready };
		struct Slot {
			std::atomic<uint32_t> state{Empty};
			uint64_t binding = 0, time = 0;
			uint32_t version = 0;
		};
		static_assert(std::atomic<uint64_t>::is_always_lock_free);
		alignas(8) std::atomic<uint64_t> binding{0}, time{0};
		std::atomic<uint32_t> version{0}, publications{0};
		Slot slots[kCapacity];
		uint32_t consumedPublications = 0;

	public:
		uint64_t Binding() const
		{
			return binding.load(std::memory_order_acquire);
		}

		void Bind(uint64_t value)
		{
			version.fetch_add(1, std::memory_order_acq_rel);
			binding.store(value, std::memory_order_release);
			version.fetch_add(1, std::memory_order_release);
		}

		void Tick(float dt)
		{
			if (std::isfinite(dt) && dt >= 0 && dt <= 0.1f)
				time.fetch_add(static_cast<uint32_t>(dt * 1000000.0f), std::memory_order_relaxed);
			else Bind(Binding());
		}

		void Push(uint32_t refID, uint32_t generation)
		{
			uint32_t stamp = version.load(std::memory_order_acquire);
			uint64_t current = Binding();
			if ((stamp & 1) || !refID || current != ((uint64_t{generation} << 32) | refID)
				|| stamp != version.load(std::memory_order_acquire)) return;
			for (auto& slot : slots) {
				uint32_t empty = Empty;
				if (!slot.state.compare_exchange_strong(empty, Writing, std::memory_order_acquire)) continue;
				slot.binding = current;
				slot.time = time.load(std::memory_order_relaxed);
				slot.version = stamp;
				slot.state.store(Ready, std::memory_order_release);
				publications.fetch_add(1, std::memory_order_release);
				return;
			}
		}

		unsigned Consume()
		{
			uint32_t published = publications.load(std::memory_order_acquire);
			if (published == consumedPublications) return 0;
			consumedPublications = published;
			unsigned count = 0;
			for (auto& slot : slots) {
				if (slot.state.load(std::memory_order_acquire) != Ready) continue;
				uint64_t value = slot.binding;
				uint64_t when = slot.time;
				uint32_t stamp = slot.version;
				slot.state.store(Empty, std::memory_order_release);
				if (value && value == Binding() && stamp == version.load(std::memory_order_acquire)
					&& time.load(std::memory_order_relaxed) - when <= 100000) ++count;
			}
			return count;
		}
	};
}
