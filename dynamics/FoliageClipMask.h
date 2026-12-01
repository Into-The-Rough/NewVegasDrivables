#pragma once

#include "dynamics/GrassMask.h"

namespace FoliageClipMask
{
	constexpr unsigned kPlanes=6;
	struct Box { float planes[kPlanes][4]{}; };
	inline Box MakeBox(const GrassMask::Volume& volume)
	{
		Box box;
		for (unsigned a=0;a<3;++a) {
			for (unsigned j=0;j<4;++j) {
				box.planes[2*a][j]=volume.inverse[a][j];
				box.planes[2*a+1][j]=-volume.inverse[a][j];
			}
			box.planes[2*a][3]-=volume.minimum[a];
			box.planes[2*a+1][3]+=volume.maximum[a];
		}
		return box;
	}
	inline bool Intersects(const GrassMask::Volume& volume, const float* centre, float radius)
	{
		if (!std::isfinite(radius) || radius<=0) return false;
		for (unsigned a=0;a<3;++a) {
			if (!std::isfinite(centre[a]) || centre[a]+radius<volume.worldMinimum[a]
				|| centre[a]-radius>volume.worldMaximum[a]) return false;
			const auto& row=volume.inverse[a];
			float p=row[0]*centre[0]+row[1]*centre[1]+row[2]*centre[2]+row[3];
			float r=radius*std::sqrt(row[0]*row[0]+row[1]*row[1]+row[2]*row[2]);
			if (p+r<volume.minimum[a] || p-r>volume.maximum[a]) return false;
		}
		return true;
	}
}
