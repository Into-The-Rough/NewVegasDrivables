#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include "HavokUnits.h"

namespace TrackedRollDiagnostic {
	constexpr uint32_t kInvalidKey = 0xFFFFFFFFu;
	constexpr unsigned kPreFrames = 30;
	constexpr unsigned kPostFrames = 15;
	constexpr unsigned kRing = 48;
	constexpr unsigned kAddedMailbox = 64;
	constexpr unsigned kFrameAdded = 12;
	constexpr unsigned kFramePersist = 12;
	constexpr unsigned kMaxEpisodes = 12;
	constexpr unsigned kCooldownFrames = 60;
	constexpr float kStageRollJumpDegS = 15.0f;
	constexpr float kAbsRollRateDegS = 35.0f;
	constexpr float kAbsRollDeg = 22.0f;
	constexpr float kMinUpDot = 0.85f;
	constexpr float kRadToDeg = 57.2957795f;

	enum Stage : unsigned {
		kUnattributed = 0,
		kHullLimit = 1,
		kDrive = 2,
		kSusp = 3,
		kTravel = 4,
		kAssist = 5,
		kCrush = 6,
		kOther = 7,
		kStageCount = 8
	};

	enum Reason : uint32_t {
		kReasonStageJump = 1,
		kReasonRollRate = 2,
		kReasonRollAngle = 4,
		kReasonTilt = 8
	};

	enum SupportFlag : uint8_t {
		kFlagAirborne = 1,
		kFlagRollover = 2,
		kFlagHkRollover = 4,
		kFlagOffWheels = 8,
		kFlagPassive = 16
	};

	inline const char* StageName(unsigned stage)
	{
		static const char* const kNames[kStageCount] = {
			"unattributed", "hull_limit", "drive", "susp",
			"travel", "assist", "crush", "other"};
		return stage < kStageCount ? kNames[stage] : "unknown";
	}

	struct BodySample {
		float rollDeg = 0, pitchDeg = 0, upDot = 1;
		float rollRate = 0, pitchRate = 0, yawRate = 0;
		float speed = 0, vz = 0;
		bool valid = false;
	};

	inline BodySample SampleBody(const float axes[3][3], const float angVel[3],
		const float linVel[3], float velToMS)
	{
		BodySample s;
		for (unsigned i = 0; i < 3; ++i) {
			if (!std::isfinite(angVel[i]) || !std::isfinite(linVel[i])) return s;
			for (unsigned j = 0; j < 3; ++j)
				if (!std::isfinite(axes[i][j])) return s;
		}
		if (!std::isfinite(velToMS) || velToMS <= 0) return s;
		float sinPitch = axes[0][2];
		if (sinPitch < -1.0f) sinPitch = -1.0f;
		if (sinPitch > 1.0f) sinPitch = 1.0f;
		s.pitchDeg = std::asin(sinPitch) * kRadToDeg;
		s.rollDeg = std::atan2(axes[1][2], axes[2][2]) * kRadToDeg;
		s.upDot = axes[2][2];
		//axes rows are body forward, left and up in world space
		s.rollRate = (angVel[0] * axes[0][0] + angVel[1] * axes[0][1] + angVel[2] * axes[0][2]) * kRadToDeg;
		s.pitchRate = (angVel[0] * axes[1][0] + angVel[1] * axes[1][1] + angVel[2] * axes[1][2]) * kRadToDeg;
		s.yawRate = (angVel[0] * axes[2][0] + angVel[1] * axes[2][1] + angVel[2] * axes[2][2]) * kRadToDeg;
		s.speed = std::hypot(linVel[0], linVel[1]) * velToMS;
		s.vz = linVel[2] * velToMS;
		s.valid = true;
		return s;
	}

	struct AddedContact {
		std::uintptr_t otherBody = 0;
		uint32_t oursKey = kInvalidKey, otherKey = kInvalidKey, tick = 0;
		float local[3] = {}, normal[3] = {}, gap = 0;
		uint8_t layer = 0, motion = 0, toi = 0, rejected = 0;
	};

	struct PersistentContact {
		std::uintptr_t otherBody = 0;
		uint32_t oursKey = kInvalidKey, otherKey = kInvalidKey;
		float local[3] = {}, normal[3] = {}, gap = 0;
		float impulse = 0, friction = 0;
		uint8_t layer = 0, motion = 0;
	};

	struct SupportState {
		uint8_t gndMask = 0, flags = 0;
		float support[4] = {};
		float suspN[4] = {};
	};

	struct FrameRecord {
		uint32_t frame = 0, tick = 0;
		float dt = 0;
		bool hasPrev = false;
		BodySample preLimit, postLimit, end;
		float stageRoll[kStageCount] = {};
		float stagePitch[kStageCount] = {};
		SupportState support;
		unsigned addedTotal = 0, addedKept = 0, addedBusy = 0, addedFull = 0;
		AddedContact added[kFrameAdded];
		unsigned persistManifolds = 0, persistTotal = 0, persistKept = 0;
		PersistentContact persist[kFramePersist];
	};

	inline bool BetterAdded(const AddedContact& a, const AddedContact& b)
	{
		if (a.rejected != b.rejected) return a.rejected < b.rejected;
		return a.gap < b.gap;
	}

	inline void KeepAdded(FrameRecord& rec, const AddedContact& c)
	{
		++rec.addedTotal;
		if (rec.addedKept < kFrameAdded) {
			rec.added[rec.addedKept++] = c;
			return;
		}
		unsigned worst = 0;
		for (unsigned i = 1; i < kFrameAdded; ++i)
			if (BetterAdded(rec.added[worst], rec.added[i])) worst = i;
		if (BetterAdded(c, rec.added[worst])) rec.added[worst] = c;
	}

	inline bool BetterPersistent(const PersistentContact& a, const PersistentContact& b)
	{
		float ia = std::fabs(a.impulse), ib = std::fabs(b.impulse);
		if (ia != ib) return ia > ib;
		return a.gap < b.gap;
	}

	inline void KeepPersistent(FrameRecord& rec, const PersistentContact& c)
	{
		++rec.persistTotal;
		if (rec.persistKept < kFramePersist) {
			rec.persist[rec.persistKept++] = c;
			return;
		}
		unsigned worst = 0;
		for (unsigned i = 1; i < kFramePersist; ++i)
			if (BetterPersistent(rec.persist[worst], rec.persist[i])) worst = i;
		if (BetterPersistent(c, rec.persist[worst])) rec.persist[worst] = c;
	}

	class ContactMailbox {
		std::atomic_flag locked = ATOMIC_FLAG_INIT;
		std::atomic<uint32_t> epoch{1}, activeEpoch{0}, busy{0}, full{0};
		std::uintptr_t boundBody = 0, boundWorld = 0;
		AddedContact pending[kAddedMailbox];
		unsigned count = 0;

	public:
		static_assert(std::atomic<uint32_t>::is_always_lock_free);

		void Reset()
		{
			epoch.fetch_add(1, std::memory_order_acq_rel);
			activeEpoch.store(0, std::memory_order_release);
		}

		bool Active() const
		{
			uint32_t published = activeEpoch.load(std::memory_order_acquire);
			return published && published == epoch.load(std::memory_order_acquire);
		}

		bool Bind(std::uintptr_t body, std::uintptr_t world)
		{
			if (!body || !world) {
				Reset();
				return false;
			}
			if (locked.test_and_set(std::memory_order_acquire)) {
				Reset();
				busy.fetch_add(1, std::memory_order_relaxed);
				return false;
			}
			if (boundBody != body || boundWorld != world) {
				epoch.fetch_add(1, std::memory_order_acq_rel);
				boundBody = body;
				boundWorld = world;
				count = 0;
			}
			uint32_t current = epoch.load(std::memory_order_acquire);
			activeEpoch.store(current, std::memory_order_release);
			locked.clear(std::memory_order_release);
			return true;
		}

		bool Push(std::uintptr_t body, std::uintptr_t world, const AddedContact& contact)
		{
			if (!Active()) return false;
			if (locked.test_and_set(std::memory_order_acquire)) {
				if (Active()) busy.fetch_add(1, std::memory_order_relaxed);
				return false;
			}
			bool stored = false;
			uint32_t current = epoch.load(std::memory_order_acquire);
			if (activeEpoch.load(std::memory_order_acquire) == current
				&& boundBody == body && boundWorld == world) {
				if (count == kAddedMailbox) full.fetch_add(1, std::memory_order_relaxed);
				else {
					pending[count++] = contact;
					stored = true;
				}
			}
			locked.clear(std::memory_order_release);
			return stored;
		}

		unsigned Drain(std::uintptr_t body, std::uintptr_t world,
			AddedContact (&out)[kAddedMailbox], unsigned& outBusy, unsigned& outFull)
		{
			outBusy = busy.exchange(0, std::memory_order_relaxed);
			outFull = full.exchange(0, std::memory_order_relaxed);
			if (locked.test_and_set(std::memory_order_acquire)) {
				++outBusy;
				return 0;
			}
			unsigned copied = 0;
			if (boundBody == body && boundWorld == world) {
				for (unsigned i = 0; i < count; ++i) out[copied++] = pending[i];
			}
			count = 0;
			locked.clear(std::memory_order_release);
			return copied;
		}
	};

	struct EpisodeMeta {
		uint32_t vehicleID = 0, baseID = 0, triggerFrame = 0, reason = 0;
		std::uintptr_t body = 0;
		unsigned triggerStage = kOther, episode = 0, count = 0;
		float triggerValue = 0, mass = 0, comZ = 0, invIx = 0;
	};

	class Recorder {
		FrameRecord ring[kRing];
		unsigned head = 0, count = 0;
		unsigned postRemaining = 0, cooldown = 0, episodes = 0;
		uint32_t vehicleID = 0, baseID = 0, triggerFrame = 0, reason = 0, prevFrame = 0, prevTick = 0;
		std::uintptr_t bodyToken = 0;
		unsigned triggerStage = kOther;
		float triggerValue = 0, mass = 0, comZ = 0, invIx = 0;
		bool triggered = false, ready = false, prevValid = false;
		BodySample prevEnd;

		FrameRecord active;
		BodySample lastSample;
		bool frameOpen = false;

		void ClearRing()
		{
			head = count = 0;
			postRemaining = 0;
			triggerFrame = reason = 0;
			triggerStage = kOther;
			triggerValue = 0;
			triggered = ready = false;
		}

		void EvaluateTrigger(const FrameRecord& rec)
		{
			if (triggered || cooldown || episodes >= kMaxEpisodes) return;
			uint32_t hit = 0;
			unsigned bestStage = kOther;
			float bestSigned = 0, bestAbs = 0;
			for (unsigned s = 0; s < kStageCount; ++s) {
				if (s == kUnattributed && !rec.hasPrev) continue;
				float v = rec.stageRoll[s];
				float a = std::fabs(v);
				if (a > bestAbs) {
					bestAbs = a;
					bestSigned = v;
					bestStage = s;
				}
			}
			if (bestAbs >= kStageRollJumpDegS) {
				hit |= kReasonStageJump;
				triggerStage = bestStage;
				triggerValue = bestSigned;
			}
			float peakRate = (std::fmax)(std::fabs(rec.preLimit.rollRate), std::fabs(rec.end.rollRate));
			if (peakRate >= kAbsRollRateDegS) {
				hit |= kReasonRollRate;
				if (!(hit & kReasonStageJump)) triggerValue = peakRate;
			}
			float peakRoll = (std::fmax)(std::fabs(rec.preLimit.rollDeg), std::fabs(rec.end.rollDeg));
			if (peakRoll >= kAbsRollDeg) {
				hit |= kReasonRollAngle;
				if (!(hit & (kReasonStageJump | kReasonRollRate))) triggerValue = peakRoll;
			}
			float minUp = (std::fmin)(rec.preLimit.upDot, rec.end.upDot);
			if (minUp <= kMinUpDot) {
				hit |= kReasonTilt;
				if (!(hit & (kReasonStageJump | kReasonRollRate | kReasonRollAngle))) triggerValue = minUp;
			}
			if (!hit) return;
			triggered = true;
			reason = hit;
			triggerFrame = rec.frame;
			postRemaining = kPostFrames;
		}

	public:
		bool Ready() const { return ready; }

		bool Open() const { return frameOpen; }

		std::uintptr_t ActiveBody() const { return bodyToken; }

		FrameRecord& ActiveFrame() { return active; }

		bool BeginFrame(uint32_t veh, uint32_t base, std::uintptr_t body, uint32_t frame,
			uint32_t tick, float dt, float bodyMass, float bodyComZ, float bodyInvIx,
			const BodySample& preLimit)
		{
			frameOpen = false;
			if (!veh || !body || !preLimit.valid || !std::isfinite(dt) || dt <= 0) return false;
			bool identityChanged = veh != vehicleID || body != bodyToken;
			if (identityChanged) {
				if (triggered && count) {
					ready = true;
					return false;
				}
				ClearRing();
				cooldown = 0;
				if (veh != vehicleID) episodes = 0;
				prevValid = false;
				vehicleID = veh;
				baseID = base;
				bodyToken = body;
				mass = bodyMass;
				comZ = bodyComZ;
				invIx = bodyInvIx;
			}
			active = FrameRecord();
			active.frame = frame;
			active.tick = tick;
			active.dt = dt;
			active.preLimit = preLimit;
			active.postLimit = preLimit;
			active.end = preLimit;
			if (prevValid && frame - prevFrame == 1 && tick - prevTick <= 250) {
				active.hasPrev = true;
				active.stageRoll[kUnattributed] = preLimit.rollRate - prevEnd.rollRate;
				active.stagePitch[kUnattributed] = preLimit.pitchRate - prevEnd.pitchRate;
			}
			lastSample = preLimit;
			frameOpen = true;
			return true;
		}

		void Observe(Stage stage, const BodySample& sample)
		{
			if (!frameOpen || !sample.valid || stage >= kStageCount) return;
			active.stageRoll[stage] += sample.rollRate - lastSample.rollRate;
			active.stagePitch[stage] += sample.pitchRate - lastSample.pitchRate;
			if (stage == kHullLimit) active.postLimit = sample;
			lastSample = sample;
		}

		void CancelFrame()
		{
			frameOpen = false;
		}

		void FinishFrame(const BodySample& endSample, const SupportState& support, uint32_t committedFrame)
		{
			if (!frameOpen) return;
			frameOpen = false;
			if (!endSample.valid) return;
			active.frame = committedFrame;
			active.stageRoll[kOther] += endSample.rollRate - lastSample.rollRate;
			active.stagePitch[kOther] += endSample.pitchRate - lastSample.pitchRate;
			active.end = endSample;
			active.support = support;
			prevValid = true;
			prevFrame = committedFrame;
			prevTick = active.tick;
			prevEnd = endSample;
			ring[head] = active;
			head = (head + 1) % kRing;
			if (!triggered) {
				if (count < kPreFrames + 1) ++count;
				if (cooldown) --cooldown;
				else EvaluateTrigger(active);
			} else {
				if (count < kRing) ++count;
				if (postRemaining) --postRemaining;
				if (!postRemaining || count == kRing) ready = true;
			}
		}

		bool FlushPending()
		{
			frameOpen = false;
			prevValid = false;
			if (triggered && count) {
				ready = true;
				return true;
			}
			ClearRing();
			vehicleID = baseID = 0;
			bodyToken = 0;
			return false;
		}

		template<class Callback>
		bool ConsumeEpisode(Callback&& callback)
		{
			if (!ready || !count) return false;
			EpisodeMeta meta;
			meta.vehicleID = vehicleID;
			meta.baseID = baseID;
			meta.body = bodyToken;
			meta.triggerFrame = triggerFrame;
			meta.reason = reason;
			meta.triggerStage = triggerStage;
			meta.triggerValue = triggerValue;
			meta.episode = ++episodes;
			meta.count = count;
			meta.mass = mass;
			meta.comZ = comZ;
			meta.invIx = invIx;
			callback(meta, [&](unsigned index) -> const FrameRecord& {
				return ring[(head + kRing - count + index) % kRing];
			});
			ClearRing();
			cooldown = kCooldownFrames;
			return true;
		}
	};
}
