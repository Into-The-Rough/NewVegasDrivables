#pragma once

#include <cstddef>
#include <cstdint>
#include <cmath>
#include <limits>

namespace Drivables
{
	namespace OneBodyPolicy
	{
		enum BodyAuditResult
		{
			kBodyAuditIgnored,
			kBodyAuditClear,
			kBodyAuditKeep,
			kBodyAuditQueue
		};

		constexpr float kParkedFriction = 0.90f;

		enum ParkedDatumResult
		{
			kParkedDatumMiss,
			kParkedDatumAccepted,
			kParkedDatumUnsafe,
			kParkedDatumUnsupported,
			kParkedDatumUnchanged,
			kParkedDatumUnloaded
		};

		struct DatumConsensus
		{
			bool accepted = false;
			float ground = 0;
			float spread = 0;
			int hits = 0;
			int agreeing = 0;
		};

		inline DatumConsensus ResolveDatumConsensus(const float* ground,
			const float* normalZ, const bool* hit, int count, float tolerance,
			float minimumNormal, int minimumAgreement)
		{
			DatumConsensus result;
			if (!ground || !normalZ || !hit || count <= 0 || count > 8
				|| !std::isfinite(tolerance) || tolerance < 0
				|| !std::isfinite(minimumNormal) || minimumAgreement <= 0)
				return result;
			float values[8] = {};
			for (int i = 0; i < count; i++) {
				if (!hit[i] || !std::isfinite(ground[i]) || !std::isfinite(normalZ[i])
					|| normalZ[i] < minimumNormal)
					continue;
				values[result.hits++] = ground[i];
			}
			for (int i = 1; i < result.hits; i++) {
				float value = values[i];
				int j = i;
				while (j > 0 && values[j - 1] > value) {
					values[j] = values[j - 1];
					j--;
				}
				values[j] = value;
			}
			if (result.hits < minimumAgreement) return result;
			result.ground = values[result.hits / 2];
			float low = result.ground, high = result.ground;
			for (int i = 0; i < result.hits; i++) {
				if (std::fabs(values[i] - result.ground) > tolerance) continue;
				result.agreeing++;
				if (values[i] < low) low = values[i];
				if (values[i] > high) high = values[i];
			}
			result.spread = high - low;
			result.accepted = result.agreeing >= minimumAgreement;
			return result;
		}

		inline bool DatumPending(ParkedDatumResult result)
		{
			return result != kParkedDatumAccepted;
		}

		struct DatumRetryState
		{
			bool pending = false;
			std::uint32_t failures = 0;
			float wait = 0;
		};

		inline float DatumRetryDelay(std::uint32_t failures)
		{
			if (!failures) return 0;
			std::uint32_t step = failures - 1;
			if (step > 4) step = 4;
			return 0.5f * static_cast<float>(1u << step);
		}

		inline DatumRetryState NextDatumRetry(ParkedDatumResult result,
			std::uint32_t priorFailures)
		{
			DatumRetryState retry;
			if (!DatumPending(result)) return retry;
			retry.pending = true;
			retry.failures = priorFailures;
			if (result == kParkedDatumUnchanged || result == kParkedDatumUnsupported
				|| result == kParkedDatumUnloaded) {
				retry.wait = 8;
				return retry;
			}
			if (retry.failures < (std::numeric_limits<std::uint32_t>::max)())
				retry.failures++;
			retry.wait = DatumRetryDelay(retry.failures);
			return retry;
		}

		inline bool LargeDatumCorroborated(float delta, bool terrainValid,
			float terrain, float collisionGround, float threshold, float tolerance)
		{
			if (!std::isfinite(delta) || !std::isfinite(threshold)
				|| !std::isfinite(tolerance) || threshold < 0 || tolerance < 0)
				return false;
			if (delta <= threshold) return true;
			return terrainValid && std::isfinite(terrain)
				&& std::isfinite(collisionGround)
				&& std::fabs(terrain - collisionGround) <= tolerance;
		}

		inline bool DatumDropSafe(float delta, float maximumDrop)
		{
			return std::isfinite(delta) && std::isfinite(maximumDrop)
				&& maximumDrop >= 0 && delta >= -maximumDrop;
		}

		struct ParkedBodyContract
		{
			bool keyframed = false;
			bool activationLayer = false;
			bool collisionEnabled = false;
			bool ungrouped = false;
			float friction = 0;
		};

		inline bool ContractValid(const ParkedBodyContract& contract)
		{
			return contract.keyframed && contract.activationLayer
				&& contract.collisionEnabled && contract.ungrouped
				&& std::isfinite(contract.friction)
				&& std::fabs(contract.friction - kParkedFriction) <= 0.001f;
		}

		inline bool MotionOwnsBody(bool driving, bool coasting, bool bumped)
		{
			return driving || coasting || bumped;
		}

		inline BodyAuditResult AuditBody(bool driving, bool coasting, bool bumped,
			bool referenceLoaded, bool bodyInWorld, const void* configuredBody,
			const void* liveBody, const ParkedBodyContract& contract = {})
		{
			if (MotionOwnsBody(driving, coasting, bumped)) return kBodyAuditIgnored;
			if (!referenceLoaded || !bodyInWorld || !liveBody) return kBodyAuditClear;
			return configuredBody == liveBody && ContractValid(contract)
				? kBodyAuditKeep : kBodyAuditQueue;
		}

		//a coasting hull is live already, the mount resumes that body and parking waits
		inline bool DeferActivation(bool configurationPending, bool coasting = false)
		{
			return configurationPending && !coasting;
		}

		inline bool ConsumePendingActivation(std::uint32_t pendingHull,
			std::uint32_t configuredHull)
		{
			return pendingHull && pendingHull == configuredHull;
		}

		//a bumped hull must not stay dynamic forever, anything touching it resets
		//the rest timer, so an age timeout reparks a slow drifter and a hard cap
		//reparks whatever is left
		inline bool ResolveBumpedSettle(float restSeconds, float ageSeconds,
			float linearSq, float angularSq)
		{
			if (!(restSeconds >= 0) || !(ageSeconds >= 0)
				|| !(linearSq >= 0) || !(angularSq >= 0))
				return false;
			if (restSeconds >= 1.2f) return true;
			if (ageSeconds >= 30.0f) return true;
			return ageSeconds >= 12.0f && linearSq < 0.25f && angularSq < 0.25f;
		}

		enum BumpedAction { kBumpedWatch, kBumpedRelease, kBumpedPark };

		inline BumpedAction ResolveBumpedAction(bool driving, bool coasting,
			float restSeconds, float ageSeconds, float linearSq, float angularSq)
		{
			if (MotionOwnsBody(driving, coasting, false)) return kBumpedRelease;
			return ResolveBumpedSettle(restSeconds, ageSeconds, linearSq, angularSq)
				? kBumpedPark : kBumpedWatch;
		}

	}
}
