#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include "HavokUnits.h"

namespace SupportContactDiagnostic
{
	constexpr unsigned kCapacity = 256;
	constexpr unsigned kRaysPerFrame = 32;
	constexpr unsigned kWorstCount = 4;
	constexpr unsigned kMaxAgeMs = 250;
	constexpr unsigned kMaxAgeFrames = 8;
	constexpr unsigned kReportMs = 1000;
	constexpr float kRayHalfLength = 20;

	struct Binding {
		std::uintptr_t body = 0, world = 0;
		unsigned refID = 0, baseID = 0, proxyID = 0, cellID = 0;
		unsigned frame = 0, filter = 0, epoch = 0;
	};
	struct Sample {
		Binding binding;
		std::uintptr_t ground = 0;
		float position[3] = {}, normal[3] = {}, gap = 0;
		float origin[3] = {}, axes[3][3] = {};
		unsigned tick = 0;
		bool oursIsA = true, baselineReject = false, priorReject = false, toi = false;
	};
	struct RayComparison {
		float normal[3] = {}, angle = 0;
		unsigned frame = 0;
		bool matched = false;
	};
	constexpr unsigned kEnergyContacts = 16;
	struct FrameContacts {
		struct Contact { Sample sample; RayComparison ray; } contacts[kEnergyContacts];
		unsigned count = 0, total = 0, older = 0, tick = 0;
		bool available = false;
	};
	inline bool LocalHullPoint(const Sample& sample, float local[3])
	{
		//0xdabca0: p is on b; p + n * separation is on a
		for (unsigned axis = 0; axis < 3; ++axis) {
			local[axis] = 0;
			for (unsigned i = 0; i < 3; ++i) {
				float hull = sample.position[i] + (sample.oursIsA ? sample.normal[i] * sample.gap : 0);
				local[axis] += sample.axes[axis][i] * (hull - sample.origin[i]);
			}
			local[axis] *= HavokUnits::kGameUnitsPerPosition;
			if (!std::isfinite(local[axis])) return false;
		}
		return true;
	}
	struct Drops {
		unsigned busy = 0, full = 0, unbound = 0, epoch = 0, publishBusy = 0, drainBusy = 0;
	};

	inline bool SameBinding(const Binding& a, const Binding& b)
	{
		return a.body == b.body && a.world == b.world && a.refID == b.refID
			&& a.baseID == b.baseID && a.proxyID == b.proxyID && a.cellID == b.cellID
			&& a.filter == b.filter;
	}

	class Mailbox {
		std::atomic_flag locked = ATOMIC_FLAG_INIT;
		std::atomic<unsigned> epoch{1}, publishedEpoch{0}, busy{0}, full{0}, unbound{0};
		std::atomic<unsigned> invalidated{0}, publishBusy{0}, drainBusy{0};
		Binding binding;
		Sample pending[kCapacity];
		unsigned count = 0;
	public:
		static_assert(std::atomic<unsigned>::is_always_lock_free);
		void Reset() { epoch.fetch_add(1, std::memory_order_acq_rel); }
		bool Current(unsigned value) const { return epoch.load(std::memory_order_acquire) == value; }
		bool Active() const {
			unsigned published = publishedEpoch.load(std::memory_order_acquire);
			return published && Current(published);
		}
		bool Bind(Binding next) {
			if (locked.test_and_set(std::memory_order_acquire)) {
				Reset();
				publishBusy.fetch_add(1, std::memory_order_relaxed);
				return false;
			}
			if (!SameBinding(binding, next)) Reset();
			next.epoch = epoch.load(std::memory_order_acquire);
			binding = next;
			publishedEpoch.store(next.refID ? next.epoch : 0, std::memory_order_release);
			locked.clear(std::memory_order_release);
			return true;
		}
		template<class Clock>
		bool Push(std::uintptr_t body, std::uintptr_t world, Sample sample, Clock clock) {
			if (!Active()) return false;
			if (locked.test_and_set(std::memory_order_acquire)) {
				if (Active()) busy.fetch_add(1, std::memory_order_relaxed);
				return false;
			}
			bool stored = false;
			if (!binding.refID || !Current(binding.epoch)) {
				locked.clear(std::memory_order_release);
				return false;
			}
			if (binding.body != body || binding.world != world)
				unbound.fetch_add(1, std::memory_order_relaxed);
			else if (count == kCapacity) full.fetch_add(1, std::memory_order_relaxed);
			else {
				sample.binding = binding;
				sample.tick = clock();
				pending[count++] = sample;
				stored = true;
			}
			locked.clear(std::memory_order_release);
			return stored;
		}
		unsigned Drain(unsigned frame, Sample (&output)[kCapacity]) {
			if (locked.test_and_set(std::memory_order_acquire)) {
				drainBusy.fetch_add(1, std::memory_order_relaxed);
				return 0;
			}
			unsigned copied = 0, retained = 0;
			for (unsigned i = 0; i < count; ++i) {
				if (!Current(pending[i].binding.epoch)) invalidated.fetch_add(1, std::memory_order_relaxed);
				else if (frame == pending[i].binding.frame) pending[retained++] = pending[i];
				else output[copied++] = pending[i];
			}
			count = retained;
			locked.clear(std::memory_order_release);
			return copied;
		}
		Drops TakeDrops() {
			return { busy.exchange(0), full.exchange(0), unbound.exchange(0),
				invalidated.exchange(0), publishBusy.exchange(0), drainBusy.exchange(0) };
		}
	};

	struct Geometry {
		float ground[3] = {}, normal[3] = {}, from[3] = {}, to[3] = {};
	};
	inline bool Unit(const float in[3], float out[3])
	{
		float length2 = 0;
		for (unsigned i = 0; i < 3; ++i) {
			if (!std::isfinite(in[i])) return false;
			length2 += in[i] * in[i];
		}
		if (!std::isfinite(length2) || length2 < .000001f) return false;
		float scale = 1 / std::sqrt(length2);
		for (unsigned i = 0; i < 3; ++i) out[i] = in[i] * scale;
		return true;
	}
	inline bool GroundRay(const Sample& sample, Geometry& out)
	{
		if (!std::isfinite(sample.gap) || !Unit(sample.normal, out.normal)) return false;
		float normalLength2 = sample.normal[0] * sample.normal[0]
			+ sample.normal[1] * sample.normal[1] + sample.normal[2] * sample.normal[2];
		if (normalLength2 < .99f || normalLength2 > 1.01f) return false;
		//0xdabca0 stores the b surface point, b-to-a normal and signed surface separation
		for (unsigned i = 0; i < 3; ++i) {
			if (!std::isfinite(sample.position[i])) return false;
			out.ground[i] = (sample.position[i] + (sample.oursIsA ? 0 : sample.normal[i] * sample.gap))
				* HavokUnits::kGameUnitsPerPosition;
			if (!sample.oursIsA) out.normal[i] = -out.normal[i];
			out.from[i] = out.ground[i] + out.normal[i] * kRayHalfLength;
			out.to[i] = out.ground[i] - out.normal[i] * kRayHalfLength;
			if (!std::isfinite(out.from[i]) || !std::isfinite(out.to[i])) return false;
		}
		return true;
	}
	inline bool Angle(const float contact[3], const float ray[3], float& degrees)
	{
		float unit[3];
		if (!Unit(ray, unit)) return false;
		float dot = contact[0] * unit[0] + contact[1] * unit[1] + contact[2] * unit[2];
		if (!std::isfinite(dot)) return false;
		if (dot < -1) dot = -1;
		if (dot > 1) dot = 1;
		degrees = std::acos(dot) * 57.2957795131f;
		return true;
	}
	inline bool Stale(const Sample& sample, unsigned frame, unsigned tick)
	{
		return tick - sample.tick > kMaxAgeMs || frame - sample.binding.frame > kMaxAgeFrames;
	}
}
