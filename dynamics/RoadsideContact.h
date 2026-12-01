#pragma once

#include "BumperContact.h"

namespace RoadsideContact
{
	constexpr unsigned kPending = 8;
	constexpr unsigned kMaxAgeMs = 125;
	constexpr float kMinSpeed = .2f;
	constexpr float kQueryHalfLength = 24;
	//a strike needs at least this much of its unit normal level, a near-vertical roof or floor touch is not one
	constexpr float kMinLevel = .25f;

	struct Hit {
		BumperContact::Binding vehicle;
		std::uintptr_t other = 0, shape = 0;
		unsigned group = 0, tick = 0;
		float point[3] = {}, outward[3] = {}, closing = 0;
		float linear[3] = {}, inverseMass = 0;
	};

	//share of its closing speed a hull keeps once a prop takes its work out of the impact energy
	inline float Retain(float energyKJ, float workKJ)
	{
		if (!std::isfinite(energyKJ) || energyKJ <= 0 || !std::isfinite(workKJ)) return 1;
		float kept = energyKJ - workKJ;
		return std::sqrt((kept > 0 ? kept : 0) / energyKJ);
	}

	//normal speed handed back after the solver stopped a hull on a prop that gave way, never a push past its kept share
	inline float GiveBack(float before, float now, float retain)
	{
		float target = before * retain;
		if (!std::isfinite(target) || target <= 0 || !std::isfinite(now)) return 0;
		float change = target - now;
		if (change > target) change = target;
		return change > 0 ? change : 0;
	}

	inline bool EndContact(const BumperContact::Binding& b, const float* local, const float* outward) {
		if (!b.refID || !std::isfinite(b.length[0]) || !std::isfinite(b.length[1])
			|| b.length[1] <= b.length[0]) return false;
		for (unsigned i = 0; i < 3; ++i)
			if (!std::isfinite(local[i]) || !std::isfinite(outward[i])) return false;
		//the physical hull end, not the decorative bumper mesh or slope-levelled wall rays.
		//anything but the ground under the car may be struck, a raised gate arm meets the sloped nose
		float inset = (b.length[1] - b.length[0]) * .2f;
		float level = std::sqrt(outward[0]*outward[0] + outward[1]*outward[1]);
		return outward[2] > -.65f && level >= kMinLevel
			&& ((outward[0] > .65f * level && local[0] >= b.length[1] - inset)
				|| (outward[0] < -.65f * level && local[0] <= b.length[0] + inset));
	}

	class Queue {
		std::atomic_flag locked = ATOMIC_FLAG_INIT;
		Hit pending[kPending];
		unsigned count = 0;
	public:
		void Push(const Hit& hit) {
			//never wait for the main thread inside a solver callback
			if (locked.test_and_set(std::memory_order_acquire)) return;
			for (unsigned i = 0; i < count; ++i) {
				auto& p = pending[i];
				if (p.vehicle.refID != hit.vehicle.refID || p.vehicle.epoch != hit.vehicle.epoch
					|| p.other != hit.other || p.shape != hit.shape || p.group != hit.group) continue;
				//keep the strongest pre-solver sample, without refreshing old energy on resting contacts
				if (hit.tick - p.tick > kMaxAgeMs || hit.closing > p.closing) p = hit;
				locked.clear(std::memory_order_release);
				return;
			}
			if (count < kPending) pending[count++] = hit;
			locked.clear(std::memory_order_release);
		}
		unsigned Drain(Hit (&out)[kPending]) {
			while (locked.test_and_set(std::memory_order_acquire)) {}
			unsigned size = count;
			std::memcpy(out, pending, size * sizeof(Hit));
			count = 0;
			locked.clear(std::memory_order_release);
			return size;
		}
		void Reset() { Hit discarded[kPending]; Drain(discarded); }
	};
}
