#pragma once

#include "BumperContact.h"
#include "DynamicsCore.h"
#include "EasyRoads.h"

namespace HullStrike {
	constexpr unsigned kPending = 8;
	constexpr unsigned kWindows = 16;
	constexpr unsigned kMaxAgeMs = 125;
	//a strike is in progress until its hull has gone this long without a fresh contact
	constexpr unsigned kHoldMs = 150;
	//body up further than this from vertical is a tumble, left to physics
	constexpr float kUprightUp = 0.65f;

	struct Strike {
		BumperContact::Binding vehicle;
		unsigned tick = 0;
		float angular[3] = {}, closing = 0, rise = 0;
	};

	struct Window {
		BumperContact::Binding vehicle;
		unsigned tick = 0, opened = 0;
		float reference[3] = {}, gained[3] = {};
		float closing = 0, trimmed = 0;
		EasyRoads::Lift lift;
		bool foreign = false;
	};

	//tilt rate in rad/s the fixed world may lever into an upright hull over one strike, zero leaves the solver alone
	inline float TiltLimit(unsigned preset)
	{
		if (preset == DrivingDynamics::kHandlingArcade) return 0.4f;
		if (preset == DrivingDynamics::kHandlingBalanced) return 0.6f;
		return 0;
	}

	inline bool Upright(const float up[3])
	{
		float length = up[0] * up[0] + up[1] * up[1] + up[2] * up[2];
		return std::isfinite(length) && std::fabs(length - 1) < 0.02f && up[2] >= kUprightUp;
	}

	//holds the tilt gained since the window's reference to the allowance, spin about the body's up stays free
	inline bool Limit(Window& w, const float up[3], const float angular[3], float limit, float result[3])
	{
		//a hit from a body that can move shares this step, the next sample rebases past it
		if (w.foreign) {
			w.foreign = false;
			return false;
		}
		if (!(limit > 0) || !Upright(up)) return false;
		float change[3], yaw = 0;
		for (int i = 0; i < 3; ++i) {
			if (!std::isfinite(angular[i]) || !std::isfinite(w.reference[i]) || !std::isfinite(w.gained[i])) return false;
			change[i] = angular[i] - w.reference[i];
			yaw += change[i] * up[i];
		}
		float total[3], length = 0;
		for (int i = 0; i < 3; ++i) {
			total[i] = w.gained[i] + change[i] - up[i] * yaw;
			length += total[i] * total[i];
		}
		length = std::sqrt(length);
		if (!(length > limit)) {
			for (int i = 0; i < 3; ++i) w.gained[i] = total[i];
			return false;
		}
		float keep = limit / length;
		for (int i = 0; i < 3; ++i) {
			result[i] = angular[i] - total[i] * (1 - keep);
			w.gained[i] = total[i] * keep;
		}
		w.trimmed += length - limit;
		return true;
	}

	class Queue {
		std::atomic_flag locked = ATOMIC_FLAG_INIT;
		Strike pending[kPending];
		unsigned count = 0;

	public:
		void Push(const Strike& strike)
		{
			//never wait for the main thread inside a solver callback
			if (locked.test_and_set(std::memory_order_acquire)) return;
			bool known = false;
			for (unsigned i = 0; i < count && !known; ++i) {
				auto& p = pending[i];
				if (p.vehicle.refID != strike.vehicle.refID || p.vehicle.epoch != strike.vehicle.epoch) continue;
				//the first sample of a step holds the spin from before the solver touched it
				if (strike.tick - p.tick > kMaxAgeMs) p = strike;
				else if (strike.closing > p.closing) p.closing = strike.closing;
				known = true;
			}
			if (!known && count < kPending) pending[count++] = strike;
			locked.clear(std::memory_order_release);
		}

		unsigned Drain(Strike (&out)[kPending])
		{
			while (locked.test_and_set(std::memory_order_acquire)) {}
			unsigned size = count;
			std::memcpy(out, pending, size * sizeof(Strike));
			count = 0;
			locked.clear(std::memory_order_release);
			return size;
		}

		void Reset()
		{
			Strike discarded[kPending];
			Drain(discarded);
		}
	};

	class Windows {
		Window entries[kWindows];

	public:
		Window* begin() { return entries; }

		Window* end() { return entries + kWindows; }

		//a fresh contact on a hull already in a strike extends it, the allowance belongs to the whole strike
		Window* Open(const Strike& strike)
		{
			if (!strike.vehicle.refID) return nullptr;
			Window* empty = nullptr;
			for (auto& w : entries) {
				if (w.vehicle.refID == strike.vehicle.refID && w.vehicle.epoch == strike.vehicle.epoch) {
					w.tick = strike.tick;
					if (strike.closing > w.closing) w.closing = strike.closing;
					return &w;
				}
				if (!w.vehicle.refID && !empty) empty = &w;
			}
			if (!empty) return nullptr;
			*empty = {};
			empty->vehicle = strike.vehicle;
			empty->tick = empty->opened = strike.tick;
			empty->closing = strike.closing;
			for (int i = 0; i < 3; ++i) empty->reference[i] = strike.angular[i];
			empty->lift.reference = strike.rise;
			return empty;
		}

		void Release(const Strike& hit)
		{
			for (auto& w : entries)
				if (w.vehicle.refID && w.vehicle.refID == hit.vehicle.refID && w.vehicle.epoch == hit.vehicle.epoch) w.foreign = true;
		}
	};
}
