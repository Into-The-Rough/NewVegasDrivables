#pragma once

#include <cmath>
#include <cstdint>

namespace GrassMask
{
	constexpr unsigned kCapacity = 16;
	constexpr float kRange = 2500.0f;
	constexpr float kHiddenScale = -65536.0f;
	struct Profile {
		std::uint32_t low;
		const char* name;
		float minimum[3], maximum[3];
	};
	struct Volume {
		float inverse[3][4];
		float minimum[3], maximum[3];
		float worldMinimum[3], worldMaximum[3];
	};
	inline bool Contains(const Volume& volume, const float* world)
	{
		for (unsigned a=0;a<3;++a)
			if (!std::isfinite(world[a]) || world[a]<volume.worldMinimum[a] || world[a]>volume.worldMaximum[a]) return false;
		for (unsigned a=0;a<3;++a) {
			const float* plane=volume.inverse[a];
			float local=world[0]*plane[0]+world[1]*plane[1]+world[2]*plane[2]+plane[3];
			if (!std::isfinite(local) || local<volume.minimum[a] || local>volume.maximum[a]) return false;
		}
		return true;
	}
}
