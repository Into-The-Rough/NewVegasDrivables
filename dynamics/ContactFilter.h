#pragma once

//the vehicle hull is a real dynamic body, and a living actor drags its skeleton colliders
//through the world keyframed to the animation. keyframed means infinite mass to the solver,
//so those contacts bulldoze the hull no matter what the hull weighs. the character proxy
//path cannot cause this: it zeroes its impulse above fMoveLimitMass, default 95
namespace ContactFilter
{
	constexpr unsigned kLayerBiped = 8;
	constexpr unsigned kLayerDeadBiped = 29;

	constexpr unsigned kMotionDynamic = 1;
	constexpr unsigned kMotionKeyframed = 4;
	constexpr unsigned kMotionFixed = 5;

	enum Mode
	{
		kOff = 0,
		kKeyframedBiped = 1,
		kAllBiped = 2,
	};

	struct Side
	{
		unsigned layer = 0;
		unsigned motionType = 0;
		bool ours = false;
	};

	inline bool Reject(const Side& a, const Side& b, unsigned mode)
	{
		if (mode == kOff) return false;
		if (a.ours == b.ours) return false;
		const Side& other = a.ours ? b : a;
		if (other.layer != kLayerBiped) return false;
		if (mode == kAllBiped) return true;
		return other.motionType == kMotionKeyframed || other.motionType == kMotionFixed;
	}
}
