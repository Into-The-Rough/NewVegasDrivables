#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>

namespace PedestrianContact
{
	constexpr unsigned kCapacity = 8, kTorsoBones = 4, kBones = 8;
	struct Binding
	{
		unsigned ticket = 0;
		std::uintptr_t hull = 0, bones[kBones] = {};
	};
	struct Contact
	{
		unsigned ticket = 0, bone = 0;
		alignas(16) float hullPivot[4] = {}, bodyPivot[4] = {};
	};
	class Mailbox
	{
		std::atomic_flag locked = ATOMIC_FLAG_INIT;
		Binding bindings[kCapacity];
		Contact contacts[kCapacity];
		struct Lock
		{
			std::atomic_flag& flag;
			bool held;
			Lock(std::atomic_flag& f, bool wait) : flag(f), held(!f.test_and_set(std::memory_order_acquire))
			{
				while (wait && !held) held = !f.test_and_set(std::memory_order_acquire);
			}
			~Lock() { if (held) flag.clear(std::memory_order_release); }
		};
	public:
		void Bind(unsigned slot, const Binding& binding)
		{
			Lock lock(locked, true);
			bindings[slot] = binding;
			contacts[slot] = {};
		}
		void Reset()
		{
			Lock lock(locked, true);
			for (unsigned i = 0; i < kCapacity; ++i) { bindings[i] = {}; contacts[i] = {}; }
		}
		bool Match(std::uintptr_t hull, std::uintptr_t body, Contact& out)
		{
			Lock lock(locked, false);
			if (!lock.held) return false;
			for (unsigned i = 0; i < kCapacity; ++i) {
				const auto& b = bindings[i];
				if (!b.ticket || b.hull != hull || contacts[i].ticket) continue;
				for (unsigned j = 0; j < kBones; ++j)
					if (body && b.bones[j] == body) { out.ticket = b.ticket; out.bone = j; return true; }
			}
			return false;
		}
		void Push(const Contact& contact)
		{
			Lock lock(locked, false);
			if (!lock.held) return;
			for (unsigned i = 0; i < kCapacity; ++i)
				if (bindings[i].ticket == contact.ticket && !contacts[i].ticket) {
					contacts[i] = contact; return;
				}
		}
		Contact Take(unsigned slot)
		{
			Lock lock(locked, true);
			Contact result = contacts[slot];
			if (result.ticket) { bindings[slot] = {}; contacts[slot] = {}; }
			return result;
		}
	};

	inline const char* SnagRelease(float age, float separation, float breakStretch)
	{
		if (!std::isfinite(age) || !std::isfinite(separation) || !std::isfinite(breakStretch)) return "nonfinite";
		if (separation > breakStretch) return "snag-stretched";
		//cleanup ceiling for a trapped limb; ordinary release comes from spring extension
		if (age >= 5.0f) return "safety-timeout";
		return nullptr;
	}
}
