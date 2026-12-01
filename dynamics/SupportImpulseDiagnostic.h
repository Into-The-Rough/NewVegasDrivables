#pragma once
#include <atomic>
#include <cstdint>

namespace SupportImpulseDiagnostic
{
	constexpr unsigned kRows = 64, kSchemaBudget = 2048, kContactLimit = 256;
	enum Kind { kNormal, kFriction };
	struct Row {
		std::uintptr_t constraint = 0, ground = 0;
		unsigned exportID = 0, point = 0, points = 0, schema = 0;
		Kind kind = kNormal;
		bool oursIsA = false;
		float position[3] = {}, normal[3] = {}, gap = 0;
		float impulse[3] = {}, linear[3] = {}, angularJacobian[3] = {};
	};
	struct Frame {
		unsigned exports = 0, matched = 0, normals = 0, friction = 0, count = 0;
		unsigned truncated = 0, budget = 0, unsupported = 0, invalid = 0, busy = 0;
		unsigned stale = 0, bindFrame = 0, ageMs = 0;
		bool available = false;
		double normalSum = 0, frictionSum = 0, linear[3] = {}, angularJacobian[3] = {};
		Row rows[kRows];
	};
	struct Binding {
		std::uintptr_t body = 0, world = 0;
		unsigned vehicle = 0, proxy = 0, frame = 0, epoch = 0;
	};
	class Mailbox {
		std::atomic_flag locked = ATOMIC_FLAG_INIT;
		std::atomic<unsigned> epoch{1}, active{0}, busy{0};
		Binding binding;
		Frame pending;
		unsigned tick = 0;
	public:
		static_assert(std::atomic<unsigned>::is_always_lock_free);
		void Reset() { epoch.fetch_add(1, std::memory_order_acq_rel); }
		bool Active() const { return active.load(std::memory_order_acquire) == epoch.load(std::memory_order_acquire); }
		template<class Capture>
		void Write(unsigned now, Capture capture) {
			if (!Active()) return;
			if (locked.test_and_set(std::memory_order_acquire)) {
				busy.fetch_add(1, std::memory_order_relaxed);
				return;
			}
			if (binding.body && binding.epoch == epoch.load(std::memory_order_acquire)) {
				if (!pending.exports) tick = now;
				capture(binding, pending);
			}
			locked.clear(std::memory_order_release);
		}
		void Advance(Binding next, unsigned now, Frame& out) {
			out = Frame();
			if (locked.test_and_set(std::memory_order_acquire)) {
				Reset();
				out.busy = 1;
				return;
			}
			const bool same = binding.body == next.body && binding.world == next.world
				&& binding.vehicle == next.vehicle && binding.proxy == next.proxy
				&& binding.epoch == epoch.load(std::memory_order_acquire);
			if (same && next.frame - binding.frame == 1) {
				out = pending;
				out.available = true;
				out.bindFrame = binding.frame;
				out.ageMs = pending.exports ? now - tick : 0;
			} else {
				out.stale = pending.exports;
				Reset();
			}
			out.busy += busy.exchange(0, std::memory_order_relaxed);
			pending = Frame();
			next.epoch = epoch.load(std::memory_order_acquire);
			binding = next;
			active.store(next.body ? next.epoch : 0, std::memory_order_release);
			locked.clear(std::memory_order_release);
		}
	};
}
