#pragma once

class TESObjectREFR;
class TESForm;
class NiAVObject;

namespace Drivables::LiveryParts
{
	//called before a part is placed, the engine gives the first ref of an unpinned model the cached model itself
	void Prepare(TESForm* partBase);
	//a part shot off a liveried car takes the car's texture swaps, matched by shape name
	void Apply(TESObjectREFR* part, TESObjectREFR* vehicle);
	//the swaps a vehicle form carries, laid onto any model that uses its shape names
	unsigned ApplyModel(TESForm* vehicleBase, NiAVObject* root, const char* why);
	//a part whose model was not loaded yet at spawn is retried for a few frames
	void Update(float dt);
}
