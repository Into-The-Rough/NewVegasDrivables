#pragma once

class hkpRigidBody;
struct NiVector3;
struct ImDrawList;
struct ImVec2;
namespace Drivables::HordeBoundary
{
	void Begin(unsigned vehicle);
	void Reset();
	void Update(bool playing);
	bool AllowsSpawn(float x, float y, bool pickup=false);
	bool Apply(unsigned vehicle, hkpRigidBody* body, const NiVector3& position, float scale, float dt);
	void Draw(ImDrawList* draw, const ImVec2& display);
}
