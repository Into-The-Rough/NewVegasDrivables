#pragma once

#include <cmath>
#include <cstdint>

namespace Drivables::VehicleAddonRigPolicy
{
	enum Motion { Dynamic = 1, Sphere = 2, Box = 3, Keyframed = 4, Fixed = 5 };
	inline bool DynamicMass(unsigned motion, float massInverse)
	{
		return motion >= Dynamic && motion <= Box && std::isfinite(massInverse) && massInverse > 0;
	}
	inline bool RestorableMass(unsigned motion, float massInverse, bool hasSaved,
		unsigned savedMotion, float savedMassInverse)
	{
		if (motion == Keyframed || motion == Fixed)
			return hasSaved && DynamicMass(savedMotion, savedMassInverse);
		return DynamicMass(motion, massInverse);
	}
	inline bool Transform(const float* rotation, const float* translation, float scale)
	{
		if (!std::isfinite(scale) || scale <= 0) return false;
		for (unsigned i = 0; i < 3; ++i) if (!std::isfinite(translation[i])) return false;
		for (unsigned i = 0; i < 9; ++i) if (!std::isfinite(rotation[i])) return false;
		for (unsigned row = 0; row < 3; ++row) for (unsigned other = row; other < 3; ++other) {
			float dot = 0;
			for (unsigned col = 0; col < 3; ++col) dot += rotation[row * 3 + col] * rotation[other * 3 + col];
			if (std::fabs(dot - (row == other ? 1.0f : 0.0f)) > 0.01f) return false;
		}
		float determinant = rotation[0] * (rotation[4] * rotation[8] - rotation[5] * rotation[7])
			- rotation[1] * (rotation[3] * rotation[8] - rotation[5] * rotation[6])
			+ rotation[2] * (rotation[3] * rotation[7] - rotation[4] * rotation[6]);
		return std::fabs(determinant - 1.0f) <= 0.01f;
	}
	struct Scene
	{
		unsigned ref = 0, base = 0, epoch = 0;
		std::uint64_t registry = 0;
		std::uintptr_t root = 0, body = 0;
		bool operator==(const Scene& other) const
		{
			return ref == other.ref && base == other.base && epoch == other.epoch
				&& registry == other.registry && root == other.root && body == other.body;
		}
	};
	class Cache
	{
		static constexpr unsigned kSlots = 128;
		struct Entry { Scene scene; bool valid = false; };
		Entry entries[kSlots];
	public:
		bool Accepted(const Scene& scene) const
		{
			const auto& entry = entries[scene.ref % kSlots];
			return scene.ref && entry.valid && entry.scene == scene;
		}
		void Accept(const Scene& scene) { entries[scene.ref % kSlots] = {scene, true}; }
	};
}
