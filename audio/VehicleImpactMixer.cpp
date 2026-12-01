#include "VehicleImpactMixer.h"

#include <cmath>

namespace VehicleImpact
{
	namespace
	{
		const char* kSuppressNames[] = {
			"below-floor", "same-target-cooldown", "global-cooldown", "duplicate-ray",
			"break-suppressed-hit", "landing-suppressed", "actor-budget", "voice-budget",
			"missing-bank", "table-full"
		};

		float DbToLinear(float db)
		{
			return powf(10.0f, db * 0.05f);
		}
	}

	const char* SuppressName(int reason)
	{
		if (reason < 0 || reason >= (int)(sizeof(kSuppressNames) / sizeof(kSuppressNames[0])))
			return "unknown";
		return kSuppressNames[reason];
	}

	unsigned OwnerlessKey(int material, float x, float y, float z, float grid)
	{
		if (grid < 1.0f) grid = 1.0f;
		int qx = (int)floorf(x / grid);
		int qy = (int)floorf(y / grid);
		int qz = (int)floorf(z / grid);
		unsigned hash = (unsigned)(material + 1) * 2654435761u;
		hash ^= (unsigned)qx * 73856093u;
		hash ^= (unsigned)qy * 19349663u;
		hash ^= (unsigned)qz * 83492791u;
		return hash ? hash : 1u;
	}

	int Classify(const Contact& contact, const ImpactProfile& profile)
	{
		if (contact.isActor) return kClass_Organic;
		int cls = profile.OverrideClass(contact.editorID);
		if (cls != kClass_None) return cls;
		if (contact.destructibleClass >= 0 && contact.destructibleClass < kClass_BankCount)
			return contact.destructibleClass;
		if (contact.rawMaterial >= 0) {
			if (contact.rawMaterial >= kMaxRawMaterial) return kClass_GenericRigid;
			int mapped = profile.materialClass[contact.rawMaterial];
			return mapped != kClass_None ? mapped : kClass_EngineMaterial;
		}
		return kClass_GenericRigid;
	}

	ImpactKind SeverityKind(const Contact& contact, const ImpactProfile& profile)
	{
		if (contact.broke) return kImpact_Break;
		if (contact.isActor) return kImpact_Actor;
		if (contact.isLanding) return kImpact_Landing;
		return contact.inwardSpeed >= profile.hitSpeed ? kImpact_Hit : kImpact_Tap;
	}

	float SeverityGain(float speed, const ImpactProfile& profile)
	{
		float ratio = profile.fullGainSpeed > 0 ? speed / profile.fullGainSpeed : 1.0f;
		if (ratio < kMinSeverityGain) ratio = kMinSeverityGain;
		if (ratio > 1.0f) ratio = 1.0f;
		return ratio;
	}

	void Dispatcher::SetProfile(const ImpactProfile* profile)
	{
		m_profile = profile;
		Clear();
	}

	void Dispatcher::Clear()
	{
		m_pendingCount = 0;
		m_suppressedCount = 0;
		m_globalRemaining = 0;
		for (Cooldown& entry : m_cooldowns) {
			entry.key = 0;
			entry.remaining = 0;
		}
	}

	void Dispatcher::BeginFrame(float dt)
	{
		if (dt < 0) dt = 0;
		for (Cooldown& entry : m_cooldowns) {
			entry.remaining -= dt;
			if (entry.remaining <= 0) {
				entry.remaining = 0;
				entry.key = 0;
			}
		}
		m_globalRemaining -= dt;
		if (m_globalRemaining < 0) m_globalRemaining = 0;
		m_pendingCount = 0;
		m_suppressedCount = 0;
	}

	bool Dispatcher::CooldownActive(unsigned key) const
	{
		for (const Cooldown& entry : m_cooldowns)
			if (entry.key == key && entry.remaining > 0) return true;
		return false;
	}

	void Dispatcher::StartCooldown(unsigned key)
	{
		if (!m_profile || m_profile->sameTargetCooldown <= 0) return;
		Cooldown* slot = &m_cooldowns[0];
		for (Cooldown& entry : m_cooldowns) {
			if (entry.key == key) { slot = &entry; break; }
			if (entry.remaining < slot->remaining) slot = &entry;
		}
		slot->key = key;
		slot->remaining = m_profile->sameTargetCooldown;
	}

	void Dispatcher::AddSuppressed(SuppressReason reason, ImpactKind kind, int cls, unsigned key)
	{
		if (m_suppressedCount >= kMaxSuppressed) return;
		Suppressed& entry = m_suppressed[m_suppressedCount++];
		entry.reason = reason;
		entry.kind = kind;
		entry.cls = cls;
		entry.key = key;
	}

	int Dispatcher::Rank(const Pending& event)
	{
		switch (event.kind) {
		case kImpact_Break: return 0;
		case kImpact_Actor: return 1;
		case kImpact_Landing: return 2;
		case kImpact_Hit: return 3;
		default: return 4;
		}
	}

	void Dispatcher::Submit(const Contact& contact)
	{
		if (!m_profile) return;
		const ImpactProfile& profile = *m_profile;
		int cls = Classify(contact, profile);
		bool materialTier = !contact.isActor && contact.rawMaterial >= 0
			&& profile.OverrideClass(contact.editorID) == kClass_None
			&& contact.destructibleClass == kClass_None;
		ImpactKind kind = SeverityKind(contact, profile);
		unsigned key = contact.refID ? contact.refID
			: OwnerlessKey(contact.rawMaterial, contact.x, contact.y, contact.z, profile.ownerlessGridUnits);

		if (kind == kImpact_Tap && contact.inwardSpeed < profile.tapMinimumSpeed) {
			AddSuppressed(kSuppress_BelowFloor, kind, cls, key);
			return;
		}
		//a break is a one-time terminal event and a landing is a suppressor that must always
		//rank, the target cooldown gates neither
		if (kind != kImpact_Break && kind != kImpact_Landing && CooldownActive(key)) {
			AddSuppressed(kSuppress_SameTargetCooldown, kind, cls, key);
			return;
		}

		for (int i = 0; i < m_pendingCount; i++) {
			Pending& existing = m_pending[i];
			if (existing.key != key) continue;
			if (existing.kind == kImpact_Break && kind != kImpact_Break) {
				AddSuppressed(kSuppress_BreakSuppressedHit, kind, cls, key);
				return;
			}
			bool replace = kind == kImpact_Break && existing.kind != kImpact_Break;
			if (!replace) replace = contact.energyKJ > existing.energyKJ;
			SuppressReason reason = kind == kImpact_Break || existing.kind == kImpact_Break
				? kSuppress_BreakSuppressedHit : kSuppress_DuplicateRay;
			if (!replace) {
				AddSuppressed(reason, kind, cls, key);
				return;
			}
			AddSuppressed(reason, existing.kind, existing.cls, existing.key);
			existing.cls = cls;
			existing.kind = kind;
			existing.rawMaterial = contact.rawMaterial;
			existing.materialTier = materialTier;
			existing.speed = contact.inwardSpeed;
			existing.energyKJ = contact.energyKJ;
			existing.distance = contact.distance;
			existing.x = contact.x;
			existing.y = contact.y;
			existing.z = contact.z;
			return;
		}

		int slot = m_pendingCount;
		if (slot >= kMaxPending) {
			int weakest = 0;
			for (int i = 1; i < kMaxPending; i++)
				if (m_pending[i].energyKJ < m_pending[weakest].energyKJ) weakest = i;
			if (contact.energyKJ <= m_pending[weakest].energyKJ) {
				AddSuppressed(kSuppress_TableFull, kind, cls, key);
				return;
			}
			AddSuppressed(kSuppress_TableFull, m_pending[weakest].kind, m_pending[weakest].cls,
				m_pending[weakest].key);
			slot = weakest;
		}
		else
			m_pendingCount++;
		Pending& event = m_pending[slot];
		event.key = key;
		event.cls = cls;
		event.kind = kind;
		event.rawMaterial = contact.rawMaterial;
		event.materialTier = materialTier;
		event.speed = contact.inwardSpeed;
		event.energyKJ = contact.energyKJ;
		event.distance = contact.distance;
		event.x = contact.x;
		event.y = contact.y;
		event.z = contact.z;
	}

	void Dispatcher::EndFrame(Frame& frame)
	{
		frame.requestCount = 0;
		frame.vehicleKnock = false;
		frame.vehicleKnockGain = 0;
		frame.vehicleCrash = false;
		frame.vehicleCrashGain = 0;
		frame.chassis = false;
		frame.chassisGain = 0;
		frame.suppressedCount = 0;
		if (!m_profile) {
			m_pendingCount = 0;
			m_suppressedCount = 0;
			return;
		}
		const ImpactProfile& profile = *m_profile;

		bool landing = false;
		for (int i = 0; i < m_pendingCount; i++)
			if (m_pending[i].kind == kImpact_Landing) landing = true;

		int liveCount = 0;
		Pending live[kMaxPending];
		for (int i = 0; i < m_pendingCount; i++) {
			Pending& event = m_pending[i];
			bool rigid = event.kind == kImpact_Tap || event.kind == kImpact_Hit;
			if (landing && rigid) {
				AddSuppressed(kSuppress_LandingSuppressed, event.kind, event.cls, event.key);
				continue;
			}
			//the global gate only exists to stop rigid chatter, big moments always pass
			if (rigid && m_globalRemaining > 0) {
				AddSuppressed(kSuppress_GlobalCooldown, event.kind, event.cls, event.key);
				continue;
			}
			live[liveCount++] = event;
		}

		for (int i = 1; i < liveCount; i++) {
			Pending event = live[i];
			int j = i;
			while (j > 0) {
				Pending& prev = live[j - 1];
				int rankPrev = Rank(prev), rankNext = Rank(event);
				bool after = rankPrev < rankNext
					|| (rankPrev == rankNext && prev.energyKJ > event.energyKJ)
					|| (rankPrev == rankNext && prev.energyKJ == event.energyKJ
						&& prev.distance <= event.distance);
				if (after) break;
				live[j] = prev;
				j--;
			}
			live[j] = event;
		}

		bool actorEmitted = false;
		bool emitted = false;
		for (int i = 0; i < liveCount; i++) {
			Pending& event = live[i];
			if (event.kind == kImpact_Actor) {
				//one flesh sound per contact group
				if (actorEmitted) {
					AddSuppressed(kSuppress_ActorBudget, event.kind, event.cls, event.key);
					continue;
				}
			}
			if (frame.requestCount >= profile.maxVoices || frame.requestCount >= kMaxRequests) {
				AddSuppressed(kSuppress_VoiceBudget, event.kind, event.cls, event.key);
				continue;
			}
			float severityGain = SeverityGain(event.speed, profile);
			if (event.kind == kImpact_Tap && severityGain > frame.vehicleKnockGain) {
				frame.vehicleKnock = true;
				frame.vehicleKnockGain = severityGain;
			}
			if (event.kind == kImpact_Hit && event.energyKJ >= profile.chassisEnergyKJ
				&& severityGain > frame.vehicleCrashGain) {
				frame.vehicleCrash = true;
				frame.vehicleCrashGain = severityGain;
			}

			int cls = event.cls;
			ImpactKind kind = event.kind;
			bool engineTier = cls == kClass_EngineMaterial;
			const char* folder = nullptr;
			float bankGain = 1.0f;
			if (kind != kImpact_Landing && event.materialTier) {
				folder = profile.MaterialFolder(event.rawMaterial, kind);
				if (folder) {
					bankGain = DbToLinear(profile.MaterialGainDb(event.rawMaterial));
					engineTier = false;
				}
			}
			if (!folder && engineTier) {
				//the engine table has no break concept, present the break at full hit severity
				if (kind == kImpact_Break) kind = kImpact_Hit;
			}
			else if (!folder && kind != kImpact_Landing) {
				folder = Banks(cls).Folder(cls, kind);
				float gainDb = Banks(cls).banks[cls < kClass_BankCount ? cls : kClass_GenericRigid].gainDb;
				if (!folder && cls != kClass_GenericRigid) {
					folder = Banks(kClass_GenericRigid).Folder(kClass_GenericRigid, kind);
					gainDb = Banks(kClass_GenericRigid).banks[kClass_GenericRigid].gainDb;
				}
				if (!folder) {
					AddSuppressed(kSuppress_MissingBank, kind, cls, event.key);
					StartCooldown(event.key);
					continue;
				}
				bankGain = DbToLinear(gainDb);
			}

			VoiceRequest& request = frame.requests[frame.requestCount++];
			request.cls = cls;
			request.kind = kind;
			request.rawMaterial = event.rawMaterial;
			request.engineTier = engineTier;
			request.folder = folder;
			request.gain = bankGain * SeverityGain(event.speed, profile);
			request.speed = event.speed;
			request.energyKJ = event.energyKJ;
			request.key = event.key;
			request.x = event.x;
			request.y = event.y;
			request.z = event.z;
			if (event.kind == kImpact_Actor) actorEmitted = true;
			emitted = true;
			if (event.kind != kImpact_Landing) StartCooldown(event.key);

			//a generic target already is the chassis-family bank, layering it on itself doubles up
			bool rigidTarget = kind != kImpact_Actor && kind != kImpact_Landing
				&& (engineTier || cls != kClass_GenericRigid);
			if (rigidTarget && !frame.chassis && event.energyKJ >= profile.chassisEnergyKJ) {
				frame.chassis = true;
				frame.chassisGain = SeverityGain(event.speed, profile);
			}
		}

		if ((emitted || frame.vehicleKnock || frame.vehicleCrash) && profile.globalCooldown > 0)
			m_globalRemaining = profile.globalCooldown;

		frame.suppressedCount = m_suppressedCount < kMaxSuppressed ? m_suppressedCount : kMaxSuppressed;
		for (int i = 0; i < frame.suppressedCount; i++)
			frame.suppressed[i] = m_suppressed[i];
		m_suppressedCount = 0;
		m_pendingCount = 0;
	}
}
