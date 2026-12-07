#pragma once

namespace Drivables
{
	void* GetRenderDevice();
	//the engine makes a d3d9ex device for full screen on several monitors at a resolution off the desktop's, which refuses the managed pool
	bool RenderDeviceEx();
}
