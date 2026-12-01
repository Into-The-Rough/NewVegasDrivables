#pragma once

//a wheel probed by one ray is a point, and a point falls into every polygon crack and reads
//every terrain edge as an instant vertical step. a real tyre has a contact patch and rides
//the highest ground beneath it, so it bridges narrow gaps and meets a step gradually as its
//leading edge climbs first. sampling the patch and taking the ceiling reproduces both without
//filtering, which would otherwise lag genuine slopes
namespace TyrePatch
{
	constexpr int kMaxSamples = 5;

	//contact length scales with the tyre, so the patch is authored as a fraction of radius
	//rather than an absolute distance that would be wrong on every wheel size
	inline float HalfLength(float wheelRadius, float radiusFraction)
	{
		if (!(wheelRadius > 0) || !(radiusFraction > 0)) return 0;
		return wheelRadius * radiusFraction;
	}

	//offsets along the direction of travel, centre first so a single-sample fallback is the
	//plain centre probe
	inline int Offsets(float halfLength, int count, float* out)
	{
		if (count < 1) count = 1;
		if (count > kMaxSamples) count = kMaxSamples;
		if (!(halfLength > 0)) count = 1;
		out[0] = 0;
		if (count == 1) return 1;
		int pairs = (count - 1) / 2;
		int n = 1;
		for (int i = 1; i <= pairs; i++) {
			float d = halfLength * i / pairs;
			out[n++] = d;
			out[n++] = -d;
		}
		return n;
	}

	//the tyre cannot be lower than the highest thing it is resting on. a gap narrower than the
	//patch leaves outer samples on solid ground and is bridged, a hole wider than the patch
	//takes every sample down with it and is entered
	inline float Envelope(const float* heights, const bool* hit, int count, float fallback,
		bool* outAnyHit = nullptr, int* outBestIndex = nullptr)
	{
		float best = 0;
		bool any = false;
		int bestIndex = -1;
		for (int i = 0; i < count; i++) {
			if (!hit[i]) continue;
			if (!any || heights[i] > best) {
				best = heights[i];
				bestIndex = i;
				any = true;
			}
		}
		if (outAnyHit) *outAnyHit = any;
		if (outBestIndex) *outBestIndex = bestIndex;
		return any ? best : fallback;
	}

	//how far the enveloped ground moved between frames, the quantity that becomes a spring
	//force step. reported so the effect of the patch is measured rather than asserted
	inline float StepMagnitude(float ground, float previous)
	{
		float d = ground - previous;
		return d < 0 ? -d : d;
	}

	inline float HigherEdgeDirection(float positiveGround, bool positiveHit,
		float negativeGround, bool negativeHit, float tolerance)
	{
		if (positiveHit && (!negativeHit || positiveGround > negativeGround + tolerance))
			return 1.0f;
		if (negativeHit && (!positiveHit || negativeGround > positiveGround + tolerance))
			return -1.0f;
		return 0;
	}
}
