#pragma once

class Actor;

namespace Drivables::HorseTetherRest {
	void BeginHitch(UInt32 horseRefID);
	void Update(float dt);
	void UpdateHitched(Actor* horse, float dt);
	float StepRiding(UInt32 horseRefID, float dt);
	float DrainScale(UInt32 horseRefID);
	bool IsWellRested(UInt32 horseRefID);
	void NotifyMountOrUntether(UInt32 horseRefID, const char* horseName);
	void Forget(UInt32 horseRefID);
	void Reset();
}
