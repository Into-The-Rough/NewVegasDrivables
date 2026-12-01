#pragma once

#include <cstddef>

namespace Drivables
{
	struct VertexShaderView {
		UInt8 pad00[0x34];
		void* handle;
	};
	static_assert(offsetof(VertexShaderView,handle)==0x34);
}
