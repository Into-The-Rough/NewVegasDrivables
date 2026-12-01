#pragma once

class NiAVObject;
struct NiVector3;

namespace Drivables::MotorcycleContact
{
	bool Support(NiAVObject* wheel, const NiVector3& normal, NiVector3& point);
	void Smoke(NiAVObject* root, const NiVector3* point, float buildup, bool active);
}
