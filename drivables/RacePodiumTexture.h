#pragma once

//the direct3d half of the podium capture, kept apart from the engine headers
namespace Drivables::RacePodiumTexture {
	//the surface the device is drawing to, held until Make
	void* Bound(void* device);
	//the surface's pixels as an opaque texture that outlives a device reset, null when it is not a drawn square of that size
	void* Make(void* device, void* surface, unsigned size, unsigned clear);
	void Free(void* texture);
}
