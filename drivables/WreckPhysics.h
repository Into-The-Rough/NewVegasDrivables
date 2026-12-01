#pragma once

class TESObjectREFR;

namespace Drivables::WreckPhysics
{
	struct Snapshot
	{
		float position[4] = {};
		float rotation[4] = {};
		float linear[4] = {};
		float angular[4] = {};
		bool valid = false;
	};

	Snapshot Capture(TESObjectREFR* vehicle);
	void Begin(TESObjectREFR* wreck, const Snapshot& snapshot);
	void Update(float dt);
	void Reset();
}
