#pragma once

class TESObjectREFR;
struct NiVector3;

namespace Drivables
{
	void TraceCameraPositionWrite(const char* kind, TESObjectREFR* ref,
		const NiVector3& target, UInt32 caller);
}
