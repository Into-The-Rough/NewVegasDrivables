#pragma once

#include <cmath>
#include "../dynamics/CarDoorSamples.h"
#include "GeneratedDoorProfiles.h"

namespace Drivables
{
	void ApplyCarTransitionDoorPose();

	namespace DoorAnimation
	{
		constexpr float kOpenAngle = 1.134464f;
		constexpr unsigned kFrontLeft = 1;
		constexpr unsigned kFrontRight = 2;
		constexpr unsigned kBothFront = kFrontLeft | kFrontRight;
		constexpr unsigned kRearLeft = 4, kRearRight = 8;
		constexpr unsigned kBothRear = kRearLeft | kRearRight;

		inline unsigned SeatDoor(const GeneratedDoorProfiles::Profile& profile, float forward, float lateral)
		{
			if (!std::isfinite(forward) || !std::isfinite(lateral)) return 0;
			unsigned front = lateral >= 0 ? 0 : 1, rear = front + 2;
			if (profile.presentMask & (1u << rear)) {
				const auto& f = profile.side[front];
				const auto& r = profile.side[rear];
				if (!(profile.presentMask & (1u << front)) || std::fabs(forward - (r.minimum[0] + r.maximum[0]) * .5f)
					< std::fabs(forward - (f.minimum[0] + f.maximum[0]) * .5f)) return 1u << rear;
			}
			return profile.presentMask & (1u << front);
		}

		//each door side on its own, so doors posed one at a time in a frame keep their own swing
		struct Closure
		{
			unsigned opened = 0;
			//sides is what this pose moves, present what the ride still has, a side shut from open is returned once
			unsigned Update(float fraction, unsigned sides, unsigned present)
			{
				opened &= present;
				sides &= present;
				if (!std::isfinite(fraction)) return 0;
				if (fraction >= 0.2f) opened |= sides;
				if (fraction > 0.02f) return 0;
				unsigned closed = opened & sides;
				opened &= ~sides;
				return closed;
			}
		};

		inline float Smooth(float value)
		{
			if (value <= 0) return 0;
			if (value >= 1) return 1;
			return value * value * (3.0f - 2.0f * value);
		}

		inline float OpenFraction(float elapsed, float duration)
		{
			if (elapsed <= 0 || duration <= 0) return 0;
			float progress = elapsed / duration;
			if (progress < 0.34f) return Smooth(progress / 0.34f);
			if (progress < 0.56f) return 1;
			if (progress < 0.94f) return Smooth((0.94f - progress) / 0.38f);
			return 0;
		}

		inline float ClipOpenFraction(float sampledTime, bool mount)
		{
			const auto& samples = mount ? CarDoorSamples::kGetIn : CarDoorSamples::kGetOut;
			constexpr unsigned count = sizeof(CarDoorSamples::kGetIn) / sizeof(float);
			static_assert(sizeof(CarDoorSamples::kGetIn) == sizeof(CarDoorSamples::kGetOut));
			if (!std::isfinite(sampledTime) || sampledTime <= 0) return 0;
			float frame = sampledTime * CarDoorSamples::kFramesPerSecond;
			if (frame >= count - 1) return samples[count - 1];
			unsigned index = (unsigned)frame;
			float fraction = frame - index;
			return samples[index] + (samples[index + 1] - samples[index]) * fraction;
		}

		inline unsigned NearestDoor(float relativeX, float relativeY, float heading)
		{
			float leftSideDot = -std::cos(heading) * relativeX
				+ std::sin(heading) * relativeY;
			return leftSideDot >= 0 ? kFrontLeft : kFrontRight;
		}

		inline float LocalAngle(float openFraction, bool left)
		{
			if (openFraction <= 0) return 0;
			float angle = openFraction >= 1 ? kOpenAngle : kOpenAngle * openFraction;
			return left ? -angle : angle;
		}
	}
}
