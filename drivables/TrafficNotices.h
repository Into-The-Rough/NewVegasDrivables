#pragma once

class TESObjectREFR;
struct NiVector3;

namespace Drivables::TrafficNotices
{
	void Configure(bool enabled);
	void Spawned(const NiVector3& at, TESObjectREFR* vehicle, TESObjectREFR* rider);
	void Ended(TESObjectREFR* vehicle, TESObjectREFR* rider, const char* outcome);
	//journey events, with the distance and bearing of the place they happened
	void Journey(const NiVector3& at, const char* text);
}
