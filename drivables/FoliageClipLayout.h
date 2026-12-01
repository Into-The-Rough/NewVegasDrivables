#pragma once

#include <cstddef>

namespace Drivables::FoliageClip
{
	using RenderFn=void(__thiscall*)(NiDX9Renderer*,NiGeometry*);
	struct RendererVtable {
		UInt8 pad00[0x1AC];
		RenderFn render[4];
	};
	struct RendererView {
		UInt8 pad00[0xA00];
		float viewProjection[16];
	};
	static_assert(offsetof(RendererVtable,render)==0x1AC);
	static_assert(offsetof(RendererView,viewProjection)==0xA00);
}
