#pragma once

#include <cmath>

namespace VehicleDamageFx
{
	//the vanilla flamer fires 8/s, so contacts land about 125ms apart and any gap
	//inside the continuity window counts as the same burst. a lone shot never
	//accumulates, the burst has to run for the ignite window before the car catches
	constexpr unsigned int kFlameContinuousGapMs = 450;
	constexpr unsigned int kFlameDamagePeriodMs = 200;
	constexpr unsigned int kFlameIgniteMs = 500;
	constexpr unsigned int kFlameTyreMs = 700;
	constexpr unsigned int kFlameTyrePeriodMs = 200;
	constexpr unsigned int kFlameBurnMs = 8000;
	constexpr unsigned int kFlameBurnRefreshMs = 2000;
	constexpr unsigned int kFlameShaderRetryMs = 1000;
	constexpr unsigned int kFlameExposureCapMs = 4000;
	constexpr unsigned int kFlameCookOffMs = 2500;
	constexpr unsigned int kFlameChainIntervalMs = 1000;
	constexpr float kFlameBurnDamagePerSecond = 0.03f;
	constexpr float kFlameSelfSustainHealth = 0.5f;
	constexpr float kFlameShaderMinSeconds = 2.5f;
	constexpr float kCriticalFireHealth = 0.15f;
	constexpr float kCriticalFireSeconds = 8.0f;

	struct FlameContactState
	{
		unsigned int lastContactTick = 0;
		unsigned int exposureMs = 0;
		unsigned int gapMs = 0;
		unsigned int nextDamageTick = 0;
		unsigned int nextTyreTick = 0;
		unsigned int burnUntilTick = 0;
		unsigned int shaderUntilTick = 0;
		unsigned int shaderRetryTick = 0;
		unsigned int cookOffTick = 0;
		unsigned int nextChainTick = 0;
		bool active = false;
		bool burning = false;
		bool criticalFire = false;
		float criticalSeconds = 0;
	};

	struct FlameContactResult
	{
		bool damage = false;
		bool ignite = false;
		bool tyre = false;
		bool burst = false;
	};

	struct FlameBurnResult
	{
		float damage = 0;
		float shaderSeconds = 0;
		bool cookOff = false;
		bool ended = false;
		bool chain = false;
	};

	inline bool TickReached(unsigned int now, unsigned int target)
	{
		return now - target < 0x80000000u;
	}

	//a car already alight only has its burn extended, a fresh ignition waits a
	//chain interval before it can spread so a car park goes up in a ripple
	inline bool IgniteFlame(FlameContactState& state, unsigned int now)
	{
		bool fresh = !state.burning;
		if (fresh) {
			state.burning = true;
			state.shaderUntilTick = 0;
			state.shaderRetryTick = 0;
			state.cookOffTick = 0;
			state.nextChainTick = now + kFlameChainIntervalMs;
		}
		state.burnUntilTick = now + kFlameBurnMs;
		return fresh;
	}

	inline void ExtinguishFlame(FlameContactState& state)
	{
		state.burning = false;
		state.burnUntilTick = 0;
		state.shaderUntilTick = 0;
		state.shaderRetryTick = 0;
		state.cookOffTick = 0;
		state.criticalFire = false;
		state.criticalSeconds = 0;
	}

	inline bool IgniteCriticalFire(FlameContactState& state, unsigned int now)
	{
		bool fresh = !state.criticalFire;
		IgniteFlame(state, now);
		if (fresh) {
			state.criticalFire = true;
			state.criticalSeconds = kCriticalFireSeconds;
			state.cookOffTick = 0;
		}
		return fresh;
	}

	inline float CriticalFireDamage(FlameContactState& state, unsigned int now,
		float health, float maxHealth, float damage)
	{
		if (!(health > 0) || !(maxHealth > 0) || !(damage > 0)
			|| health - damage > maxHealth * kCriticalFireHealth)
			return damage;
		IgniteCriticalFire(state, now);
		float allowed = health > 1.0f ? health - 1.0f : 0;
		return damage < allowed ? damage : allowed;
	}

	inline FlameContactResult RegisterFlameContact(FlameContactState& state,
		unsigned int now)
	{
		FlameContactResult result;
		unsigned int gap = now - state.lastContactTick;
		if (!state.active || gap > kFlameContinuousGapMs) {
			state.active = true;
			state.exposureMs = 0;
			state.nextDamageTick = now;
			state.nextTyreTick = now;
			result.burst = true;
			gap = 0;
		}
		else {
			state.exposureMs += gap;
			if (state.exposureMs > kFlameExposureCapMs)
				state.exposureMs = kFlameExposureCapMs;
		}
		state.gapMs = gap;
		state.lastContactTick = now;
		if (TickReached(now, state.nextDamageTick)) {
			result.damage = true;
			state.nextDamageTick = now + kFlameDamagePeriodMs;
		}
		if (state.exposureMs >= kFlameIgniteMs)
			result.ignite = IgniteFlame(state, now);
		if (state.exposureMs >= kFlameTyreMs && TickReached(now, state.nextTyreTick)) {
			result.tyre = true;
			state.nextTyreTick = now + kFlameTyrePeriodMs;
		}
		return result;
	}

	//per frame while burning. the fire feeds on a car below half health so it
	//burns to the cook-off instead of dying out, and the shader is replayed with
	//the remaining burn as its length whenever its own tail comes near
	inline FlameBurnResult UpdateFlameBurn(FlameContactState& state,
		unsigned int now, float dt, float health, float maxHealth,
		float burnRate = kFlameBurnDamagePerSecond)
	{
		FlameBurnResult result;
		if (!state.burning) return result;
		if (dt != dt || dt < 0) dt = 0;
		else if (dt > 0.1f) dt = 0.1f;
		if (!(health > 0) || !(maxHealth > 0)) {
			ExtinguishFlame(state);
			result.ended = true;
			return result;
		}
		if (state.criticalFire && health > maxHealth * kCriticalFireHealth) {
			ExtinguishFlame(state);
			result.ended = true;
			return result;
		}
		if (health <= maxHealth * kFlameSelfSustainHealth)
			state.burnUntilTick = now + kFlameBurnMs;
		if (TickReached(now, state.burnUntilTick)) {
			ExtinguishFlame(state);
			result.ended = true;
			return result;
		}
		if ((!state.shaderRetryTick || TickReached(now, state.shaderRetryTick))
			&& (state.shaderUntilTick == 0
			|| (TickReached(now, state.shaderUntilTick - kFlameBurnRefreshMs)
				&& !TickReached(state.shaderUntilTick, state.burnUntilTick)))) {
			float seconds = (state.burnUntilTick - now) * 0.001f;
			if (seconds < kFlameShaderMinSeconds) seconds = kFlameShaderMinSeconds;
			else if (seconds > kFlameBurnMs * 0.001f) seconds = kFlameBurnMs * 0.001f;
			result.shaderSeconds = seconds;
			state.shaderUntilTick = now + (unsigned int)(seconds * 1000.0f);
			state.shaderRetryTick = 0;
		}
		if (state.criticalFire) {
			state.criticalSeconds -= dt;
			result.cookOff = state.criticalSeconds <= 0;
			float damage = maxHealth * burnRate * dt;
			float allowed = health > 1.0f ? health - 1.0f : 0;
			result.damage = damage < allowed ? damage : allowed;
		}
		else if (state.cookOffTick == 0) {
			float damage = maxHealth * burnRate * dt;
			if (damage >= health - 1.0f) {
				damage = health > 1.0f ? health - 1.0f : 0;
				state.cookOffTick = now + kFlameCookOffMs;
			}
			result.damage = damage;
		}
		else if (TickReached(now, state.cookOffTick))
			result.cookOff = true;
		if (TickReached(now, state.nextChainTick)) {
			result.chain = true;
			state.nextChainTick = now + kFlameChainIntervalMs;
		}
		return result;
	}

	//explosion reach on a hull. the falloff is the engine's own 1-(d/r)^2, the push
	//saturates like the engine's 8000 impulse cap so a frag and a missile both give
	//a full shove and the plugin's own car blast lands just under it
	constexpr float kBlastSaturationForce = 60.0f;
	constexpr float kBlastLaunchMax = 520.0f;
	constexpr float kBlastLift = 0.7f;
	constexpr float kBlastSpinLever = 0.35f;

	inline float BlastFalloff(float distance, float radius)
	{
		if (!std::isfinite(distance) || !std::isfinite(radius) || !(radius > 0)
			|| distance < 0 || distance >= radius)
			return 0;
		float fraction = distance / radius;
		return 1.0f - fraction * fraction;
	}

	inline float BlastDamage(float explosionDamage, float falloff, float multiplier)
	{
		if (!std::isfinite(explosionDamage) || !(explosionDamage > 0) || !(falloff > 0)
			|| !std::isfinite(multiplier) || !(multiplier > 0))
			return 0;
		return explosionDamage * falloff * multiplier;
	}

	inline float BlastLaunch(float force, float falloff)
	{
		if (!std::isfinite(force) || !(force > 0) || !(falloff > 0)) return 0;
		float strength = force / kBlastSaturationForce;
		if (strength > 1.0f) strength = 1.0f;
		return strength * falloff * kBlastLaunchMax;
	}

	//unit push direction from the blast to the car with lift folded in, a blast
	//directly underneath still pushes straight up
	inline bool BlastDirection(float dx, float dy, float dz, float lift, float* out)
	{
		if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(dz)
			|| !std::isfinite(lift) || !out)
			return false;
		float flat = std::sqrt(dx * dx + dy * dy);
		if (flat > 0.001f) { dx /= flat; dy /= flat; }
		else { dx = 0; dy = 0; }
		dz = dz > 0 ? lift : lift * 0.5f;
		if (flat <= 0.001f) dz = 1.0f;
		float length = std::sqrt(dx * dx + dy * dy + dz * dz);
		if (!(length > 0.001f)) return false;
		out[0] = dx / length;
		out[1] = dy / length;
		out[2] = dz / length;
		return true;
	}

	inline unsigned int BlastCookOffDelay(unsigned int refID)
	{
		return 1500u + refID % 2000u;
	}

	inline float FlamePulseDamage(float currentHealth, float hitDamage,
		float weaponDamage, float multiplier, bool detonatesOnShot)
	{
		if (!(currentHealth > 0)) return 0;
		float base = hitDamage > weaponDamage ? hitDamage : weaponDamage;
		if (!(base > 0)) return 0;
		if (detonatesOnShot) return currentHealth;
		if (!(multiplier > 0)) return 0;
		//five pulses per second make fire sustained damage, not four cone hits per frame
		return base * multiplier * 0.5f;
	}

	//vehicle local box, x forward, y left, z up from the ground datum
	struct FlameBox
	{
		float minX = 0, maxX = 0, minY = 0, maxY = 0, minZ = 0, maxZ = 0;
	};

	constexpr float kFlameWidth = 24.0f;
	constexpr float kFlameSpread = 0.06f;

	inline FlameBox FlameBoxFromFootprint(float frontDistance, float rearDistance,
		float halfTrack, float wheelRadius, float roofHeight)
	{
		FlameBox box;
		float overhang = wheelRadius + 20.0f;
		box.minX = -(rearDistance + overhang);
		box.maxX = frontDistance + overhang;
		box.maxY = halfTrack + 30.0f;
		box.minY = -box.maxY;
		box.minZ = -10.0f;
		box.maxZ = roofHeight;
		return box;
	}

	inline bool FlameBoxValid(const FlameBox& box)
	{
		return std::isfinite(box.minX) && std::isfinite(box.maxX)
			&& std::isfinite(box.minY) && std::isfinite(box.maxY)
			&& std::isfinite(box.minZ) && std::isfinite(box.maxZ)
			&& box.maxX > box.minX && box.maxY > box.minY && box.maxZ > box.minZ;
	}

	inline bool FlamePointInBox(const FlameBox& box, float x, float y, float z,
		float pad)
	{
		if (!FlameBoxValid(box) || !std::isfinite(x) || !std::isfinite(y)
			|| !std::isfinite(z) || !std::isfinite(pad) || pad < 0)
			return false;
		return x >= box.minX - pad && x <= box.maxX + pad
			&& y >= box.minY - pad && y <= box.maxY + pad
			&& z >= box.minZ - pad && z <= box.maxZ + pad;
	}

	//slab test against the box grown by the flame width at the box centre, the
	//entry distance comes back so the nearest vehicle along the ray wins
	inline bool FlameRayHitsBox(const FlameBox& box, float ox, float oy, float oz,
		float dx, float dy, float dz, float range, float* outEntry = nullptr)
	{
		if (!FlameBoxValid(box) || !std::isfinite(ox) || !std::isfinite(oy)
			|| !std::isfinite(oz) || !std::isfinite(dx) || !std::isfinite(dy)
			|| !std::isfinite(dz) || !std::isfinite(range) || !(range > 0))
			return false;
		float length2 = dx * dx + dy * dy + dz * dz;
		if (!(length2 > 0.001f)) return false;
		float invLength = 1.0f / std::sqrt(length2);
		dx *= invLength;
		dy *= invLength;
		dz *= invLength;
		float toCentre = ((box.minX + box.maxX) * 0.5f - ox) * dx
			+ ((box.minY + box.maxY) * 0.5f - oy) * dy
			+ ((box.minZ + box.maxZ) * 0.5f - oz) * dz;
		if (toCentre < 0) toCentre = 0;
		else if (toCentre > range) toCentre = range;
		float pad = kFlameWidth + toCentre * kFlameSpread;
		float tMin = 0, tMax = range;
		const float origin[3] = { ox, oy, oz };
		const float direction[3] = { dx, dy, dz };
		const float lo[3] = { box.minX - pad, box.minY - pad, box.minZ - pad };
		const float hi[3] = { box.maxX + pad, box.maxY + pad, box.maxZ + pad };
		for (int axis = 0; axis < 3; axis++) {
			if (std::fabs(direction[axis]) < 0.000001f) {
				if (origin[axis] < lo[axis] || origin[axis] > hi[axis]) return false;
				continue;
			}
			float t1 = (lo[axis] - origin[axis]) / direction[axis];
			float t2 = (hi[axis] - origin[axis]) / direction[axis];
			if (t1 > t2) { float swap = t1; t1 = t2; t2 = swap; }
			if (t1 > tMin) tMin = t1;
			if (t2 < tMax) tMax = t2;
			if (tMin > tMax) return false;
		}
		if (outEntry) *outEntry = tMin;
		return true;
	}

	struct ExposedEngineSmokeState
	{
		float scale = 0;
		float impact = 0;
		float impactHold = 0;
		float wispPhase = 0;
		bool wasEngineOn = false;
	};

	struct ExposedEngineSmokeInput
	{
		float dt = 0;
		bool enabled = false;
		bool engineOn = false;
		float healthFraction = 1;
	};

	inline void ClearExposedEngineSmoke(ExposedEngineSmokeState& state)
	{
		state = ExposedEngineSmokeState();
	}

	inline float EngineImpactStrength(float incomingNormal)
	{
		if (!(incomingNormal > 10.0f)) return 0;
		float strength = (incomingNormal - 10.0f) / 15.0f;
		if (strength > 1.0f) strength = 1.0f;
		return 0.25f + strength * 0.75f;
	}

	inline bool ExposedEngineHit(float localX, float localY, float localZ)
	{
		if (localX != localX || localY != localY || localZ != localZ) return false;
		return localX >= -70.0f && localX <= 70.0f
			&& localY >= -50.0f && localY <= 50.0f
			&& localZ >= -65.0f && localZ <= 65.0f;
	}

	inline void TriggerExposedEngineImpact(ExposedEngineSmokeState& state,
		float strength)
	{
		if (!(strength > 0)) return;
		if (strength > 1.0f) strength = 1.0f;
		float pulse = 0.55f + strength * 0.65f;
		if (pulse > state.impact) state.impact = pulse;
		state.impactHold = 0.22f;
	}

	inline float UpdateExposedEngineSmoke(ExposedEngineSmokeState& state,
		const ExposedEngineSmokeInput& input)
	{
		if (!input.enabled) {
			ClearExposedEngineSmoke(state);
			return 0;
		}

		float dt = input.dt;
		if (dt != dt || dt < 0) dt = 0;
		else if (dt > 0.1f) dt = 0.1f;
		if (input.engineOn && !state.wasEngineOn) state.wispPhase = 0;
		state.wasEngineOn = input.engineOn;

		float target = 0;
		if (input.engineOn && input.healthFraction <= 0.5f) {
			state.wispPhase += dt;
			if (input.healthFraction <= 0.25f) {
				while (state.wispPhase >= 1.6f) state.wispPhase -= 1.6f;
				float phase = state.wispPhase / 0.8f;
				if (phase > 1.0f) phase = 2.0f - phase;
				target = 0.65f + phase * 0.15f;
			}
			else {
				while (state.wispPhase >= 3.0f) state.wispPhase -= 3.0f;
				if (state.wispPhase < 0.8f) target = 0.38f;
			}
		}

		if (state.impactHold > 0) {
			state.impactHold -= dt;
			if (state.impactHold < 0) state.impactHold = 0;
		}
		else if (state.impact > 0) {
			state.impact -= 1.6f * dt;
			if (state.impact < 0) state.impact = 0;
		}
		if (state.impact > target) target = state.impact;

		float rate = target > state.scale ? 9.0f : 1.6f;
		float blend = rate * dt;
		if (blend > 1.0f) blend = 1.0f;
		state.scale += (target - state.scale) * blend;
		if (target == 0 && state.scale < 0.01f) state.scale = 0;
		return state.scale;
	}

	inline unsigned char SmokeStage(bool enabled, float healthFraction)
	{
		if (!enabled || healthFraction > 0.5f) return 0;
		return healthFraction <= 0.25f ? 2 : 1;
	}

	inline float ProjectileDamage(float currentHealth, float hitDamage,
		float multiplier, bool detonatesOnShot)
	{
		if (currentHealth <= 0 || hitDamage <= 0) return 0;
		if (detonatesOnShot) return currentHealth;
		float damage = hitDamage * multiplier;
		return damage > 0 ? damage : 0;
	}
}
