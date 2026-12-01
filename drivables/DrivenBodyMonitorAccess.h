#pragma once

class TESObjectREFR;
struct NiVector3;

namespace Drivables
{
	bool HkBisectPhantom(TESObjectREFR* vehicle, NiVector3* out, void** proxyOut);
	void HkBisectDump(const char* reason);
}
