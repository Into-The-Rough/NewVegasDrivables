#pragma once

class Actor;
class NiNode;
class NiControllerSequence;
class BSAnimGroupSequence;
struct AnimData;
struct NiVector3;

namespace Drivables::SeatClone {
	struct Visual {
		NiNode* seatRoot = nullptr;
		NiControllerSequence* sequence = nullptr;
		float worldScale = 1;
		float time = 0;
		UInt32 updateFrame = 0;
		bool humanoid = false;
		bool advanceLogged = false;
	};

	bool Build(Visual& visual, Actor* actor, NiNode* frame, const char* sequenceName,
		const NiVector3& seatLocal, float seatYawOffset, bool fitShort = false);
	bool Attach(Visual& visual, NiNode* frame, UInt32 refID, bool fitShort = false);
	void Advance(Visual& visual);
	void Release(Visual& visual);
	bool Visible(const Visual& visual);
	bool ManagerBlending(AnimData* animData);
	BSAnimGroupSequence* HoverSequence(AnimData* animData);
}
