#include "nvse/GameAPI.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/havok.h"
#include "Config.h"
#include "WalkerPush.h"
#include "WalkerPushPolicy.h"
#include "Log.h"
#include <atomic>
#include <cmath>
#include <cstddef>

namespace Drivables {
	extern Config s_cfgGlobal;
}

namespace Drivables::WalkerPush {
	//hkpCharacterObjectInteractionEvent and its result as 0xCACF80 fills them
	struct Interaction {
		float position[4];
		float normal[4];
		float impulse;
		float dt;
		float closing;
		float massInv;
		hkpRigidBody* body;
	};

	static_assert(offsetof(Interaction, dt) == 0x24 && offsetof(Interaction, body) == 0x30);

	struct Shove {
		float impulse[4];
		float position[4];
	};

	using Callback = void(__thiscall*)(void*, void*, const Interaction*, Shove*);
	//slot 5 of bhkCharacterController's proxy listener, 0xC6F280 in the retail exe
	constexpr UInt32 kCallbackSlot = 0x10C49AC;
	constexpr UInt32 kMoveLimitMass = 0x11B0128;
	static Callback s_original;
	static std::atomic<UInt32> s_shoves{0};
	static std::atomic<float> s_mass{0}, s_asked{0}, s_given{0};

	static bool LiveHull(const hkpRigidBody* body)
	{
		return body && (body->layerType & 0x7F) == LAYER_CAMERAPICK && body->motion.bodyMassInv > 0;
	}

	//runs on whichever thread moves the walker
	static void __fastcall Interact(void* listener, void*, void* proxy, const Interaction* event, Shove* shove)
	{
		Tuning tuning{s_cfgGlobal.walkerPushRate, s_cfgGlobal.walkerPushFullMass, s_cfgGlobal.walkerPushStopMass};
		const hkpRigidBody* body = event && shove ? event->body : nullptr;
		if (!(tuning.rate > 0) || !LiveHull(body)) {
			s_original(listener, proxy, event, shove);
			return;
		}
		float mass = 1.0f / body->motion.bodyMassInv;
		float asked[4];
		for (int i = 0; i < 4; ++i) asked[i] = shove->impulse[i] * kEngineGain;
		s_original(listener, proxy, event, shove);
		//the engine drops the whole shove from its mass limit up
		if (mass >= *(float*)kMoveLimitMass)
			for (int i = 0; i < 4; ++i) shove->impulse[i] = asked[i];
		float share = Share(tuning, mass, event->dt);
		float full = sqrtf(shove->impulse[0] * shove->impulse[0] + shove->impulse[1] * shove->impulse[1]
			+ shove->impulse[2] * shove->impulse[2]);
		for (int i = 0; i < 4; ++i) shove->impulse[i] *= share;
		if (!(full > 0)) return;
		s_mass.store(mass, std::memory_order_relaxed);
		s_asked.store(full, std::memory_order_relaxed);
		s_given.store(full * share, std::memory_order_relaxed);
		s_shoves.fetch_add(1, std::memory_order_relaxed);
	}

	void Report()
	{
		static UInt32 s_reported = 0, s_stamp = 0;
		UInt32 shoves = s_shoves.load(std::memory_order_relaxed);
		if (shoves == s_reported) return;
		UInt32 now = GetTickCount();
		if (now - s_stamp < 1000) return;
		Log("walker push: %u contacts, the last gave a %.0f kg hull %.2f of %.2f", shoves - s_reported,
			s_mass.load(std::memory_order_relaxed), s_given.load(std::memory_order_relaxed),
			s_asked.load(std::memory_order_relaxed));
		s_reported = shoves;
		s_stamp = now;
	}

	void InitHooks()
	{
		if (s_original) return;
		s_original = *(Callback*)kCallbackSlot;
		SafeWrite32(kCallbackSlot, (UInt32)Interact);
		Log("walker push: installed over %08X", (UInt32)s_original);
	}
}
