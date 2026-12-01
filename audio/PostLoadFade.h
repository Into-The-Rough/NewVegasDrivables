#pragma once

#include <cstdint>

namespace VehicleAudio
{
	struct PostLoadFade
	{
		static constexpr std::uint32_t kDurationMs = 500;
		static constexpr std::uint32_t kMaxStepMs = 33;
		std::uint32_t elapsed = 0;
		std::uint32_t previous = 0;
		bool clockStarted = false;
		float gain = 1.0f;

		void Begin(bool resume)
		{
			*this = PostLoadFade();
			if (resume) gain = 0;
		}

		void Pause() { clockStarted = false; }

		void Update(std::uint32_t now)
		{
			if (gain >= 1.0f) return;
			if (!clockStarted) {
				clockStarted = true;
				previous = now;
				return;
			}
			//loading stalls and paused time must not consume the envelope
			std::uint32_t step = now - previous;
			previous = now;
			if (step > kMaxStepMs) step = kMaxStepMs;
			elapsed += step;
			if (elapsed >= kDurationMs) {
				gain = 1.0f;
				return;
			}
			float t = float(elapsed) / float(kDurationMs);
			gain = t * t * (3.0f - 2.0f * t);
		}
	};
}

namespace Drivables { float PlayerLoadAudioGain(); }
