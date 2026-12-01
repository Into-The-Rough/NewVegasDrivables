#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "MountShots.h"
#include "MountPairRegistry.h"
#include "VehicleInspectionAccess.h"
#include "SessionLimits.h"
#include "Log.h"
#include <atomic>

namespace Drivables::MountShots {
	constexpr UInt32 kRides = kMaxAiSessions + 1;
	constexpr unsigned kLogFrames = 120;
	//sub_9c0d80 asks the result filter 0x9c2c80 ahead of its hitscan length and aim writes
	constexpr UInt32 kRaySite = 0x9C1228;
	using ResultFilterFn = bool(__cdecl*)(TESObjectREFR*, void*, Projectile*, TESForm*);
	//sub_9c0d80 starts a round's pass-by sound here unless the round struck the player's capsule, thiscall retn 10h
	constexpr UInt32 kPassBySite = 0x9C18D5;
	//projectile impactDataList head {record, next}, a record opens with the ref it struck
	constexpr UInt32 kImpactList = 0x88;
	constexpr UInt32 kPlayerRefID = 0x14;

	//travelling rounds reach the filter on the ai linear task thread
	static MountProxyPair::Registry s_rides;
	static UInt32 s_riders[kRides];
	static UInt32 s_riderCount = 0;
	static std::atomic<unsigned> s_passed{0};
	static UInt32 s_rayNext = 0;
	static UInt32 s_passByNext = 0;
	static std::atomic<unsigned> s_struck{0};
	static bool s_installed = false;

	static bool __cdecl OwnMount(TESObjectREFR* ref, Projectile* projectile)
	{
		if (!ref || !projectile) return false;
		TESObjectREFR* shooter = projectile->sourceRef;
		if (!shooter || s_rides.HorseForRider(shooter->refID) != ref->refID) return false;
		s_passed.fetch_add(1, std::memory_order_relaxed);
		return true;
	}

	//every AddImpact override asks the filter again, the contact listeners only ask here
	template<UInt32 kSite>
	class ImpactFilterHook {
		static inline CallDetour s_detour;

		static bool __cdecl Hook(TESObjectREFR* ref, void* body, Projectile* projectile, TESForm* base)
		{
			return !OwnMount(ref, projectile)
				&& reinterpret_cast<ResultFilterFn>(s_detour.GetOverwrittenAddr())(ref, body, projectile, base);
		}

	public:
		ImpactFilterHook() { s_detour.ReplaceCall(kSite, (UInt32)Hook); }
	};

	//ebx and ebp stay sub_9c0d80's, the hull shots thunk chained behind reads its frame through them
	__declspec(naked) static void RayFilterThunk()
	{
		__asm {
			push dword ptr [esp+0Ch]
			push dword ptr [esp+8]
			call OwnMount
			add esp, 8
			test al, al
			jnz refuse
			jmp dword ptr [s_rayNext]
		refuse:
			xor eax, eax
			ret
		}
	}

	//a seated rider sits clear of its capsule, the engine takes a round that struck it for one that went by
	static bool __cdecl StruckPlayerPair(const UInt8* projectile)
	{
		if (!projectile) return false;
		const UInt32 horse = s_rides.HorseForRider(kPlayerRefID);
		struct Node {
			const void* record;
			const Node* next;
		};
		for (const Node* node = (const Node*)(projectile + kImpactList); node; node = node->next) {
			if (!node->record) continue;
			const TESObjectREFR* ref = *(const TESObjectREFR* const*)node->record;
			const UInt32 id = ref ? ref->refID : 0;
			if (id && (id == kPlayerRefID || id == horse)) {
				s_struck.fetch_add(1, std::memory_order_relaxed);
				return true;
			}
		}
		return false;
	}

	//sub_9c0d80 keeps its projectile at [ebx+0Ch], SetPosition and Play return at once on an empty handle
	__declspec(naked) static void PassByThunk()
	{
		__asm {
			push ecx
			push dword ptr [ebx+0Ch]
			call StruckPlayerPair
			add esp, 4
			pop ecx
			test al, al
			jnz withhold
			jmp dword ptr [s_passByNext]
		withhold:
			mov eax, [esp+4]
			mov dword ptr [eax], 0FFFFFFFFh
			mov byte ptr [eax+4], 0
			mov dword ptr [eax+8], 0
			ret 10h
		}
	}

	void InitHooks()
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		const UInt32 sites[] = {0x979543, 0x9AB9DE, 0x9B3CEE, 0x9B45AF, 0x9B899D, kRaySite};
		for (UInt32 site : sites) {
			if (*(UInt8*)site != 0xE8) {
				Log("mount shots: unavailable, filter call rewritten at %08X, riders can shoot their own mounts", site);
				return;
			}
		}
		//BeamProjectile::AddImpact
		ImpactFilterHook<0x979543>();
		//ContinuousBeamProjectile::AddImpact
		ImpactFilterHook<0x9AB9DE>();
		//FlameProjectile::AddImpact
		ImpactFilterHook<0x9B3CEE>();
		//GrenadeProjectile::AddImpact
		ImpactFilterHook<0x9B45AF>();
		//MissileProjectile::AddImpact
		ImpactFilterHook<0x9B899D>();
		s_rayNext = kRaySite + 5 + *(SInt32*)(kRaySite + 1);
		WriteRelCall(kRaySite, (UInt32)RayFilterThunk);
		s_installed = true;
		Log("mount shots: a rider's rounds pass their own mount, ray filter chained to %08X",
			s_rayNext);
		if (*(UInt8*)kPassBySite != 0xE8) {
			Log("mount shots: pass-by sound call rewritten at %08X, rounds that strike a mounted player still whiz", kPassBySite);
			return;
		}
		s_passByNext = kPassBySite + 5 + *(SInt32*)(kPassBySite + 1);
		WriteRelCall(kPassBySite, (UInt32)PassByThunk);
		Log("mount shots: rounds that strike the player's pair make no pass-by sound, sound call chained to %08X", s_passByNext);
	}

	void Refresh()
	{
		if (!s_installed) return;
		UInt32 rides[kRides], riders[kRides], live = 0;
		UInt32 count = VehicleInspectionAccess::DrivenVehicles(rides, kRides);
		for (UInt32 i = 0; i < count; i++) {
			UInt32 rider = VehicleInspectionAccess::DriverForVehicle(rides[i]);
			if (!rider || !VehicleInspectionAccess::ActorRideFor(rider).livingMount) continue;
			if (s_rides.Bind(rider, rides[i])) riders[live++] = rider;
		}
		for (UInt32 i = 0; i < s_riderCount; i++) {
			bool riding = false;
			for (UInt32 j = 0; j < live && !riding; j++) riding = riders[j] == s_riders[i];
			if (!riding) s_rides.Unbind(s_riders[i]);
		}
		for (UInt32 i = 0; i < live; i++) s_riders[i] = riders[i];
		s_riderCount = live;
		static unsigned frames = 0;
		if (++frames < kLogFrames) return;
		frames = 0;
		unsigned passed = s_passed.exchange(0, std::memory_order_relaxed);
		if (passed) Log("mount shots: %u own rounds passed their mounts", passed);
		unsigned struck = s_struck.exchange(0, std::memory_order_relaxed);
		if (struck) Log("mount shots: %u rounds struck the player's pair without a pass-by sound", struck);
	}

	void Reset()
	{
		s_rides.Reset();
		s_riderCount = 0;
	}
}
