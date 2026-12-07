#pragma once

struct NVSECommandTableInterface;

namespace Drivables::HolsterPhysicsCompat {
	void InitHooks(NVSECommandTableInterface* commands);
}
