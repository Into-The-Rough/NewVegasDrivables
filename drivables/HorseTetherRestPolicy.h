#pragma once

#include <cmath>
#include <cstdint>

namespace HorseTetherRestPolicy {
	constexpr float kRestedThresholdSeconds = 25.0f;
	constexpr float kRestedGameHoursThreshold = 0.95f;
	constexpr float kMaxReasonableGameDayJump = 365.0f;
	constexpr float kWellRestedDurationSeconds = 180.0f;
	constexpr float kWellRestedDrainScale = 0.75f;
	constexpr float kTetherStaminaRegenScale = 2.5f;
	constexpr float kTetherHealthRegenPerSecond = 3.0f;

	struct Entry {
		float realSeconds = 0;
		float lastGameDays = -1.0f;
		float wellRestedRemaining = 0;
		bool earned = false;
		bool announced = false;
	};

	struct HitchedStep {
		float healthRestore = 0;
		float extraStaminaSeconds = 0;
		bool fullRest = false;
		bool newlyEarned = false;
	};

	inline HitchedStep StepHitched(Entry& entry, float dt, float gameDays, bool safe)
	{
		HitchedStep out;
		bool haveDays = std::isfinite(gameDays) && gameDays >= 0;
		if (!safe) {
			if (haveDays) entry.lastGameDays = gameDays;
			return out;
		}
		if (haveDays && entry.lastGameDays >= 0) {
			float deltaDays = gameDays - entry.lastGameDays;
			if (deltaDays >= (kRestedGameHoursThreshold / 24.0f) && deltaDays <= kMaxReasonableGameDayJump) {
				out.fullRest = true;
				bool wasEarned = entry.earned;
				entry.earned = true;
				entry.realSeconds = kRestedThresholdSeconds;
				entry.wellRestedRemaining = kWellRestedDurationSeconds;
				entry.announced = false;
				out.newlyEarned = !wasEarned;
			}
		}
		if (haveDays) entry.lastGameDays = gameDays;
		if (!std::isfinite(dt) || dt <= 0) return out;
		if (dt > 0.5f) dt = 0.5f;

		if (!out.fullRest) {
			out.healthRestore = kTetherHealthRegenPerSecond * dt;
			out.extraStaminaSeconds = (kTetherStaminaRegenScale - 1.0f) * dt;
			entry.realSeconds += dt;
			if (entry.realSeconds >= kRestedThresholdSeconds) {
				bool wasEarned = entry.earned;
				entry.earned = true;
				entry.wellRestedRemaining = kWellRestedDurationSeconds;
				if (!wasEarned) {
					entry.announced = false;
					out.newlyEarned = true;
				}
			}
		}
		return out;
	}

	inline float StepRiding(Entry& entry, float dt)
	{
		if (std::isfinite(dt) && dt > 0 && entry.wellRestedRemaining > 0) {
			if (dt > 0.5f) dt = 0.5f;
			entry.wellRestedRemaining -= dt;
			if (entry.wellRestedRemaining <= 0) {
				entry.wellRestedRemaining = 0;
				entry.earned = false;
				entry.realSeconds = 0;
			}
		}
		return entry.wellRestedRemaining > 0 ? kWellRestedDrainScale : 1.0f;
	}

	inline float DrainScale(const Entry& entry)
	{
		return entry.wellRestedRemaining > 0 ? kWellRestedDrainScale : 1.0f;
	}

	inline bool TakeAnnouncement(Entry& entry)
	{
		if (entry.wellRestedRemaining <= 0 || entry.announced) return false;
		entry.announced = true;
		return true;
	}
}
