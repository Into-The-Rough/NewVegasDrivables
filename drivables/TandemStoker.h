#pragma once

class NiNode;
class TESObjectREFR;

namespace Drivables {
	struct Config;
}

//the companion on a tandem's pedalling seat, posed on its seat copy once the copy's clip has run each frame:
//feet on the stoker pedals as the second crank turns, fists closed on the stoker grips
namespace Drivables::TandemStoker {
	void Present(NiNode* seatRoot, TESObjectREFR* vehicle, const Config& cfg);
}
