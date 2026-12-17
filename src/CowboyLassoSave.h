#pragma once

#include <cstdint>

#include "drivables/CowboyLassoPolicy.h"
#include "drivables/Log.h"
#include "CowboyLassoIdentity.h"

namespace Drivables::CowboyLasso {
	using namespace CowboyLassoPolicy;

	enum class HogtieMode : UInt8 {
		Ground = 0,
		Carried = 1,
		OnHorse = 2,
		InBoot = 3,
		InDumpster = 4,
	};

	struct Captive {
		UInt32 refID = 0;
		UInt32 baseID = 0;
		HogtieMode mode = HogtieMode::Ground;
		UInt32 horseRefID = 0;
		UInt32 bootRefID = 0;
		float holdTimer = 0;
		float floorCheckTimer = 0;
		float floorZ = 0;
		bool haveFloorZ = false;
		NiVector3 lastPos = {};
		float yaw = 0;
		UInt32 tiedAtTick = 0;
		UInt32 lastCellMoveTick = 0;
		float struggleTime = 0;
		float struggleLimit = 0;
		bool warnedBreakFree = false;
		bool isCorpse = false;
		bool escapeWhileStowed = false;
		bool checkedAge = false;
		bool pendingIdentity = false;
		bool legacyBoot = false;
		bool stored = false;
		bool addedPersistence = false;
		bool lostHost = false;
		bool haveExit = false;
		NiVector3 exitPos = {};
		UInt8 priorLife = kLifeAlive;
		std::uintptr_t instance = 0;
		UInt32 spawnBase = 0;

		void Remember(Actor* actor)
		{
			pendingIdentity = false;
			baseID = CaptiveIdentity::Base(actor);
			if (CaptiveIdentity::Created(refID)) {
				instance = (std::uintptr_t)actor;
				spawnBase = actor->baseForm->refID;
			}
		}
	};

	struct SavedHogtieRecord {
		UInt32 refID;
		UInt32 baseID;
		UInt32 horseRefID;
		UInt32 bootRefID;
		float yaw;
		float floorZ;
		float struggleTime;
		UInt8 mode;
		UInt8 pad[3];
	};

	static_assert(sizeof(SavedHogtieRecord) == 32);

	struct SavedHogtieV2 {
		SavedHogtieRecord record;
		float x, y, z;
		UInt8 haveExit, stored, persistence, lost;
	};

	static_assert(sizeof(SavedHogtieV2) == 48);

	struct OwedRelease {
		enum : UInt32 { Horse = 1, Enable = 2, Unpin = 4, Rejected = 8, KeepLife = 16 };
		UInt32 id, base, flags;
	};

	static_assert(sizeof(OwedRelease) == 12);

	struct Releases {
		static constexpr UInt32 kLimit = 32;
		OwedRelease entries[kLimit] = {};
		UInt32 count = 0;

		void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
		{
			if (!ser || (version != 1 && version != 2) || length < sizeof(UInt32)) return;
			UInt32 records = ser->ReadRecord32();
			if (records > kLimit || length != sizeof(UInt32) + records * sizeof(OwedRelease)) return;
			for (UInt32 i = 0; i < records; ++i) {
				OwedRelease entry = {};
				if (ser->ReadRecordData(&entry, sizeof(entry)) != sizeof(entry)) return;
				UInt32 id = 0, base = 0;
				if (version == 1 && entry.flags > OwedRelease::Horse) continue;
				if ((entry.flags & OwedRelease::Rejected) && !entry.base) {
					if (CaptiveIdentity::ResolveReference(ser, entry.id, id)) Add(id, 0, entry.flags);
				} else if (CaptiveIdentity::Resolve(ser, entry.id, entry.base, id, base)) {
					Add(id, base, entry.flags);
				}
			}
		}

		void Remove(UInt32 slot)
		{
			for (UInt32 i = slot + 1; i < count; ++i) entries[i - 1] = entries[i];
			--count;
		}

		bool Add(UInt32 id, UInt32 base, UInt32 flags)
		{
			using R = OwedRelease;
			if (flags & R::Horse) {
				if (flags & ~(R::Horse | R::Rejected)) return false;
			} else if (flags & ~(R::Enable | R::Unpin | R::KeepLife | R::Rejected)) return false;
			if (!id || (CaptiveIdentity::Created(id) && !base && !(flags & R::Rejected))) return false;
			for (UInt32 i = 0; i < count; ++i) {
				if (entries[i].id != id) continue;
				if ((entries[i].flags ^ flags) & R::Horse) return false;
				if (entries[i].base && base && entries[i].base != base) return false;
				if (base) entries[i].base = base;
				entries[i].flags |= flags;
				return true;
			}
			if (count == kLimit) {
				Log("lasso: release queue full, retiring %08X", entries[0].id);
				Remove(0);
			}
			entries[count++] = {id, base, flags};
			return true;
		}

		void Reject(UInt32 id, UInt8 prior, bool stored, bool pin)
		{
			UInt32 flags = OwedRelease::Rejected;
			if (prior == kLifeAlive || stored) flags |= OwedRelease::Enable;
			else if (!pin) return;
			if (prior != kLifeAlive) flags |= OwedRelease::KeepLife;
			if (pin) flags |= OwedRelease::Unpin;
			Add(id, 0, flags);
		}
	};

	inline bool Progress(const Captive& e, float ordinary)
	{
		if (e.isCorpse || e.mode == HogtieMode::Carried) return false;
		return e.escapeWhileStowed || (e.mode == HogtieMode::Ground && ordinary > 0);
	}

	inline SavedHogtieRecord Encode(const Captive& e)
	{
		SavedHogtieRecord r = {};
		r.refID = e.refID;
		r.baseID = e.baseID;
		r.horseRefID = e.horseRefID;
		r.bootRefID = e.bootRefID;
		r.yaw = std::isfinite(e.yaw) ? e.yaw : 0.0f;
		r.floorZ = std::isfinite(e.floorZ) ? e.floorZ : 0.0f;
		r.struggleTime = std::isfinite(e.struggleTime) ? e.struggleTime : 0.0f;
		r.mode = (UInt8)e.mode;
		r.pad[0] = e.isCorpse ? 1u : 0u;
		r.pad[1] = e.priorLife;
		r.pad[2] = e.escapeWhileStowed ? 1u : 0u;
		return r;
	}

	inline Captive Decode(NVSESerializationInterface* ser, const SavedHogtieRecord& r)
	{
		Captive e;
		if (!CaptiveIdentity::Resolve(ser, r.refID, r.baseID, e.refID, e.baseID)) return {};
		if (r.mode == (UInt8)HogtieMode::Carried) e.mode = HogtieMode::Carried;
		else if (r.mode == (UInt8)HogtieMode::OnHorse && r.horseRefID
			&& ser->ResolveRefID(r.horseRefID, &e.horseRefID) && e.horseRefID)
			e.mode = HogtieMode::OnHorse;
		else if ((r.mode == (UInt8)HogtieMode::InBoot || r.mode == (UInt8)HogtieMode::InDumpster)
			&& r.bootRefID && ser->ResolveRefID(r.bootRefID, &e.bootRefID) && e.bootRefID) {
			e.mode = (HogtieMode)r.mode;
			if (e.mode == HogtieMode::InBoot) {
				if (UInt32 migrated = OneBody::MigratedHullFor(e.bootRefID)) e.bootRefID = migrated;
			}
		}
		e.isCorpse = e.mode == HogtieMode::InDumpster && r.pad[0] != 0;
		e.priorLife = CapturedLifeState(r.pad[1]);
		e.escapeWhileStowed = r.pad[2] == 1;
		e.yaw = std::isfinite(r.yaw) ? r.yaw : 0.0f;
		e.floorZ = std::isfinite(r.floorZ) ? r.floorZ : 0.0f;
		e.haveFloorZ = e.mode == HogtieMode::Ground && r.mode == (UInt8)HogtieMode::Ground;
		e.struggleTime = std::isfinite(r.struggleTime) && r.struggleTime > 0.0f ? r.struggleTime : 0.0f;
		return e;
	}

	inline SavedHogtieV2 Pack(const Captive& e)
	{
		return {Encode(e), e.exitPos.x, e.exitPos.y, e.exitPos.z,
			(UInt8)e.haveExit, (UInt8)e.stored, (UInt8)e.addedPersistence, (UInt8)e.lostHost};
	}

	inline Captive Unpack(NVSESerializationInterface* ser, const SavedHogtieV2& saved)
	{
		Captive e = Decode(ser, saved.record);
		e.pendingIdentity = e.refID != 0;
		if (saved.haveExit == 1 && std::isfinite(saved.x) && std::isfinite(saved.y) && std::isfinite(saved.z)) {
			e.haveExit = true;
			e.exitPos = {saved.x, saved.y, saved.z};
		}
		if (saved.record.mode == (UInt8)HogtieMode::InBoot) {
			e.stored = saved.stored == 1;
			e.addedPersistence = saved.persistence == 1;
			e.lostHost = saved.lost == 1 || !e.bootRefID;
		}
		return e;
	}

	struct SavedCatch {
		UInt32 id, base;
		float length, calm;
		TargetKind kind;
		UInt8 restrained, pad[2];

		bool Horse() const { return kind == TargetKind::WildHorse || kind == TargetKind::OwnedHorse; }
	};

	static_assert(sizeof(SavedCatch) == 20);
}
