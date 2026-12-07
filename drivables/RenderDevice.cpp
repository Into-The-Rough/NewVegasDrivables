#include "RenderDevice.h"
#include "../internal/netimmerse.h"

namespace Drivables
{
	void* GetRenderDevice()
	{
		NiDX9Renderer* renderer = NiDX9Renderer::GetSingleton();
		return renderer ? renderer->device : nullptr;
	}

	bool RenderDeviceEx()
	{
		//0x126F0D0 = set by 0xE69460 once Direct3DCreate9Ex succeeds
		return *(bool*)0x126F0D0;
	}
}
