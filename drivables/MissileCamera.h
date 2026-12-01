#pragma once

struct NiVector3;
namespace ShipWeapons { struct Shot; }

namespace MissileCamera
{
	void OnLaunch(UInt32 sourceID, ShipWeapons::Shot shot, float chance);
	void Update(UInt32 sourceID, float dt, bool allowed);
	void Reset(const char* reason);
	bool Active();
	bool View(NiVector3& position, NiVector3& target, float& blend);
}
