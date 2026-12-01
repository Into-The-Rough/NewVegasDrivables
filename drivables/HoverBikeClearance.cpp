#include "drivables/HoverBikeClearance.h"

namespace Drivables::HoverBikeClearance
{
	bool ReadVisualSphere(const NiAVObject* root, HoverBikeClearanceBounds::Sphere& sphere)
	{
		sphere = {};
		if (!root || !root->m_kWorldBound) return false;
		//0xa5e2d0 aggregates child world spheres; 0xa80710 includes skinned bounds
		const NiBound& bound = *root->m_kWorldBound;
		HoverBikeClearanceBounds::Sphere sample = {
			{bound.center.x, bound.center.y, bound.center.z}, bound.radius
		};
		if (!HoverBikeClearanceBounds::ValidSphere(sample)) return false;
		sphere = sample;
		return true;
	}
}
