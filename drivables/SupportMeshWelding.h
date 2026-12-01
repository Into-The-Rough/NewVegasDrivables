#pragma once

class hkpRigidBody;

namespace Drivables::SupportMeshWelding
{
	bool InitHooks();
	void Bind(hkpRigidBody* body, bool terrain = false);
	void Reset();
	void Update();
}
