#pragma once
#include <atomic>
#include <cmath>
#include <cstdint>

namespace Drivables::HorseTravel {
	constexpr uint32_t kCapacity = 32;
	constexpr float kMaximumStep = 0.1f;
	enum NativeState : uint32_t { OnGround = 0, Jumping = 1, InAir = 2, Swimming = 3 };

	struct Vector {
		float x = 0, y = 0, z = 0;
	};

	inline bool Finite(Vector value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}

	inline float Dot(Vector a, Vector b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	inline Vector Subtract(Vector a, Vector b)
	{
		return {a.x - b.x, a.y - b.y, a.z - b.z};
	}

	inline float Length(Vector value)
	{
		return std::sqrt(Dot(value, value));
	}

	inline Vector OnPlane(Vector value, Vector normal)
	{
		float dot = Dot(value, normal);
		return {value.x - normal.x * dot, value.y - normal.y * dot, value.z - normal.z * dot};
	}

	struct Snapshot {
		uint32_t refID = 0, state = 0, support = 0;
		uintptr_t controller = 0, proxy = 0, cell = 0;
		Vector position, commandDelta, normal;
		float dt = 0, forwardSpeed = 0;
		bool valid = false, supported = false, landed = false, swimming = false;
		bool movingSupport = false;
	};

	struct Observation {
		Snapshot before, after;
		uint32_t generation = 0, continuity = 0, serial = 0;
		float age = 0;
	};

	struct Ticket {
		uint64_t binding = 0;
		uint32_t serial = 0, continuity = 0;
		bool active = false;
	};

	struct Progress {
		float commanded = 0, achieved = 0, speed = 0;
		bool valid = false;
	};

	inline Progress Measure(const Observation& observation)
	{
		const auto& a = observation.before;
		const auto& b = observation.after;
		Progress result;
		if (!a.valid || !b.valid || a.state != OnGround || b.state != OnGround
			|| !a.supported || !b.supported || a.swimming || b.swimming
			|| a.movingSupport || b.movingSupport || !Finite(a.normal)
			|| !Finite(a.commandDelta) || !Finite(a.position) || !Finite(b.position)
			|| !std::isfinite(a.dt) || a.dt <= 0 || a.dt > kMaximumStep)
			return result;
		float length = Length(a.normal);
		if (!std::isfinite(length) || length < 0.8f || length > 1.2f) return result;
		Vector normal{a.normal.x / length, a.normal.y / length, a.normal.z / length};
		Vector command = OnPlane(a.commandDelta, normal);
		float distance = Length(command);
		if (!std::isfinite(distance)) return result;
		if (distance <= 0.0001f) {
			result.valid = true;
			return result;
		}
		Vector direction{command.x / distance, command.y / distance, command.z / distance};
		result.commanded = distance;
		result.achieved = Dot(OnPlane(Subtract(b.position, a.position), normal), direction);
		result.speed = result.achieved / a.dt;
		result.valid = std::isfinite(result.achieved) && std::isfinite(result.speed);
		return result;
	}

	class Stream {
		enum SlotState : uint32_t { Empty, Writing, Ready };
		struct Slot {
			std::atomic<uint32_t> state{Empty};
			Observation observation;
			uint64_t time = 0;
		};
		struct Pending {
			Snapshot snapshot;
			Ticket ticket;
			uint64_t time = 0;
			bool completed = false;
		};

		static_assert(std::atomic<uint64_t>::is_always_lock_free);
		alignas(8) std::atomic<uint64_t> binding{uint64_t{1} << 32};
		alignas(8) std::atomic<uint64_t> clock{0};
		std::atomic<uint32_t> active{0}, continuity{1}, rejected{0};
		std::atomic_flag busy = ATOMIC_FLAG_INIT;
		Pending pending;
		Slot slots[kCapacity];
		uint32_t serial = 0, write = 0, read = 0;

		void Gap()
		{
			continuity.fetch_add(1, std::memory_order_acq_rel);
			rejected.fetch_add(1, std::memory_order_relaxed);
		}

		static bool Valid(const Snapshot& sample)
		{
			return sample.valid && sample.refID && sample.controller && sample.proxy && sample.cell
				&& Finite(sample.position) && Finite(sample.commandDelta)
				&& std::isfinite(sample.dt) && sample.dt > 0 && sample.dt <= kMaximumStep;
		}

		bool Publish(const Snapshot& sample, uint64_t current, uint32_t segment, uint64_t time)
		{
			const auto& previous = pending.snapshot;
			if (!pending.completed || pending.ticket.binding != current
				|| pending.ticket.continuity != segment) return true;
			float distance = Length(Subtract(sample.position, previous.position));
			float requested = Length(previous.commandDelta);
			//allow native falls and small contact corrections; teleport owners also invalidate.
			float bound = 64.0f + 4096.0f * previous.dt + 2.0f * requested;
			if (previous.cell != sample.cell || previous.controller != sample.controller
				|| previous.proxy != sample.proxy || !std::isfinite(distance)
				|| !std::isfinite(requested) || distance > bound
				|| time - pending.time > 100000) return false;
			auto& slot = slots[write];
			uint32_t empty = Empty;
			if (!slot.state.compare_exchange_strong(empty, Writing, std::memory_order_acquire))
				return false;
			slot.observation = {previous, sample, static_cast<uint32_t>(current >> 32),
				segment, pending.ticket.serial, 0};
			slot.time = time;
			slot.state.store(Ready, std::memory_order_release);
			write = (write + 1) % kCapacity;
			return true;
		}

	public:
		uint32_t Bind(uint32_t refID)
		{
			uint64_t old = binding.load(std::memory_order_acquire);
			if (static_cast<uint32_t>(old) == refID) return static_cast<uint32_t>(old >> 32);
			uint32_t generation = static_cast<uint32_t>(old >> 32) + 1;
			if (!generation) ++generation;
			binding.store((uint64_t{generation} << 32) | refID, std::memory_order_release);
			Gap();
			return generation;
		}

		uint32_t Invalidate()
		{
			uint64_t old = binding.load(std::memory_order_acquire);
			uint32_t generation = static_cast<uint32_t>(old >> 32) + 1;
			if (!generation) ++generation;
			binding.store((uint64_t{generation} << 32) | static_cast<uint32_t>(old),
				std::memory_order_release);
			Gap();
			return generation;
		}

		void Reset()
		{
			Bind(0);
			Invalidate();
		}

		uint32_t Generation() const
		{
			return static_cast<uint32_t>(binding.load(std::memory_order_acquire) >> 32);
		}

		bool CurrentBinding(uint32_t refID, uint32_t generation) const
		{
			return refID && generation
				&& binding.load(std::memory_order_acquire) == ((uint64_t{generation} << 32) | refID);
		}

		uint32_t Continuity() const
		{
			return continuity.load(std::memory_order_acquire);
		}

		uint32_t Rejected() const
		{
			return rejected.load(std::memory_order_relaxed);
		}

		void Tick(float dt)
		{
			if (!std::isfinite(dt) || dt < 0 || dt > kMaximumStep) {
				Invalidate();
				return;
			}
			clock.fetch_add(static_cast<uint32_t>(dt * 1000000.0f), std::memory_order_relaxed);
		}

		Ticket BeginStep(const Snapshot& sample)
		{
			uint64_t current = binding.load(std::memory_order_acquire);
			if (!sample.refID || sample.refID != static_cast<uint32_t>(current)) return {};
			Ticket ticket{current, 0, 0, true};
			if (active.fetch_add(1, std::memory_order_acq_rel) != 0) {
				Gap();
				return ticket;
			}
			if (busy.test_and_set(std::memory_order_acquire)) {
				Gap();
				return ticket;
			}
			if (current != binding.load(std::memory_order_acquire) || !Valid(sample)) {
				pending = {};
				Gap();
			} else {
				uint32_t segment = continuity.load(std::memory_order_acquire);
				uint64_t time = clock.load(std::memory_order_relaxed);
				if (!Publish(sample, current, segment, time)) {
					Gap();
					segment = continuity.load(std::memory_order_acquire);
				}
				if (!++serial) ++serial;
				ticket.serial = serial;
				ticket.continuity = segment;
				pending = {sample, ticket, time, false};
			}
			busy.clear(std::memory_order_release);
			return ticket;
		}

		void CompleteStep(const Ticket& ticket, bool succeeded)
		{
			if (!ticket.active) return;
			if (busy.test_and_set(std::memory_order_acquire)) {
				Gap();
			} else {
				if (ticket.serial && pending.ticket.serial == ticket.serial
					&& ticket.binding == binding.load(std::memory_order_acquire)
					&& ticket.continuity == continuity.load(std::memory_order_acquire)) {
					pending.completed = succeeded;
					if (!succeeded) Gap();
				}
				busy.clear(std::memory_order_release);
			}
			active.fetch_sub(1, std::memory_order_release);
		}

		bool TakeObservation(Observation& observation)
		{
			for (uint32_t count = 0; count < kCapacity; ++count) {
				auto& slot = slots[read];
				if (slot.state.load(std::memory_order_acquire) != Ready) return false;
				auto value = slot.observation;
				uint64_t age = clock.load(std::memory_order_relaxed) - slot.time;
				slot.state.store(Empty, std::memory_order_release);
				read = (read + 1) % kCapacity;
				if (value.generation != Generation() || value.continuity != Continuity()
					|| age > 100000) continue;
				value.age = age / 1000000.0f;
				observation = value;
				return true;
			}
			return false;
		}
	};
}
