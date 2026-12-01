#pragma once
#include <cmath>
#include <cstdint>

namespace RideMischiefPolicy {
	enum class TargetKind : uint8_t {
		None = 0,
		OccupiedTip,
		ParkedTopple,
		HorseClose,
		HorseShout
	};

	struct VehicleTraits {
		bool exposedRider = false;
		bool hoverBike = false;
		bool livingMount = false;
		bool humanPowered = false;
		bool bicycle = false;
		bool deckPropulsion = false;
		bool motorcycle = false;
		bool boat = false;
		bool fixedWing = false;
		bool tracked = false;
		bool industrialMachine = false;
		bool trailer = false;
	};

	constexpr float kCloseReach = 195.0f;
	constexpr float kShoutMaxReach = 560.0f;
	constexpr float kKickReach = 175.0f;
	constexpr float kBehindCos = 0.72f;
	constexpr uint32_t kKickPercent = 40u;
	constexpr float kRumpSlapStrength = 0.95f;
	constexpr float kShoutStrength = 0.65f;
	constexpr float kBuckStrengthMin = 0.80f;
	constexpr float kHornHorseReach = 1100.0f;
	constexpr float kGunshotHorseReach = 1800.0f;
	constexpr float kActionCooldown = 0.55f;
	constexpr float kHorseSpookCooldown = 2.5f;
	constexpr float kBoltMinDistance = 900.0f;
	constexpr float kBoltMaxDistance = 1300.0f;
	constexpr float kBoltDuration = 5.0f;

	inline bool IsLightTipFrame(const VehicleTraits& v)
	{
		if (v.hoverBike || v.livingMount || v.motorcycle || v.boat || v.fixedWing
			|| v.tracked || v.industrialMachine || v.trailer)
			return false;
		return v.humanPowered || v.bicycle || v.deckPropulsion;
	}

	inline bool CanTipOccupied(const VehicleTraits& v)
	{
		return v.exposedRider && IsLightTipFrame(v);
	}

	inline bool CanToppleParked(const VehicleTraits& v)
	{
		return IsLightTipFrame(v);
	}

	inline TargetKind ClassifyHorseDistance(float distance)
	{
		if (!std::isfinite(distance) || distance < 0 || distance > kShoutMaxReach)
			return TargetKind::None;
		return distance <= kCloseReach ? TargetKind::HorseClose : TargetKind::HorseShout;
	}

	//fnv actor heading: forward is (sin(yaw), cos(yaw)), hindquarters face (-sin(yaw), -cos(yaw))
	inline bool IsBehindHorse(float horseX, float horseY, float horseYaw,
		float playerX, float playerY, float maxDist = kKickReach)
	{
		if (!std::isfinite(horseYaw) || !(maxDist > 0)) return false;
		float dx = playerX - horseX;
		float dy = playerY - horseY;
		float d2 = dx * dx + dy * dy;
		if (!std::isfinite(d2) || d2 <= 1.0f || d2 > maxDist * maxDist) return false;
		float dist = std::sqrt(d2);
		float backX = -std::sin(horseYaw);
		float backY = -std::cos(horseYaw);
		float dot = (dx * backX + dy * backY) / dist;
		return dot >= kBehindCos;
	}

	inline bool ShouldMuleKick(uint32_t rng, bool behind)
	{
		return behind && ((rng % 100u) < kKickPercent);
	}

	inline bool ShouldBuckAiRider(uint32_t rng, float strength, float nerve, float bond)
	{
		if (!std::isfinite(strength) || strength < kBuckStrengthMin) return false;
		float n = std::isfinite(nerve) && nerve > 0 ? nerve : 0;
		float b = std::isfinite(bond) && bond > 0 ? bond : 0;
		float chance = 0.35f + (strength - kBuckStrengthMin) * 2.0f - n * 0.25f - b * 0.20f;
		if (chance < 0.15f) chance = 0.15f;
		else if (chance > 0.85f) chance = 0.85f;
		float roll = (float)(rng & 0xFFFFu) / 65535.0f;
		return roll < chance;
	}

	inline float HornSpookStrength(float distance, float radius)
	{
		float reach = (std::isfinite(radius) && radius > 0 && radius < kHornHorseReach)
			? radius
			: kHornHorseReach;
		if (!std::isfinite(distance) || distance < 0 || distance >= reach) return 0;
		float t = 1.0f - distance / reach;
		return 0.35f + 0.55f * t * t;
	}

	inline float GunshotSpookStrength(float distance, float reach = kGunshotHorseReach)
	{
		if (!std::isfinite(distance) || !std::isfinite(reach) || reach <= 0
			|| distance < 0 || distance >= reach)
			return 0;
		return 0.55f * (1.0f - distance / reach);
	}

	//vehVx/vehVy are in m/s (planarMotion.fvWX/fvWY), outLinear is in Havok velocity units
	inline void ComputeTipImpulse(float pushX, float pushY, float fwdX, float fwdY,
		float vehVx, float vehVy, float havokScale, bool parked,
		float (&outLinear)[3], float (&outAngular)[3])
	{
		float fLen = std::hypot(fwdX, fwdY);
		if (!std::isfinite(fLen) || fLen < 1e-4f) {
			fwdX = 0;
			fwdY = 1.0f;
		} else {
			fwdX /= fLen;
			fwdY /= fLen;
		}
		float rightX = fwdY;
		float rightY = -fwdX;
		float pLen = std::hypot(pushX, pushY);
		if (!std::isfinite(pLen) || pLen < 1e-4f) {
			pushX = rightX;
			pushY = rightY;
		} else {
			pushX /= pLen;
			pushY /= pLen;
		}
		float side = (pushX * rightX + pushY * rightY) >= 0 ? 1.0f : -1.0f;
		float scale = std::isfinite(havokScale) && havokScale > 0.1f ? havokScale : 6.999125481f;
		float mpsToHavok = 70.0f / scale;
		float shoveSpeed = parked ? 1.85f : 2.65f;
		float hopSpeed = parked ? 0.65f : 0.85f;
		float baseVx = std::isfinite(vehVx) ? vehVx : 0;
		float baseVy = std::isfinite(vehVy) ? vehVy : 0;
		outLinear[0] = (baseVx + pushX * shoveSpeed) * mpsToHavok;
		outLinear[1] = (baseVy + pushY * shoveSpeed) * mpsToHavok;
		outLinear[2] = hopSpeed * mpsToHavok;
		//right-hand rule around forward axis tilts +z toward +right for positive rollRate
		float rollRate = (parked ? 4.8f : 5.8f) * side;
		outAngular[0] = fwdX * rollRate;
		outAngular[1] = fwdY * rollRate;
		outAngular[2] = (parked ? 1.4f : 2.2f) * side;
	}

	struct GrabLatch {
		bool latched = false;
		bool pendingFire = false;
		bool wasDown = false;

		void Reset()
		{
			latched = false;
			pendingFire = false;
			wasDown = false;
		}

		//returns true whenever the grab input must be suppressed on this poll
		bool Step(bool rawDown, bool targetReady)
		{
			if (latched) {
				if (!rawDown) {
					latched = false;
					wasDown = false;
					return false;
				}
				wasDown = true;
				return true;
			}
			bool rising = rawDown && !wasDown;
			wasDown = rawDown;
			if (rising && targetReady) {
				latched = true;
				pendingFire = true;
				return true;
			}
			return false;
		}

		bool TakePending()
		{
			bool result = pendingFire;
			pendingFire = false;
			return result;
		}
	};
}
