#pragma once

#include <d3d9.h>
#include "RenderDevice.h"

//the pool and usage the engine picks for a lockable texture, default and dynamic on d3d9ex
namespace Drivables {
	inline D3DPOOL TexturePool() { return RenderDeviceEx() ? D3DPOOL_DEFAULT : D3DPOOL_MANAGED; }

	inline DWORD TextureUsage() { return RenderDeviceEx() ? D3DUSAGE_DYNAMIC : 0; }
}
