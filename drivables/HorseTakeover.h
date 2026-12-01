#pragma once
#include <cstdint>

class Actor;
class TESObjectREFR;
struct NiVector3;

namespace Drivables::HorseTakeover {
	struct Approval {
		uint32_t horse = 0, base = 0, owner = 0, rider = 0, world = 0, generation = 0;
		uintptr_t horseIdentity = 0, riderIdentity = 0;
		unsigned slot = ~0u;
	};

	Approval CaptureApproval(TESObjectREFR* horse);
	bool Authorize(const Approval& approval);
	bool Request(TESObjectREFR* horse, unsigned slot);
	bool Reserved(uint32_t horse);
	bool Waiting(uint32_t horse);
	bool Releasing(uint32_t horse, uint32_t rider);
	bool ReleasePosition(Actor* rider, NiVector3& position);
	void Released(uint32_t horse, uint32_t rider);
	bool WasReleased(uint32_t horse, uint32_t rider);
	void Update();
	void Reset();
}

namespace Drivables::HorseTakeoverAccess {
	bool Release(unsigned slot, uint32_t horse, uint32_t rider);
}
