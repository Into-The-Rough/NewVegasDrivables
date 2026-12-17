#include "HorseHitLayer.h"
#include "HorseReactionAnimation.h"
#include "HorseReactionClips.h"
#include "dynamics/HorseHitDirection.h"
#include <cmath>

namespace Drivables::HorseHitLayer {
	namespace Animation = HorseReactionAnimation;
	static_assert(Animation::HitBackRight - Animation::HitFrontLeft + 1 == HorseHitDirection::kDirectionCount,
		"flinch clips differ from the hit directions");

	static Animation::Clip ClipFor(unsigned direction)
	{
		return static_cast<Animation::Clip>(Animation::HitFrontLeft + direction);
	}

	bool Begin(unsigned horseID, unsigned direction, float phase)
	{
		if (direction >= HorseHitDirection::kDirectionCount || !std::isfinite(phase)) return false;
		const auto& clip = *HorseReactionClips::Get(ClipFor(direction));
		//a remainder too short to fade out stays with the clip already playing
		if (phase < 0 || phase >= clip.nominalDuration - clip.releaseEase) return false;
		return Animation::StartAt(horseID, ClipFor(direction), phase);
	}

	bool Playing(unsigned horseID)
	{
		return Animation::Progress(horseID, Animation::Body) >= 0;
	}

	void Stop(unsigned horseID, unsigned direction)
	{
		if (direction < HorseHitDirection::kDirectionCount) Animation::StopClip(horseID, ClipFor(direction));
	}
}
