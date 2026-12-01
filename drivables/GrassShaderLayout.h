#pragma once

#include <cstddef>
#include "drivables/VertexShaderLayout.h"

namespace Drivables::GrassShield
{
	struct TallGrassView {
		UInt8 pad00[0x128];
		VertexShaderView* shaders[24];
		void* pixelShaders[7];
		NiVector4* instances;
		void* instanceEntry;
		UInt16 capacity;
	};
	static_assert(offsetof(TallGrassView,shaders)==0x128);
	static_assert(offsetof(TallGrassView,instances)==0x1A4);
	static_assert(offsetof(TallGrassView,capacity)==0x1AC);
	struct GrassInstanceView {
		NiGeometry* geometry;
		void* boundNode;
		void* cachedGeometry;
		void* property;
		UInt16 capacity, count;
		const NiVector4* source;
	};
	static_assert(offsetof(GrassInstanceView,capacity)==0x10);
	static_assert(offsetof(GrassInstanceView,count)==0x12);
	static_assert(offsetof(GrassInstanceView,source)==0x14);
	struct GrassPropertyView {
		UInt8 pad00[0x7C];
		GrassInstanceView* instance;
	};
	static_assert(offsetof(GrassPropertyView,instance)==0x7C);
}
