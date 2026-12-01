#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "FollowStandoff.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Log.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace Drivables::FollowStandoff
{
	struct Ring { float x, y, z, radius; };
	static Ring s_rings[2];
	static std::atomic<unsigned> s_published{0};
	static std::atomic<unsigned> s_redirects{0};
	static UInt32 s_ringHull = 0;
	static unsigned s_logFrames = 0;

	//the stop zone is 3d and a driving player's capsule parks above the ride, so followers aim at the footprint edge
	static const NiVector3* __cdecl FollowLeaderPosition(Actor* leader, Actor* follower, const NiVector3* engine)
	{
		if (!engine || !follower || leader != (Actor*)PlayerCharacter::GetSingleton()) return engine;
		Ring ring = s_rings[s_published.load(std::memory_order_acquire) & 1];
		if (!(ring.radius > 0)) return engine;
		float dx = follower->position.x - ring.x, dy = follower->position.y - ring.y;
		float distance = sqrtf(dx * dx + dy * dy);
		if (!(distance > 1.0f)) { dx = 1.0f; dy = 0; distance = 1.0f; }
		thread_local NiVector3 point;
		point.x = ring.x + dx / distance * ring.radius;
		point.y = ring.y + dy / distance * ring.radius;
		point.z = ring.z;
		s_redirects.fetch_add(1, std::memory_order_relaxed);
		return &point;
	}

	//0x8E1254 mov eax,[edx+1F4h] / call eax, leader in ecx, follower is ProcessFollow's arg_0
	static void __declspec(naked) LeaderPositionThunkA()
	{
		__asm {
			push ecx
			call dword ptr [edx + 0x1F4]
			pop ecx
			push eax
			push dword ptr [ebp + 8]
			push ecx
			call FollowLeaderPosition
			add esp, 12
			ret
		}
	}

	//0x8E219F mov edx,[eax+1F4h] / call edx
	static void __declspec(naked) LeaderPositionThunkB()
	{
		__asm {
			push ecx
			call dword ptr [eax + 0x1F4]
			pop ecx
			push eax
			push dword ptr [ebp + 8]
			push ecx
			call FollowLeaderPosition
			add esp, 12
			ret
		}
	}

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		static const UInt8 kSiteA[8] = { 0x8B, 0x82, 0xF4, 0x01, 0x00, 0x00, 0xFF, 0xD0 };
		static const UInt8 kSiteB[8] = { 0x8B, 0x90, 0xF4, 0x01, 0x00, 0x00, 0xFF, 0xD2 };
		if (memcmp((void*)0x8E1254, kSiteA, 8) || memcmp((void*)0x8E219F, kSiteB, 8)) {
			Log("follow standoff: HighProcess::ProcessFollow bytes differ, not installed");
			return;
		}
		WriteRelCall(0x8E1254, (UInt32)LeaderPositionThunkA);
		WriteRelCall(0x8E219F, (UInt32)LeaderPositionThunkB);
		for (UInt32 i = 5; i < 8; i++) {
			SafeWrite8(0x8E1254 + i, 0x90);
			SafeWrite8(0x8E219F + i, 0x90);
		}
		Log("follow standoff: leader position sites installed");
	}

	static float FootprintRadius(TESObjectREFR* ride)
	{
		TESForm* base = ride->baseForm;
		if (base && base->IsBoundObject()) {
			const auto& bounds = ((TESBoundObject*)base)->bounds;
			if (bounds[3] > bounds[0] && bounds[4] > bounds[1]) {
				float x = (std::max)(fabsf((float)bounds[0]), fabsf((float)bounds[3]));
				float y = (std::max)(fabsf((float)bounds[1]), fabsf((float)bounds[4]));
				return (std::max)(x, y) * ride->GetScale();
			}
		}
		NiNode* root = ride->GetRefNiNode();
		NiBound* bound = root ? root->m_kWorldBound : nullptr;
		return bound && bound->radius > 1.0f ? bound->radius : 0;
	}

	void Update()
	{
		UInt32 rideID = GetPlayerVehicle();
		TESForm* form = rideID ? LookupForm(rideID) : nullptr;
		TESObjectREFR* ride = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		Ring ring = {};
		if (ride) {
			float radius = FootprintRadius(ride);
			if (std::isfinite(radius) && radius > 0 && std::isfinite(ride->position.x))
				ring = { ride->position.x, ride->position.y, ride->position.z, radius };
		}
		unsigned next = s_published.load(std::memory_order_relaxed) + 1;
		s_rings[next & 1] = ring;
		s_published.store(next, std::memory_order_release);
		if (rideID != s_ringHull) {
			s_ringHull = rideID;
			s_logFrames = 0;
			s_redirects.store(0, std::memory_order_relaxed);
			if (rideID) Log("follow standoff: ride %08X footprint radius %.0f", rideID, ring.radius);
		}
		if (!rideID || ++s_logFrames < 600) return;
		s_logFrames = 0;
		unsigned redirects = s_redirects.exchange(0, std::memory_order_relaxed);
		if (redirects) Log("follow standoff: ride %08X followers held at the footprint edge, %u redirects", rideID, redirects);
	}
}
