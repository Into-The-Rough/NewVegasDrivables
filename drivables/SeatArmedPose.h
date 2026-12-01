#pragma once

#include <cstdint>

class Actor;
struct AnimData;
class NiNode;
class NiControllerManager;
class NiControllerSequence;

//a seated body's seat parts, built by tools/build_seat_armed_clips.py from its seat clip and laid over everything the
//engine plays: the body held seated while it is shown, the arms while its gun is away, so the engine's own idle coming
//and going never shows
namespace Drivables::SeatArmedPose {
	//above every male clip on the seat's bones and arms (95 at most, 2haattackrightis on the head), a block priority is
	//a signed char
	constexpr uint8_t kSeatPriority = 99;
	//s the arms take to come and to go, and the seat parts to leave a body stepping out of its seat
	constexpr float kEaseIn = 0.3f, kEaseOut = 0.4f, kReleaseEase = 0.2f;
	//s a part may stray from the clock it follows before it is set back on it
	constexpr float kPhaseSlack = 0.05f;

	enum class Part : uint8_t {
		Seat,
		Arms
	};

	inline const char* Name(Part part) { return part == Part::Seat ? "Seat" : "Arms"; }

	struct Wanted {
		bool seat = false, arms = false;
	};

	//shown is the body held in its seat, gun its gun wanted or out
	inline Wanted Want(bool shown, bool gun) { return {shown, shown && !gun}; }

	enum class Change : uint8_t {
		None,
		Laid,
		Lifted,
		NoPair
	};

	struct Layer {
		Actor* actor = nullptr;
		AnimData* data = nullptr;
		NiNode* root = nullptr;
		NiControllerManager* manager = nullptr;
		int32_t clip = -1;
		bool laid = false;
		bool fading = false;
		bool noPair = false;
	};

	//per frame for a living seated body. a part laid this frame starts on seed's phase, a laid one is kept on follow's,
	//either may be null. clip names the part's kf
	Change Update(Layer& layer, Actor* actor, uint32_t idleFormID, Part part, bool want, float easeIn, float easeOut,
		NiControllerSequence* seed, NiControllerSequence* follow, const char*& clip);
	//the part's sequence while it is laid on this actor's animation and not fading, else null
	NiControllerSequence* Playing(const Layer& layer, Actor* actor);
	//the part leaves at once for ease 0, an actor whose animation is no longer the one it was laid on is left alone
	void Drop(Layer& layer, Actor* actor, float ease);
}
