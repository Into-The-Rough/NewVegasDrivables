#pragma once

#include <algorithm>
#include <cmath>

namespace Drivables::ScrapyardCrusherPolicy {
	//the bed in the press's own frame, its long axis is +y and a car drives on from -y
	constexpr float kBedHalfWidth = 200.0f;
	constexpr float kBedHalfLength = 300.0f;
	constexpr float kBedTop = 6.0f;
	constexpr float kHeadRest = 500.0f;
	constexpr float kCrushedHeight = 106.0f;
	constexpr float kCrushedLength = 552.0f;
	constexpr float kMinCrushedScale = 0.35f;
	constexpr float kMaxCrushedScale = 1.05f;
	constexpr float kLowerSeconds = 8.4f;
	constexpr float kHoldSeconds = 1.2f;
	constexpr float kRaiseSeconds = 8.5f;
	constexpr float kCrunchInterval = 0.45f;
	constexpr float kSettleSeconds = 2.6f;
	constexpr float kFreeStrain = 0.15f;
	constexpr float kRaiseStrain = 0.3f;
	constexpr float kSeatDrop = 4.0f;
	constexpr float kSlabSeconds = 3.0f;
	constexpr float kPersonHeight = 110.0f;
	constexpr float kPeopleInterval = 0.2f;
	constexpr float kCrushDamage = 100000.0f;
	constexpr float kCapsPerMass = 0.05f;
	constexpr float kMassPerScrap = 300.0f;
	constexpr int kMaxScrap = 15;

	struct Quote {
		int caps = 0, scrap = 0;
	};

	inline Quote Price(float mass, bool wreck = false)
	{
		Quote quote;
		if (!std::isfinite(mass) || mass <= 0) return quote;
		quote.caps = (int)std::lround(mass * kCapsPerMass);
		quote.scrap = std::clamp((int)std::lround(mass / kMassPerScrap), 1, kMaxScrap);
		if (wreck) {
			quote.caps /= 2;
			quote.scrap /= 2;
		}
		return quote;
	}

	//corners of the car's footprint, already in the press frame
	inline bool OnBed(const float (&x)[4], const float (&y)[4])
	{
		float cx = 0, cy = 0;
		for (int i = 0; i < 4; ++i) {
			cx += x[i] * 0.25f;
			cy += y[i] * 0.25f;
		}
		return std::fabs(cx) < kBedHalfWidth && std::fabs(cy) < kBedHalfLength;
	}


	//the crushed car left behind keeps the car's length
	inline bool Protrudes(const float (&x)[4], const float (&y)[4])
	{
		for (int i = 0; i < 4; ++i)
			if (std::fabs(x[i]) > kBedHalfWidth || std::fabs(y[i]) > kBedHalfLength) return true;
		return false;
	}

	//where a footprint's centre rests along one axis of the bed, the middle when it is wider than the bed
	inline float Seated(float centre, float half, float bedHalf)
	{
		if (!std::isfinite(centre) || !(half < bedHalf)) return 0;
		return std::clamp(centre, half - bedHalf, bedHalf - half);
	}

	inline float CrushedScale(float carLength)
	{
		if (!std::isfinite(carLength) || carLength <= 0) return 1.0f;
		return std::clamp(carLength / kCrushedLength, kMinCrushedScale, kMaxCrushedScale);
	}

	inline float Smooth(float t)
	{
		t = std::clamp(t, 0.0f, 1.0f);
		return t * t * (3 - 2 * t);
	}

	//the head's underside above the bed top, falling from rest to the crushed car's height
	inline float Lowered(float elapsed, float bottom)
	{
		return kHeadRest + (bottom - kHeadRest) * Smooth(elapsed / kLowerSeconds);
	}

	inline float Raised(float elapsed, float bottom)
	{
		return bottom + (kHeadRest - bottom) * Smooth(elapsed / kRaiseSeconds);
	}

	//how much of the car's height is left under the head, 1 until it touches the roof
	//how hard the pump works: light while the lid runs free, full with it down on the load
	inline float Strain(float head, float roof, float bottom)
	{
		if (!(roof > bottom) || !std::isfinite(head) || head >= roof) return kFreeStrain;
		return kFreeStrain + (1.0f - kFreeStrain) * std::clamp((roof - head) / (roof - bottom), 0.0f, 1.0f);
	}

	inline float Squash(float head, float roof, float bottom)
	{
		if (!(roof > bottom) || !std::isfinite(head)) return 1.0f;
		return std::clamp(head / roof, bottom / roof, 1.0f);
	}
}
