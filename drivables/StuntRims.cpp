#include "internal/prefix.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "drivables/StuntRims.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/SceneApi.h"
#include "drivables/Racing.h"
#include "drivables/Log.h"
#include <cmath>

namespace Drivables::StuntRims
{
	constexpr const char* kPlugin = "New Vegas Drivables.esm";
	//DrvStuntHoop and TDHoop01REF, the ten persistent hoops follow it in order
	constexpr UInt32 kHoopBase = 0x011C65, kFirstHoop = 0x030D6C;
	constexpr float kRescan = .25f, kRange = 9000;
	//published rings and bodies go stale once the player's plane stops refreshing them
	constexpr DWORD kStaleMs = 1000;

	static HoopRim::Ring s_rings[kMost];
	static unsigned s_count = 0;
	static void* volatile s_bodies[kMost];
	static volatile DWORD s_stamp = 0;
	static float s_wait = 0;
	static unsigned s_logged = ~0u;

	static bool Fresh() { return GetTickCount() - s_stamp <= kStaleMs; }

	bool IsHoop(const TESForm* base)
	{
		static UInt32 id = 0;
		if (!id) id = Racing::ResolveForm(kPlugin, kHoopBase);
		return base && id && base->refID == id;
	}

	static void Scan(TESObjectREFR* vehicle)
	{
		void* bodies[kMost] = {};
		s_count = 0;
		for (UInt32 i = 0; i < kMost; ++i) {
			UInt32 id = Racing::ResolveForm(kPlugin, kFirstHoop + i);
			TESForm* form = id ? LookupForm(id) : nullptr;
			if (!form || form->typeID != kFormType_TESObjectREFR) continue;
			auto ref = (TESObjectREFR*)form;
			if (!IsHoop(ref->baseForm) || ref->IsDeleted() || !ref->parentCell) continue;
			float dx = ref->position.x - vehicle->position.x, dy = ref->position.y - vehicle->position.y,
				dz = ref->position.z - vehicle->position.z;
			if (dx * dx + dy * dy + dz * dz > kRange * kRange) continue;
			NiAVObject* node = ref->GetRefNiNode();
			if (!node) continue;
			//the hoop mesh rings round its local y
			NiVector3 axis(node->m_transformWorld.rotate.MultiplyVector(_mm_set_ps(0, 0, 1, 0)));
			HoopRim::Ring ring;
			ring.centre = { ref->position.x / 70, ref->position.y / 70, ref->position.z / 70 };
			ring.axis = { axis.x, axis.y, axis.z };
			ring.scale = ref->GetScale();
			if (!HoopRim::Valid(ring)) continue;
			UInt8* worldObj = nullptr;
			NiAVObject* root = nullptr;
			bodies[s_count] = HkResolveBody(ref, &worldObj, &root);
			s_rings[s_count++] = ring;
		}
		for (unsigned i = 0; i < kMost; ++i)
			InterlockedExchangePointer((PVOID volatile*)&s_bodies[i], bodies[i]);
		if (s_count != s_logged) {
			s_logged = s_count;
			Log("stunt rims: %u hoops near %08X", s_count, vehicle->refID);
		}
	}

	void Update(TESObjectREFR* vehicle, float dt)
	{
		if (!vehicle || !std::isfinite(dt) || dt <= 0) return;
		s_wait -= dt;
		if (s_wait <= 0 || !Fresh()) { s_wait = kRescan; Scan(vehicle); }
		InterlockedExchange((volatile LONG*)&s_stamp, (LONG)GetTickCount());
	}

	unsigned Rings(HoopRim::Ring* out, unsigned most)
	{
		if (!out || !Fresh()) return 0;
		unsigned n = s_count < most ? s_count : most;
		for (unsigned i = 0; i < n; ++i) out[i] = s_rings[i];
		return n;
	}

	bool Ghost(const void* body)
	{
		if (!body || !Fresh()) return false;
		for (unsigned i = 0; i < kMost; ++i)
			if (s_bodies[i] == body) return true;
		return false;
	}
}
