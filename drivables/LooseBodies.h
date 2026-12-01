#pragma once

class TESObjectREFR;

namespace Drivables::LooseBodies
{
	//main thread, the current session's probes: true when the struck body is batted aside
	bool SeeThrough(UInt8* body, TESObjectREFR* owner);
	//solver thread, no allocation, logging or game objects
	void NoteContact(const UInt8* hull, const UInt8* other, unsigned layer, const float* pointHavok);
	//main thread, once per session frame with the session's live hull body
	void Update(TESObjectREFR* vehicle, UInt8* hull, float speed, float dt);
	void Reset();
}
