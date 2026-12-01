#pragma once

#include <cmath>

//a body the driven hull bats aside instead of standing on or stopping against
namespace LooseBody
{
	enum Motion
	{
		kDynamic = 1,
		kSphere = 2,
		kBox = 3,
		kKeyframed = 4,
		kFixed = 5,
		kThinBox = 6
	};

	constexpr unsigned kLayerBiped = 8;
	constexpr unsigned kLayerDeadBiped = 29;
	constexpr unsigned kLayerCharController = 30;

	inline bool DynamicType(unsigned motion)
	{
		return motion == kDynamic || motion == kSphere || motion == kBox || motion == kThinBox;
	}

	inline bool Settled(unsigned motion)
	{
		return motion == kKeyframed || motion == kFixed;
	}

	inline float Mass(unsigned motion, float massInverse)
	{
		return DynamicType(motion) && std::isfinite(massInverse) && massInverse > 0
			? 1.0f / massInverse : 0;
	}

	//0 is immovable, a settled body keeps its dynamic motion as the saved motion
	inline float RealMass(unsigned motion, float massInverse, bool hasSaved,
		unsigned savedMotion, float savedMassInverse)
	{
		if (Settled(motion)) return hasSaved ? Mass(savedMotion, savedMassInverse) : 0;
		return Mass(motion, massInverse);
	}

	inline float Limit(float hullMassInverse, float ratio)
	{
		if (!std::isfinite(hullMassInverse) || hullMassInverse <= 0
			|| !std::isfinite(ratio) || ratio <= 0) return 0;
		return ratio / hullMassInverse;
	}

	//actor skeletons and capsules belong to the pedestrian path
	inline bool Eligible(unsigned layer)
	{
		return layer != kLayerBiped && layer != kLayerDeadBiped && layer != kLayerCharController;
	}

	inline bool Light(float realMass, float limit)
	{
		return std::isfinite(realMass) && realMass > 0 && std::isfinite(limit) && realMass < limit;
	}
}
