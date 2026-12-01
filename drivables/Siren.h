#pragma once

namespace Drivables::Siren
{
	bool Toggle(TESObjectREFR* vehicle, const char* loopPath, float loopDb);
	void Update(TESObjectREFR* vehicle, float dt);
	void Release();
	void Reset();
}
