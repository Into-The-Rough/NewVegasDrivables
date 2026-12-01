#pragma once

class TESObjectREFR;
struct NiVector3;

//travelling rounds that meet a hull follow the same opening rule as instant shots
namespace Drivables::TravellingShots {
	void InitHooks(UInt32 mainThreadId);
	//main thread, before the ai threads start: the hulls a ride drives this frame
	void Refresh();
	//any thread, after the missile impact call accepted a hit
	void NoteImpact(void* projectile, TESObjectREFR* ref, const NiVector3* position, const NiVector3* normal,
		const void* collidable, UInt32 key, UInt32 material, UInt32 hitModeBefore);
}
