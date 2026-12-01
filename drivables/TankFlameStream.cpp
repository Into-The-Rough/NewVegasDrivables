#ifndef TANK_FLAME_STREAM_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "Log.h"
#include "SceneApi.h"
#endif
#include "TankFlameStream.h"
#include <atomic>
#include <mutex>

namespace Drivables::TankFlameStream
{
	constexpr UInt32 kCapacity = 16;
	enum Operation : UInt32 { Idle, Launch, Impact, Updating };
	struct Stream
	{
		UInt32 refID = 0, identity = 0, hullID = 0, hullIdentity = 0;
		UInt32 attackerID = 0, attackerIdentity = 0, baseID = 0, weaponID = 0;
		UInt32 generation = 0, serial = 0;
	};
	struct LaunchState
	{
		UInt32 hullID = 0, hullIdentity = 0, attackerID = 0, attackerIdentity = 0;
		UInt32 generation = 0;
	};
	struct NodeRequest
	{
		Stream stream;
		bool consumed = false;
	};
	using UpdateFn = void(__thiscall*)(Projectile*, float);
	using Process3DFn = void(__thiscall*)(Projectile*);
	using ImpactFn = bool(__thiscall*)(Projectile*);
	using MuzzleFn = NiNode*(__thiscall*)(TESObjectREFR*);
	static UpdateFn s_update;
	static Process3DFn s_process3D;
	static ImpactFn s_impact;
	static MuzzleFn s_muzzle;
	static Stream s_streams[kCapacity];
	static std::mutex s_mutex;
	static std::atomic<UInt32> s_generation{ 1 }, s_operation{ Idle };
	static std::atomic<bool> s_ready{ false };
	static UInt32 s_serial;
	static NiFixedString s_nozzleName;
	static thread_local bool s_mainThread;
	static thread_local LaunchState s_launch;
	static thread_local NodeRequest* s_request;
	static thread_local const Stream* s_updating;

	static bool Matches(const Stream& entry, Projectile* p)
	{
		return p && entry.refID == p->refID && entry.identity == (UInt32)p
			&& p->typeID == kFormType_FlameProjectile && !p->IsDeleted()
			&& p->baseForm && p->baseForm->refID == entry.baseID
			&& p->sourceWeap && p->sourceWeap->refID == entry.weaponID;
	}

	static Stream Snapshot(Projectile* p)
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		UInt32 operation = s_operation.load();
		for (const Stream& entry : s_streams)
			if (entry.serial && p && entry.refID == p->refID && entry.identity == (UInt32)p
				&& p->typeID == kFormType_FlameProjectile
				&& (operation == Impact || operation == Updating || Matches(entry, p))) return entry;
		return {};
	}

	static bool Retained(const Stream& snapshot)
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		if (snapshot.generation != s_generation.load()) return false;
		for (const Stream& entry : s_streams)
			if (entry.serial == snapshot.serial && entry.generation == snapshot.generation) return true;
		return false;
	}

	static TESObjectREFR* ResolveHull(UInt32 id, UInt32 identity)
	{
		TESForm* form = LookupForm(id);
		return form && (UInt32)form == identity && form->typeID == kFormType_TESObjectREFR
			&& !((TESObjectREFR*)form)->IsDeleted() ? (TESObjectREFR*)form : nullptr;
	}

	static NiNode* Nozzle(TESObjectREFR* hull)
	{
		NiNode* root = hull ? hull->GetNiNode_v() : nullptr;
		//native getobjectbyname takes an interned-string pointer at virtual +0x9c
		NiAVObject* object = root ? root->GetObjectByName(&s_nozzleName) : nullptr;
		return object ? object->GetNiNode() : nullptr;
	}

	static NiNode* __fastcall MuzzleHook(TESObjectREFR* hull, void*)
	{
		NodeRequest* request = s_request;
		if (request && !request->consumed && request->stream.hullIdentity == (UInt32)hull
			&& request->stream.hullID == hull->refID && Retained(request->stream)) {
			request->consumed = true;
			return Nozzle(hull);
		}
		if (s_launch.hullID == hull->refID && s_launch.hullIdentity == (UInt32)hull
			&& s_launch.generation == s_generation.load()) return Nozzle(hull);
		return s_muzzle(hull);
	}

	struct RequestScope
	{
		NodeRequest* previous;
		explicit RequestScope(NodeRequest* request) : previous(s_request) { s_request = request; }
		~RequestScope() { s_request = previous; }
	};
	struct OperationScope
	{
		bool owns = true;
		UInt32 previous = Idle;
		~OperationScope() { if (owns) s_operation.store(previous); }
	};
	struct UpdateScope
	{
		const Stream* previous;
		explicit UpdateScope(const Stream* stream) : previous(s_updating) { s_updating = stream; }
		~UpdateScope() { s_updating = previous; }
	};

	static void __fastcall UpdateHook(Projectile* p, void*, float dt)
	{
		NodeRequest request{ Snapshot(p) };
		RequestScope scope(request.stream.serial ? &request : nullptr);
		UpdateScope updating(request.stream.serial ? &request.stream : nullptr);
		OperationScope operation{ false };
		if (request.stream.serial) {
			UInt32 expected = Idle;
			if (!s_operation.compare_exchange_strong(expected, Updating)) return;
			operation.owns = true;
			if ((UInt32)p->sourceRef == request.stream.hullIdentity
				&& !ResolveHull(request.stream.hullID, request.stream.hullIdentity)) p->sourceRef = nullptr;
		}
		//native update follows the source muzzle, performs ray picks and owns particle expiry
		s_update(p, dt);
	}

	static void __fastcall Process3DHook(Projectile* p, void*)
	{
		NodeRequest request{ Snapshot(p) };
		RequestScope scope(request.stream.serial ? &request : nullptr);
		OperationScope operation{ false };
		if (request.stream.serial) {
			UInt32 expected = Idle;
			if (s_operation.compare_exchange_strong(expected, Updating)) operation.owns = true;
			else if (expected != Launch || s_launch.hullID != request.stream.hullID
				|| s_launch.hullIdentity != request.stream.hullIdentity) return;
			if (!ResolveHull(request.stream.hullID, request.stream.hullIdentity)) return;
		}
		//0x9b3320 stores initial world rotation relative to the source muzzle at projectile+0x94
		s_process3D(p);
	}

	static bool __fastcall ImpactHook(Projectile* p, void*)
	{
		Stream stream = Snapshot(p);
		if (!stream.serial) return s_impact(p);
		UInt32 expected = Idle;
		//refresh clears the live impact list; defer nested impacts and deny firing for this whole window
		OperationScope scope;
		if (!s_operation.compare_exchange_strong(expected, Impact)) {
			scope.owns = false;
			if (expected != Updating || !s_updating || s_updating->serial != stream.serial
				|| s_updating->generation != stream.generation) return false;
			if (!s_operation.compare_exchange_strong(expected, Impact)) return false;
			scope.owns = true;
			scope.previous = Updating;
		}
		if (!Retained(stream) || !Matches(stream, p) || (UInt32)p->sourceRef != stream.hullIdentity) return s_impact(p);
		TESForm* form = LookupForm(stream.attackerID);
		Actor* attacker = form && (UInt32)form == stream.attackerIdentity && form->IsActor()
			&& !((Actor*)form)->IsDeleted() ? (Actor*)form : nullptr;
		if (!attacker) return s_impact(p);
		p->sourceRef = attacker;
		bool result = s_impact(p);
		if (!Retained(stream)) return result;
		//hit callbacks can replace refs or unload the world; never dereference the pre-call projectile
		form = LookupForm(stream.refID);
		Projectile* current = form && form->typeID == kFormType_FlameProjectile
			&& (UInt32)form == stream.identity ? (Projectile*)form : nullptr;
		if (Matches(stream, current) && (UInt32)current->sourceRef == stream.attackerIdentity)
			current->sourceRef = ResolveHull(stream.hullID, stream.hullIdentity);
		//flame refreshes this same projectile after every hit; ownership lasts until expiry or reset
		return result;
	}

	bool Ready() { return s_ready.load(); }

	bool CanFire()
	{
		return s_mainThread && Ready() && !s_launch.hullID && s_operation.load() == Idle;
	}

	bool BeginLaunch(TESObjectREFR* hull, UInt32 attackerID)
	{
		if (!CanFire() || !hull || hull->typeID != kFormType_TESObjectREFR || hull->IsDeleted()) return false;
		UInt32 expected = Idle;
		if (!s_operation.compare_exchange_strong(expected, Launch)) return false;
		const UInt32 hullID = hull->refID, hullIdentity = (UInt32)hull, generation = s_generation.load();
		TESForm* attacker = LookupForm(attackerID);
		if (!attacker || !attacker->IsActor() || ((Actor*)attacker)->IsDeleted() || !Nozzle(hull)) {
			s_operation.store(Idle);
			return false;
		}
		if (generation != s_generation.load() || !ResolveHull(hullID, hullIdentity)) {
			s_operation.store(Idle);
			return false;
		}
		bool available = false;
		{
			std::lock_guard<std::mutex> lock(s_mutex);
			for (Stream& entry : s_streams) {
				if (entry.serial) {
					TESForm* form = LookupForm(entry.refID);
					Projectile* p = form && form->typeID == kFormType_FlameProjectile
						? (Projectile*)form : nullptr;
					if (!Matches(entry, p) || (UInt32)p->sourceRef != entry.hullIdentity) entry = {};
				}
				if (!entry.serial) available = true;
			}
		}
		if (!available) {
			s_operation.store(Idle);
			return false;
		}
		s_launch = { hullID, hullIdentity, attackerID, (UInt32)attacker, generation };
		return true;
	}

	void EndLaunch()
	{
		if (!s_launch.hullID) return;
		s_launch = {};
		s_operation.store(Idle);
	}

	bool Own(Projectile* p, UInt32 hullID, UInt32 attackerID)
	{
		if (!s_mainThread || !p || p->typeID != kFormType_FlameProjectile || !s_launch.hullID
			|| s_launch.hullID != hullID || s_launch.attackerID != attackerID
			|| s_launch.generation != s_generation.load() || (UInt32)p->sourceRef != s_launch.hullIdentity
			|| !p->baseForm || !p->sourceWeap) return false;
		std::lock_guard<std::mutex> lock(s_mutex);
		Stream* slot = nullptr;
		for (Stream& entry : s_streams) {
			if (entry.serial && Matches(entry, p)) { slot = &entry; break; }
			if (!entry.serial && !slot) slot = &entry;
		}
		if (!slot) return false;
		if (!slot->serial) {
			if (!++s_serial) ++s_serial;
			*slot = { p->refID, (UInt32)p, hullID, s_launch.hullIdentity, attackerID,
				s_launch.attackerIdentity, p->baseForm->refID, p->sourceWeap->refID,
				s_launch.generation, s_serial };
		}
		else {
			slot->attackerID = attackerID;
			slot->attackerIdentity = s_launch.attackerIdentity;
		}
		return true;
	}

	bool IsSource(UInt32 hullID, Projectile* p)
	{
		if (hullID && p && p->typeID == kFormType_FlameProjectile && s_launch.hullID == hullID
			&& s_launch.generation == s_generation.load() && (UInt32)p->sourceRef == s_launch.hullIdentity
			&& ResolveHull(hullID, s_launch.hullIdentity)) return true;
		Stream stream = Snapshot(p);
		return hullID && stream.serial && stream.hullID == hullID && ResolveHull(hullID, stream.hullIdentity);
	}

	void Reset()
	{
		std::lock_guard<std::mutex> lock(s_mutex);
		++s_generation;
		for (Stream& entry : s_streams) entry = {};
	}

	void InitHooks()
	{
		s_mainThread = true;
		if (Ready()) return;
		constexpr UInt32 kProcess3DSlot = 0x108F600, kUpdateSlot = 0x108F604;
		constexpr UInt32 kImpactSlot = 0x108F608, kMuzzleSlot = 0x102F768;
		s_process3D = (Process3DFn)*(UInt32*)kProcess3DSlot;
		s_update = (UpdateFn)*(UInt32*)kUpdateSlot;
		s_impact = (ImpactFn)*(UInt32*)kImpactSlot;
		s_muzzle = (MuzzleFn)*(UInt32*)kMuzzleSlot;
		if (!s_process3D || !s_update || !s_impact || !s_muzzle) {
			Log("tank flame hooks unavailable: null vtable target");
			return;
		}
		s_nozzleName = NiFixedString::Intern("ProjectileNode");
		SafeWrite32(kMuzzleSlot, (UInt32)MuzzleHook);
		SafeWrite32(kProcess3DSlot, (UInt32)Process3DHook);
		SafeWrite32(kUpdateSlot, (UInt32)UpdateHook);
		SafeWrite32(kImpactSlot, (UInt32)ImpactHook);
		s_ready.store(true);
		Log("tank flame hooks installed: 3d %08X update %08X impacts %08X muzzle %08X slots %u",
			(UInt32)s_process3D, (UInt32)s_update, (UInt32)s_impact, (UInt32)s_muzzle, kCapacity);
	}
}
