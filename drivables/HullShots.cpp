#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "HullShots.h"
#include "OneBody.h"
#include "RideApi.h"
#include "SealedCab.h"
#include "TravellingShotPolicy.h"
#include "Log.h"
#include "internal/havok.h"
#include <Windows.h>
#include <cmath>

namespace Drivables::HullShots {
	//bhkcollisionfilter::setlayercollision(a, b, enable), writes both rows
	constexpr UInt32 kSetLayerCollision = 0xC827F0;
	//a 64-bit mask per layer, filled once by 0xc828f0 from bhkworld::initsystem
	constexpr UInt32 kLayerMatrix = 0x1267F20;
	//a driven hull's layer, 0xc828f0 clears it against projectiles
	constexpr UInt32 kLayerCameraPick = 35;
	constexpr UInt32 kLayerProjectile = 6;
	//sub_9c0d80's per-result filter ahead of addimpact, cdecl(ref, node, projectile, base)
	constexpr UInt32 kResultFilterSite = 0x9C1228;
	constexpr UInt32 kResultFilter = 0x9C2C80;
	//sub_9c0d80's frame: pick origin, origin-to-end delta, this result's fraction
	constexpr SInt32 kFrameOrigin = -0x28, kFrameDelta = -0x34, kFrameFraction = -0x90;
	//sub_9c0d80's first argument, the pick, sits past the saved ebx and return address
	constexpr UInt32 kArgsPick = 0x8;
	//bhkpickdata's all-hits collector, its hkarray of 96-byte hkpworldraycastoutput
	constexpr UInt32 kPickCollector = 0xA8, kCollectorHits = 0x10, kCollectorCount = 0x14;
	constexpr UInt32 kOwnLogs = 20;

	static DWORD s_mainThread = 0;
	static UInt32 s_ownLogs = 0;
	static bool s_installed = false;

	using ResultFilterFn = bool(__cdecl*)(TESObjectREFR*, void*, Projectile*, TESForm*);

	static bool LayerCollides(UInt32 a, UInt32 b)
	{
		const UInt32* row = (const UInt32*)kLayerMatrix + 2 * a;
		return ((row[b >> 5] >> (b & 31)) & 1) != 0;
	}

	const UInt8* BoneHit(const RayHits& hits, UInt32 refID, float afterFraction)
	{
		return TravellingShots::NearestBoneHit(hits.data, hits.count, refID, afterFraction, [](const UInt8* root) {
			TESObjectREFR* owner = ((const hkCdBody*)root)->GetParentRef();
			return owner ? owner->refID : 0u;
		});
	}

	float BoneHitDistance(const RayHits& hits, UInt32 refID, float afterFraction)
	{
		const UInt8* hit = BoneHit(hits, refID, afterFraction);
		return hit ? TravellingShots::HitFraction(hit) * hits.length : INFINITY;
	}

	float ContactDistance(const RayHits& hits, UInt32 refID, float afterFraction, float nearDistance)
	{
		if (!(hits.length > 0)) return INFINITY;
		return hits.length * TravellingShots::NearestOwnedFraction(hits.data, hits.count, refID, afterFraction, nearDistance / hits.length, [](const UInt8* root) {
			TESObjectREFR* owner = ((const hkCdBody*)root)->GetParentRef();
			return owner ? owner->refID : 0u;
		});
	}

	bool Installed() { return s_installed; }

	static bool __cdecl ResultFilter(TESObjectREFR* ref, void* node, Projectile* projectile, TESForm* base,
		const UInt8* frame, const UInt8* args)
	{
		bool admitted = reinterpret_cast<ResultFilterFn>(kResultFilter)(ref, node, projectile, base);
		if (!admitted || !ref || !projectile || GetCurrentThreadId() != s_mainThread
			|| !OneBody::IsHull(ref->refID)) return admitted;
		const UInt32 hullID = ref->refID;
		TESObjectREFR* shooter = projectile->sourceRef;
		if (shooter && ActorVehicle(shooter->refID) == hullID) {
			if (s_ownLogs < kOwnLogs) {
				s_ownLogs++;
				Log("hull shots: %08X fired from inside %08X, passes its own hull", shooter->refID, hullID);
			}
			return false;
		}
		const NiVector3& origin = *(const NiVector3*)(frame + kFrameOrigin);
		const NiVector3& delta = *(const NiVector3*)(frame + kFrameDelta);
		const float fraction = *(const float*)(frame + kFrameFraction);
		NiVector3 contact(origin.x + delta.x * fraction, origin.y + delta.y * fraction, origin.z + delta.z * fraction);
		const UInt8* collector = *(const UInt8* const*)(*(const UInt8* const*)(args + kArgsPick) + kPickCollector);
		RayHits hits;
		if (collector) {
			hits.data = *(const UInt8* const*)(collector + kCollectorHits);
			hits.count = *(const SInt32*)(collector + kCollectorCount);
		}
		hits.length = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
		return SealedCab::RayContact(projectile, ref, origin, contact, hits, fraction);
	}

	//hands the caller's frame and argument base on after the original four
	__declspec(naked) static void ResultFilterThunk()
	{
		__asm {
			push ebx
			push ebp
			push dword ptr [esp+18h]
			push dword ptr [esp+18h]
			push dword ptr [esp+18h]
			push dword ptr [esp+18h]
			call ResultFilter
			add esp, 18h
			ret
		}
	}

	void InitHooks(UInt32 mainThreadId)
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		s_mainThread = mainThreadId;
		bool site = *(UInt8*)kResultFilterSite == 0xE8
			&& kResultFilterSite + 5 + *(SInt32*)(kResultFilterSite + 1) == kResultFilter;
		if (!site) {
			Log("hull shots: unavailable, ray result filter call rewritten, driven hulls stay shot-through");
			return;
		}
		bool before = LayerCollides(kLayerCameraPick, kLayerProjectile);
		WriteRelCall(kResultFilterSite, (UInt32)ResultFilterThunk);
		CdeclCall<void>(kSetLayerCollision, kLayerCameraPick, kLayerProjectile, true);
		s_installed = true;
		Log("hull shots: installed, camera-pick vs projectile %u -> %u",
			before ? 1u : 0u, LayerCollides(kLayerCameraPick, kLayerProjectile) ? 1u : 0u);
	}
}
