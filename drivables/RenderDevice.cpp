#include "RenderDevice.h"
#include "../internal/netimmerse.h"

namespace Drivables
{
	void* GetRenderDevice()
	{
		NiDX9Renderer* renderer = NiDX9Renderer::GetSingleton();
		return renderer ? renderer->device : nullptr;
	}
}
