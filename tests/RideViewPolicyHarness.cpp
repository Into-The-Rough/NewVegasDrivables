#include "../drivables/RideViewPolicy.h"
#include <cassert>
#include <cstdio>
using namespace Drivables::RideViewPolicy;

int main()
{
	State s;
	bool shared = true;
	auto step = [&](unsigned owner, bool down, unsigned now, Gesture expected) {
		assert(s.Update(owner, down, now, shared) == expected);
	};
	step(1, false, 0, Gesture::None);
	step(1, true, 10, Gesture::None);
	step(1, false, 100, Gesture::Camera);
	step(1, false, 101, Gesture::None);
	step(1, true, 200, Gesture::None);
	step(1, true, 899, Gesture::None);
	step(1, true, 900, Gesture::Recover);
	step(1, true, 2000, Gesture::None);
	step(1, false, 2200, Gesture::None);
	step(1, false, 2201, Gesture::None);
	//a stalled frame crossing the threshold on release must not become a camera tap.
	step(1, true, 2300, Gesture::None);
	step(1, false, 3000, Gesture::Recover);
	step(1, false, 3001, Gesture::None);
	//menus, disconnection, death and transitions all remove the input owner.
	for (unsigned i = 0; i < 4; ++i) {
		step(1, true, 3100, Gesture::None);
		step(0, false, 3200, Gesture::None);
		step(1, true, 3300, Gesture::None);
		step(1, true, 4300, Gesture::None);
		step(1, false, 4400, Gesture::None);
		step(1, true, 4500, Gesture::None);
		step(1, false, 4600, Gesture::Camera);
	}
	step(1, true, 4700, Gesture::None);
	step(2, true, 4800, Gesture::None);
	step(2, false, 4900, Gesture::None);
	step(2, true, 5000, Gesture::None);
	s.Cancel();
	step(2, false, 5100, Gesture::None);
	step(2, true, 0xffffff00u, Gesture::None);
	step(2, true, 0x1bbu, Gesture::None);
	step(2, true, 0x1bcu, Gesture::Recover);
	step(2, false, 0x1bdu, Gesture::None);
	//a view input nothing else uses switches as it goes down, holds and releases do nothing more
	shared = false;
	s = State();
	step(3, true, 0, Gesture::None);
	step(3, false, 10, Gesture::None);
	step(3, true, 20, Gesture::Camera);
	step(3, true, 30, Gesture::None);
	step(3, true, 2020, Gesture::None);
	step(3, true, 5000, Gesture::None);
	step(3, false, 5010, Gesture::None);
	step(3, true, 5020, Gesture::Camera);
	step(3, false, 5030, Gesture::None);
	step(3, true, 5040, Gesture::Camera);
	step(0, true, 5050, Gesture::None);
	step(3, true, 5060, Gesture::None);
	step(3, false, 5070, Gesture::None);
	step(3, true, 0xfffffff0u, Gesture::Camera);
	step(3, false, 0x10u, Gesture::None);
	//sharing that changes under a held input waits for a release before acting again
	step(3, true, 0x20u, Gesture::Camera);
	shared = true;
	step(3, true, 0x30u, Gesture::None);
	step(3, true, 0x400u, Gesture::None);
	step(3, false, 0x410u, Gesture::None);
	step(3, true, 0x420u, Gesture::None);
	step(3, false, 0x430u, Gesture::Camera);
	shared = false;
	step(3, false, 0x440u, Gesture::None);
	step(3, true, 0x450u, Gesture::Camera);
	puts("ride view: short taps, exact 700ms hold, one shot, late release, interruptions, owner changes, clock wrap, press when unshared PASS");
}
