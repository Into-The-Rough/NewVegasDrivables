#pragma once

#include "dynamics/FoliageClipMask.h"

namespace FoliageCabin
{
	//old rusty root coordinates: floor, inner door lines and the tapered window/roof opening
	inline constexpr GrassMask::Profile kOldRusty{0x000AF3,"old_rusty_cabin",{-122,-57,26},{65,57,124}};
	inline constexpr float kRoofMinimum[2]={-100,-47}, kRoofMaximum[2]={28,47};

	inline FoliageClipMask::Box MakeBox(const GrassMask::Volume& volume)
	{
		auto box=FoliageClipMask::MakeBox(volume);
		float height=volume.maximum[2]-volume.minimum[2];
		for (unsigned axis=0;axis<2;++axis) {
			float slopes[2]={(kRoofMinimum[axis]-volume.minimum[axis])/height,
				(volume.maximum[axis]-kRoofMaximum[axis])/height};
			for (unsigned side=0;side<2;++side) {
				auto& plane=box.planes[2*axis+side];
				for (unsigned j=0;j<4;++j) plane[j]-=slopes[side]*volume.inverse[2][j];
				plane[3]+=slopes[side]*volume.minimum[2];
			}
		}
		return box;
	}
}
