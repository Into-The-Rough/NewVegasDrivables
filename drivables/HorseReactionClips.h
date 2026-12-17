#pragma once
#include "HorseReactionAnimation.h"
#include <cstring>

namespace Drivables::HorseReactionClips
{
	using HorseReactionAnimation::Clip;
	using HorseReactionAnimation::Lane;

	enum class Target { Horse, Rider };
	enum class DurationRule { Exact, LegacyGaitRange };
	enum class Cycle { Loop, Clamp };
	enum class Clock { Own, RiderIdle, Paired };
	enum class Side { Unspecified, Left, Right };

	struct Descriptor {
		const char* name;
		Target target;
		Lane lane;
		const char* const* bones;
		unsigned count;
		float nominalDuration;
		DurationRule durationRule;
		Cycle cycle;
		char priority;
		Clock clock;
		Side side;
		//markers describe existing callers; playback does not dispatch them.
		float cue, contact, completion;
		float enterEase, releaseEase, interruptedEase;
		float activeSeconds, baseDurationTolerance;
		const char* directory = "reactions";
		bool interrupts = false;
	};

	namespace Detail
	{
		inline constexpr const char* kHead[] = { "Bip01 Ear L", "Bip01 Ear R", "Bip01 Neck2", "Bip01 Head" };
		inline constexpr const char* kEars[] = { "Bip01 Ear L", "Bip01 Ear R" };
		inline constexpr const char* kTail[] = { "Bip01 Tail01", "Bip01 Tail02", "Bip01 Tail03", "Bip01 Tail04", "Bip01 Tail05" };
		inline constexpr const char* kHand[] = { "Bip01 R Hand" };
		//spine, pelvis and spine0 carry the legs, saddle and root height, they stay with the gait
		inline constexpr const char* kFlinch[] = {"Bip01 Neck", "Bip01 Neck1", "Bip01 Neck2", "Bip01 Head",
			"Bip01 Ear L", "Bip01 Ear R", "Bip01 Jaw", "Bip01 Tail01", "Bip01 Tail02", "Bip01 Tail03",
			"Bip01 Tail04", "Bip01 Tail05"};

		template<unsigned N>
		constexpr Descriptor Horse(const char* name, Lane lane, const char* const (&bones)[N], float seconds, float cue)
		{
			return { name, Target::Horse, lane, bones, N, seconds, DurationRule::Exact,
				Cycle::Clamp, 98, Clock::Own, Side::Unspecified, cue, -1, seconds,
				.45f, .65f, .2f, 0, 0 };
		}
		constexpr Descriptor Rider(const char* name, float seconds)
		{
			return { name, Target::Rider, HorseReactionAnimation::Gesture, kHand, 1, seconds,
				DurationRule::LegacyGaitRange, Cycle::Loop, 98, Clock::RiderIdle, Side::Unspecified,
				-1, 1, 2.2f, .45f, .65f, .2f, 2.35f, .001f };
		}
		constexpr Descriptor Social(const char* name, float seconds, Side side)
		{
			auto result = Horse(name, HorseReactionAnimation::Head, kHead, seconds, .45f);
			result.side = side;
			result.directory = "affinity";
			return result;
		}
		constexpr Descriptor Whistle()
		{
			auto result = Horse("WhistleEars", HorseReactionAnimation::Head, kEars, 3, -1);
			result.directory = "affinity";
			return result;
		}
		constexpr Descriptor Reciprocal(const char* name, Side side)
		{
			auto result = Social(name, 3.6f, side);
			result.clock = Clock::Paired;
			result.cue = result.contact = 1.2f;
			result.enterEase = .25f;
			result.releaseEase = .25f;
			result.interruptedEase = .8f;
			return result;
		}
		constexpr Descriptor MountedCare(const char* name)
		{
			auto result = Horse(name, HorseReactionAnimation::Head, kEars, 3, .12f);
			result.directory = "affinity";
			return result;
		}
		constexpr Descriptor Spook(const char* name, Side side)
		{
			auto result = Horse(name, HorseReactionAnimation::Head, kHead, 1.f, .12f);
			result.enterEase = .10f;
			result.releaseEase = .25f;
			result.side = side;
			return result;
		}
		constexpr Descriptor Hit(const char* name, float seconds)
		{
			auto result = Horse(name, HorseReactionAnimation::Body, kFlinch, seconds, -1);
			//full before the gait bank's shortest fade (HorseMotion kEase) drops its tier from under it
			result.enterEase = .1f;
			result.releaseEase = .5f;
			result.directory = "hits";
			result.interrupts = true;
			return result;
		}

		inline constexpr Descriptor kClips[] = {
			Horse("CareStill", HorseReactionAnimation::Head, kHead, 3, .12f),
			Horse("CareRide", HorseReactionAnimation::Head, kEars, 3, .12f),
			Horse("Greeting", HorseReactionAnimation::Head, kHead, 3, .12f),
			Horse("AlarmStill", HorseReactionAnimation::Head, kHead, 3, .12f),
			Horse("AlarmRide", HorseReactionAnimation::Head, kEars, 3, .12f),
			Horse("RecoveryStill", HorseReactionAnimation::Head, kHead, 3, .12f),
			Horse("RecoveryRide", HorseReactionAnimation::Head, kEars, 3, .12f),
			Horse("Tail", HorseReactionAnimation::Dropping, kTail, 4, 1.8f),
			Rider("CalmIdle", 3.3333332538604736f),
			Rider("CalmWalk", 1.0666667222976685f),
			Rider("CalmWalkBack", 1.0666667222976685f),
			Rider("CalmWalkLeft", 1.0666667222976685f),
			Rider("CalmWalkRight", 1.0666667222976685f),
			Rider("CalmTrot", .800000011920929f),
			Rider("CalmTrotLeft", .800000011920929f),
			Rider("CalmTrotRight", .800000011920929f),
			Rider("CalmGallop", .6000000238418579f),
			Rider("CalmGallopLeft", .6000000238418579f),
			Rider("CalmGallopRight", .6000000238418579f),
			Rider("CalmSprint", .5333333611488342f),
			Rider("CalmSprintLeft", .5333333611488342f),
			Rider("CalmSprintRight", .5333333611488342f),
			Rider("CalmCanter", .6666666865348816f),
			Rider("CalmCanterLeft", .6666666865348816f),
			Rider("CalmCanterRight", .6666666865348816f),
			Social("Attend_L", 2.2f, Side::Left),
			Social("Attend_R", 2.2f, Side::Right),
			Social("Return_L", 3.2f, Side::Left),
			Social("Return_R", 3.2f, Side::Right),
			Whistle(),
			Reciprocal("CareAccept_L", Side::Left),
			Reciprocal("CareAccept_R", Side::Right),
			Reciprocal("CareEnjoy_L", Side::Left),
			Reciprocal("CareEnjoy_R", Side::Right),
			MountedCare("MountedAttend"),
			MountedCare("MountedRelax"),
			Hit("HitFrontLeft", 1.7333333492279053f),
			Hit("HitFrontRight", 1.7333333492279053f),
			Hit("HitLeft", 2.1666667461395264f),
			Hit("HitRight", 2.1666667461395264f),
			Hit("HitBackLeft", 1.4333332777023315f),
			Hit("HitBackRight", 1.4333332777023315f),
			Spook("SpookFront", Side::Unspecified),
			Spook("SpookLeft", Side::Left),
			Spook("SpookRight", Side::Right)};
		static_assert(sizeof(kClips) / sizeof(*kClips) == HorseReactionAnimation::Count);
	}

	inline constexpr const Descriptor* Get(Clip clip)
	{
		return clip < HorseReactionAnimation::Count ? &Detail::kClips[clip] : nullptr;
	}
	inline bool Allows(const Descriptor& descriptor, const char* bone)
	{
		if (!bone) return false;
		for (unsigned i = 0; i < descriptor.count; ++i)
			if (!std::strcmp(bone, descriptor.bones[i])) return true;
		return false;
	}
	inline bool Overlaps(const Descriptor& one, const Descriptor& other)
	{
		for (unsigned i = 0; i < one.count; ++i)
			if (Allows(other, one.bones[i])) return true;
		return false;
	}
	inline constexpr bool ValidDuration(const Descriptor& descriptor, float seconds)
	{
		//nominal gait lengths do not narrow the existing source acceptance range.
		return descriptor.durationRule == DurationRule::LegacyGaitRange
			? seconds > 0 && seconds <= 3.4f : seconds == descriptor.nominalDuration;
	}
}
