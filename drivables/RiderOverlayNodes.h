#pragma once

class NiNode;

namespace Drivables::RiderOverlayNodes {
	constexpr UInt32 kCameraNodeCount = 3;
	UInt32 Neutralize(NiNode* pivot);
	UInt32 NeutralizeCamera(NiNode* root, NiNode** dirtyRoots = nullptr, UInt32 maxDirtyRoots = 0);
}
