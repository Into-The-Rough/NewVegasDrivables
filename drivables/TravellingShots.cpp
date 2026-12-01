#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "TravellingShots.h"
#include "TravellingShotPolicy.h"
#include "HullShots.h"
#include "SealedCab.h"
#include "OneBody.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Log.h"
#include "VehicleInspectionAccess.h"
#include "SessionLimits.h"
#include "internal/havok.h"
#include <Windows.h>
#include <atomic>

namespace Drivables::TravellingShots {
	//push 24h at 0x9c698f, the material the listener's own impact passes
	constexpr UInt32 kListenerImpactMaterial = 0x24;
	//bool thiscall(ref, pos*, normal*, collidable*, shape key, material), retn 18h
	constexpr UInt32 kVtblAddImpact = 0x32C;
	//runtargetpick 0x9c055c, the projectile's controller then its filter
	constexpr UInt32 kProjectileController = 0x9306D0, kControllerFilter = 0x70C440;
	constexpr UInt32 kPickCtor = 0x4A3C20, kPickSetFrom = 0x4A3DA0, kPickSetTo = 0x4A3EB0, kPickSetFilter = 0x4A3F70,
					 kPickSetCollector = 0x4A3FB0, kCastPick = 0x458420;
	//hkpallrayhitcollector, eight hits in place after a 0x20 header, its hkarray at +0x10
	constexpr UInt32 kCollectorCtor = 0x4A3A70, kCollectorDtor = 0x4A3BC0, kCollectorSize = 0x320;
	constexpr UInt32 kCollectorHits = 0x10, kCollectorCount = 0x14;
	constexpr SInt32 kHitSanityLimit = 4096;
	//0x86f6a0 calls the projectile manager's impact pass here, after 0x86ee4e joins the ai threads
	constexpr UInt32 kImpactPassSite = 0x86F719;
	//projectile impactDataList tList head and hasImpacted, the missile's hit mode set by 0x9b8a20
	constexpr UInt32 kImpactList = 0x88, kHasImpacted = 0x90, kMissileHitMode = 0x150;
	//0x9c4da0 drops a record this way: 0x9b3490(record, 1) releases its body and frees it, 0x63f7b0 pops the head
	constexpr UInt32 kFreeImpact = 0x9B3490, kPopImpact = 0x63F7B0;
	constexpr UInt32 kPendingCapacity = 64, kDrivenCapacity = kMaxAiSessions + 1;
	constexpr UInt32 kOwnLogs = 20, kLogFirst = 40, kLogEvery = 25;

	using ImpactPassFn = void(__thiscall*)(void*, float);
	using AddImpactFn = bool(__thiscall*)(Projectile*, TESObjectREFR*, const NiVector3*, const NiVector3*, const void*,
		UInt32, UInt32);

	static UInt32 s_budget = 0, s_redirects = 0, s_ownLogs = 0, s_stale = 0, s_restored = 0;

	//written on the main thread before 0x86ec87 starts the ai threads, read by them until 0x86ee4e joins
	static UInt32 s_driven[kDrivenCapacity];
	static UInt32 s_drivenCount = 0;

	//a hull impact the ai thread accepted, settled on the main thread before the impact pass
	struct Pending {
		const UInt8* projectile;
		UInt32 projectileID, frame, hullID, hitMode;
		void* record;
		NiVector3 position, normal;
		const void* collidable;
		UInt32 key, material;
	};

	static CRITICAL_SECTION s_lock;
	static bool s_lockReady = false;
	static Pending s_pending[kPendingCapacity];
	static UInt32 s_pendingCount = 0, s_overflow = 0;
	static std::atomic<UInt32> s_frame{0};
	static bool s_settling = false;
	static ImpactPassFn s_impactPass = nullptr;

	class Collector {
		alignas(16) UInt8 bytes[kCollectorSize];

	public:
		Collector() { ThisCall<void>(kCollectorCtor, bytes); }

		~Collector() { ThisCall<void>(kCollectorDtor, bytes); }

		Collector(const Collector&) = delete;
		Collector& operator=(const Collector&) = delete;

		void* Get() { return bytes; }

		const UInt8* Hits() const { return *(const UInt8* const*)(bytes + kCollectorHits); }

		SInt32 Count() const { return *(const SInt32*)(bytes + kCollectorCount); }
	};

	struct Probe {
		bool budgetExceeded = false;
		bool solid = true;
		bool bone = false;
		UInt32 occupantID = 0;
		NiVector3 position = NiVector3(0, 0, 0);
		NiVector3 normal = NiVector3(0, 0, 0);
		const void* collidable = nullptr;
		SInt32 shapeKey = kNoShapeKey;
		float boneDistance = 0;
		float motionAngle = -1;
	};

	static bool Due(UInt32 count) { return count <= kLogFirst || count % kLogEvery == 0; }

	static void RunProbe(Projectile* projectile, TESObjectREFR* hull, const NiVector3& contact, Probe& probe)
	{
		if (!VehicleDriver(hull->refID)) return;
		auto* root = (NiAVObject*)GetVehicleNode(hull);
		NiBound* bound = root ? root->m_kWorldBound : nullptr;
		void* controller = ThisCall<void*>(kProjectileController, projectile);
		UInt8* tes = (UInt8*)TES::GetSingleton();
		if (!bound || !controller || !tes) return;
		ShotLine line;
		if (!MakeShotLine(&projectile->position.x, &contact.x, &projectile->vector104.x, bound->radius, line)) return;
		UInt32 scratch = 0;
		const UInt32 filter = *ThisCall<UInt32*>(kControllerFilter, controller, &scratch);
		NiVector3 from(line.origin[0], line.origin[1], line.origin[2]);
		NiVector3 to(0, 0, 0);
		LinePoint(line, line.length, &to.x);
		Collector collector;
		bhkPickData pick;
		ThisCall<void>(kPickCtor, &pick);
		for (SInt32& key : pick.shapeKeys) key = kNoShapeKey;
		ThisCall<void>(kPickSetFrom, &pick, &from);
		ThisCall<void>(kPickSetTo, &pick, &to);
		ThisCall<void>(kPickSetFilter, &pick, filter);
		ThisCall<void>(kPickSetCollector, &pick, collector.Get());
		ThisCall<void*>(kCastPick, tes, &pick);
		if (pick.budgetExceeded) {
			probe.budgetExceeded = true;
			return;
		}
		const SInt32 count = collector.Count();
		if (count < 0 || count > kHitSanityLimit || (count && !collector.Hits())) return;
		HullShots::RayHits hits;
		hits.data = collector.Hits();
		hits.count = count;
		hits.length = line.length;
		const float fraction = line.ContactFraction();
		NiVector3 contactOnLine(line.contact[0], line.contact[1], line.contact[2]);
		probe.solid = SealedCab::RayContact(projectile, hull, from, contactOnLine, hits, fraction, &probe.occupantID);
		if (probe.solid) return;
		const UInt8* hit = HullShots::BoneHit(hits, probe.occupantID, fraction);
		if (!hit) return;
		probe.bone = true;
		probe.boneDistance = HitFraction(hit) * line.length;
		LinePoint(line, probe.boneDistance, &probe.position.x);
		const float* normal = (const float*)hit;
		probe.normal = NiVector3(normal[0], normal[1], normal[2]);
		probe.collidable = HitRoot(hit);
		probe.shapeKey = LastShapeKey(hit);
		probe.motionAngle = line.motionAngle;
	}

	static bool Redirect(Projectile* projectile, TESObjectREFR* hull, const Probe& probe)
	{
		TESForm* form = LookupForm(probe.occupantID);
		if (!form || !form->IsActor()) return false;
		auto addImpact = *(AddImpactFn*)(*(UInt8**)projectile + kVtblAddImpact);
		const bool hit = addImpact(projectile, (TESObjectREFR*)form, &probe.position, &probe.normal, probe.collidable,
			(UInt32)probe.shapeKey, kListenerImpactMaterial);
		if (Due(++s_redirects))
			Log("travelling shots: %08X redirected from %08X to %08X, bone %.1f, motion angle %.1f, impact %u",
				projectile->refID, hull->refID, probe.occupantID, probe.boneDistance, probe.motionAngle, hit ? 1u : 0u);
		return hit;
	}

	static bool Driven(UInt32 refID)
	{
		for (UInt32 i = 0; i < s_drivenCount; i++)
			if (s_driven[i] == refID) return true;
		return false;
	}

	void Refresh()
	{
		UInt32 rides[kDrivenCapacity];
		UInt32 count = s_lockReady ? VehicleInspectionAccess::DrivenVehicles(rides, kDrivenCapacity) : 0, hulls = 0;
		for (UInt32 i = 0; i < count; i++)
			if (OneBody::IsHull(rides[i])) s_driven[hulls++] = rides[i];
		s_drivenCount = hulls;
	}

	void NoteImpact(void* projectile, TESObjectREFR* ref, const NiVector3* position, const NiVector3* normal,
		const void* collidable, UInt32 key, UInt32 material, UInt32 hitModeBefore)
	{
		if (!s_lockReady || s_settling || !projectile || !ref || !position || !normal || !Driven(ref->refID)) return;
		const UInt8* bytes = (const UInt8*)projectile;
		Pending entry = {bytes, ((TESForm*)projectile)->refID, s_frame.load(std::memory_order_acquire), ref->refID,
			hitModeBefore, *(void* const*)(bytes + kImpactList), *position, *normal, collidable, key, material};
		EnterCriticalSection(&s_lock);
		if (s_pendingCount < kPendingCapacity) s_pending[s_pendingCount++] = entry;
		else s_overflow++;
		LeaveCriticalSection(&s_lock);
	}

	//the queued hull impact still heads this live round's list and the pass has not run
	static Projectile* Current(const Pending& entry)
	{
		TESForm* form = LookupForm(entry.projectileID);
		if (form != (TESForm*)entry.projectile) return nullptr;
		auto* projectile = (Projectile*)form;
		if (projectile->IsDeleted() || entry.projectile[kHasImpacted]) return nullptr;
		if (*(const void* const*)(entry.projectile + kImpactList) != entry.record) return nullptr;
		return projectile;
	}

	static void Settle(const Pending& entry)
	{
		Projectile* projectile = Current(entry);
		TESForm* hullForm = projectile ? LookupForm(entry.hullID) : nullptr;
		if (!hullForm || hullForm->typeID != kFormType_TESObjectREFR) {
			if (Due(++s_stale)) Log("travelling shots: %u queued hull impacts no longer current, left native", s_stale);
			return;
		}
		auto* hull = (TESObjectREFR*)hullForm;
		TESObjectREFR* shooter = projectile->sourceRef;
		const bool own = shooter && ActorVehicle(shooter->refID) == hull->refID;
		Probe probe;
		if (!own) RunProbe(projectile, hull, entry.position, probe);
		switch (Decide(true, true, own, probe.budgetExceeded, probe.solid, probe.bone)) {
			case Route::Occupant: {
				ThisCall<void>(kFreeImpact, entry.record, 1);
				ThisCall<void>(kPopImpact, (UInt8*)projectile + kImpactList);
				*(UInt32*)((UInt8*)projectile + kMissileHitMode) = entry.hitMode;
				if (Redirect(projectile, hull, probe)) return;
				auto addImpact = *(AddImpactFn*)(*(UInt8**)projectile + kVtblAddImpact);
				const bool restored = addImpact(projectile, hull, &entry.position, &entry.normal, entry.collidable, entry.key,
					entry.material);
				if (Due(++s_restored))
					Log("travelling shots: %08X refused by %08X, hull %08X impact restored %u", projectile->refID,
						probe.occupantID, hull->refID, restored ? 1u : 0u);
				return;
			}
			case Route::Pass:
				if (s_ownLogs < kOwnLogs) {
					s_ownLogs++;
					Log("travelling shots: %08X fired from inside %08X met its own hull", shooter->refID, hull->refID);
				}
				return;
			case Route::Hull:
				if (probe.budgetExceeded && Due(++s_budget))
					Log("travelling shots: pick budget spent %u times, %08X took the round", s_budget, hull->refID);
				return;
			case Route::Native:
				return;
		}
	}

	//the ai threads have joined, the impacts are not processed yet
	static void __fastcall ImpactPassHook(void* manager, void*, float seconds)
	{
		static Pending batch[kPendingCapacity];
		UInt32 count = 0, overflow = 0;
		EnterCriticalSection(&s_lock);
		count = s_pendingCount;
		overflow = s_overflow;
		memcpy(batch, s_pending, count * sizeof(Pending));
		s_pendingCount = s_overflow = 0;
		LeaveCriticalSection(&s_lock);
		const UInt32 frame = s_frame.load(std::memory_order_acquire);
		s_settling = true;
		for (UInt32 i = 0; i < count; i++)
			if (batch[i].frame == frame) Settle(batch[i]);
		s_settling = false;
		s_frame.store(frame + 1, std::memory_order_release);
		if (overflow) Log("travelling shots: %u hull impacts dropped, the queue was full", overflow);
		s_impactPass(manager, seconds);
	}

	void InitHooks(UInt32)
	{
		static bool attempted = false;
		if (attempted) return;
		attempted = true;
		if (!HullShots::Installed()) {
			Log("travelling shots: unavailable, hull shots not installed");
			return;
		}
		InitializeCriticalSection(&s_lock);
		static CallDetour impactPass;
		if (!impactPass.ReplaceCall(kImpactPassSite, (UInt32)ImpactPassHook)) {
			Log("travelling shots: unavailable, impact pass site %08X is not a call", kImpactPassSite);
			return;
		}
		s_impactPass = (ImpactPassFn)impactPass.GetOverwrittenAddr();
		s_lockReady = true;
		Log("travelling shots: installed, impact pass %08X -> %08X", (UInt32)s_impactPass,
			(UInt32)ImpactPassHook);
	}
}
