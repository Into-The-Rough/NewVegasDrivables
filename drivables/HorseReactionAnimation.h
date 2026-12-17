#pragma once

namespace Drivables::HorseReactionAnimation
{
	enum Clip : unsigned { CareStill, CareRide, Greeting, AlarmStill, AlarmRide,
		RecoveryStill, RecoveryRide, Tail, CalmRider, AttendLeft = CalmRider + 17,
		AttendRight, ReturnLeft, ReturnRight, WhistleEars,
		CareAcceptLeft, CareAcceptRight, CareEnjoyLeft, CareEnjoyRight,
		MountedAttend,
		MountedRelax,
		HitFrontLeft,
		HitFrontRight,
		HitLeft,
		HitRight,
		HitBackLeft,
		HitBackRight,
		SpookFront,
		SpookLeft,
		SpookRight,
		Count
	};
	enum Lane : unsigned {
		Head,
		Dropping,
		Gesture,
		Body
	};
	bool Start(unsigned actorID, Clip clip);
	bool StartAt(unsigned actorID, Clip clip, float phase);
	bool StartPaired(unsigned actorID, Clip clip, float phase, float frequency);
	bool FollowPaired(unsigned actorID, Clip clip, float phase, float frequency);
	float Progress(unsigned actorID, Lane lane);
	bool Playing(unsigned actorID, Clip clip);
	void StopClip(unsigned actorID, Clip clip, float ease = .2f);
	void Stop(unsigned actorID, Lane lane, float ease = .65f);
	void Update();
	void Reset();
}
