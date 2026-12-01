#pragma once
#include "dynamics/HoverBikeClearanceBounds.h"

class NiAVObject;

namespace Drivables::HoverBikeClearance
{
	//caller owns scene lifetime and proves the whole rendered subtree was updated
	bool ReadVisualSphere(const NiAVObject* root, HoverBikeClearanceBounds::Sphere& sphere);
}
