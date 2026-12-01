#pragma once

#include <cmath>

namespace SkidMarks
{
	struct Point
	{
		float x = 0;
		float y = 0;
		float z = 0;
	};

	struct Segment
	{
		Point start;
		Point end;
		float length = 0;
		float intensity = 0;
		bool stamp = false;
	};

	struct Track
	{
		Point last;
		bool active = false;
		unsigned char quadrant = 0;
		unsigned char kind = 0;
		float laid = 0;
		float peak = 0;
	};

	enum MarkKind : unsigned char
	{
		kNoMark = 0,
		kRubber = 1,
		kChurn = 2
	};

	enum Variant : unsigned char
	{
		kSharp = 0,
		kBroken = 1,
		kSmear = 2,
		kLight = 3
	};

	inline void Reset(Track* tracks, int count)
	{
		for (int i = 0; i < count; i++) tracks[i] = Track();
	}

	inline MarkKind SelectMarkKind(bool surfaceResolved, bool water, bool loose,
		unsigned char surface)
	{
		if (!surfaceResolved || water) return kNoMark;
		if (loose) return kChurn;
		return surface == 0 ? kNoMark : kRubber;
	}

	//scrub speed the patch would need at full grip to lay this much heat, metres per second
	inline float Intensity(float slipPower, float capacity, float fullScrubSpeed)
	{
		if (!std::isfinite(slipPower) || !std::isfinite(capacity) || capacity <= 0
			|| fullScrubSpeed <= 0) return 0;
		float scrub = slipPower / capacity / fullScrubSpeed;
		if (!(scrub > 0)) return 0;
		return scrub < 1.0f ? scrub : 1.0f;
	}

	inline float Shade(float light, float dark, float intensity)
	{
		return light + (dark - light) * intensity;
	}

	inline bool Advance(Track& track, const Point& point, bool marking, MarkKind kind,
		bool mayEmit, float minDistance, float maxGap, float intensity, float dt,
		float dwell, Segment& segment)
	{
		if (!marking || kind == kNoMark || !std::isfinite(point.x) || !std::isfinite(point.y)
			|| !std::isfinite(point.z)) {
			track = Track();
			return false;
		}
		if (track.active && track.kind != kind) track = Track();
		if (!track.active) {
			track.last = point;
			track.active = true;
			track.kind = kind;
			track.laid = 0;
			track.peak = intensity;
			return false;
		}
		if (intensity > track.peak) track.peak = intensity;
		if (dt > 0 && std::isfinite(dt)) track.laid += intensity * dt;
		float dx = point.x - track.last.x;
		float dy = point.y - track.last.y;
		float distance = std::sqrt(dx * dx + dy * dy);
		if (!std::isfinite(distance) || distance > maxGap) {
			track.last = point;
			track.laid = 0;
			track.peak = intensity;
			return false;
		}
		if (!mayEmit) return false;
		if (distance >= minDistance) {
			segment.start = track.last;
			segment.end = point;
			segment.length = distance;
			segment.intensity = track.peak;
			segment.stamp = false;
			track.last = point;
			track.laid = 0;
			track.peak = intensity;
			return true;
		}
		if (dwell <= 0 || track.laid < dwell) return false;
		segment.start = point;
		segment.end = point;
		segment.length = 0;
		segment.intensity = track.peak;
		segment.stamp = true;
		track.laid = 0;
		track.peak = intensity;
		return true;
	}

	inline float Rotation(const Segment& segment)
	{
		float dx = segment.end.x - segment.start.x;
		float dy = segment.end.y - segment.start.y;
		return std::atan2(dy, dx);
	}

	inline float RotationInFrame(float widthComponent, float heightComponent)
	{
		return std::atan2(widthComponent, -heightComponent);
	}

	inline unsigned char SelectVariant(bool singleTrack, bool motorcycle,
		float slipLong, float slipLat, unsigned int sequence)
	{
		if (singleTrack && !motorcycle) return kLight;
		if (slipLat > 0.14f && slipLat > slipLong * 0.75f) return kSmear;
		return sequence & 1 ? kBroken : kSharp;
	}
}
