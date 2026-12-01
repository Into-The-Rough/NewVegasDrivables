#pragma once

#include "dynamics/FoliageClipMask.h"

namespace Drivables::FoliageClip::DeviceApi
{
	using DrawFn=bool(*)(void*);
	bool Init();
	bool Render(const float* viewProjection, const float* origin, const FoliageClipMask::Box& box, DrawFn draw, void* context);
	void Unclipped(DrawFn draw, void* context);
	void ReadCounters(unsigned& draws, unsigned& skipped, unsigned& failures);
}
