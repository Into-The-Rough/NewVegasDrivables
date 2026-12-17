#pragma once
class TESObjectREFR;

namespace Drivables {
	struct Config;
}

//a ramming mount at a sprint shoves the hulls it runs into and unseats riders in the open
namespace Drivables::MountCharge {
	constexpr unsigned kMaxHulls = 4;
	//hulls are the refs the mount's controller touched this frame, speed in game units a second along forward
	void Strike(TESObjectREFR* mount, const UInt32* hulls, unsigned count, float speed, float forwardX, float forwardY,
		const Config& c);
}
