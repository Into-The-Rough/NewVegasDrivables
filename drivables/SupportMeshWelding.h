#pragma once

class hkpRigidBody;
namespace Drivables {
	struct Config;
}

namespace Drivables::SupportMeshWelding
{
	bool InitHooks();
	void Bind(hkpRigidBody* body, const Config& cfg, bool supportRide);
	void Reset();
	void Update();
}
