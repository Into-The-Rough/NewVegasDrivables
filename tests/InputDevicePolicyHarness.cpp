#include "../drivables/InputDevicePolicy.h"
#include <cassert>
#include <cstdio>

using namespace Drivables::InputDevicePolicy;

int main()
{
	State state;
	uint8_t keys[256] = {}, mouse[8] = {};
	Pad pad;
	auto update = [&](int x = 0, int y = 0, int wheel = 0, bool connected = true) {
		Update(state, keys, mouse, x, y, wheel, pad, connected);
	};
	pad.rightX = 16000;
	update();
	assert(state.usingPad);
	update(2);
	assert(!state.usingPad);
	update();
	assert(!state.usingPad);
	pad.rightX += 500;
	update();
	assert(!state.usingPad);
	pad.rightX = 20000;
	update();
	assert(state.usingPad);
	keys[17] = 0x80;
	update();
	assert(!state.usingPad);
	pad.rightY = -16000;
	update();
	assert(state.usingPad);
	update();
	assert(state.usingPad);
	mouse[1] = 0x80;
	update();
	assert(!state.usingPad);
	pad.buttons = 0x1000;
	update();
	assert(state.usingPad);
	update(0, 0, 1);
	assert(!state.usingPad);
	update();
	assert(!state.usingPad);
	pad.leftTrigger = 60;
	update();
	assert(state.usingPad);
	update(0, 2);
	assert(!state.usingPad);
	pad.leftTrigger = 62;
	update();
	assert(!state.usingPad);
	pad.leftTrigger = 100;
	update();
	assert(state.usingPad);
	update(0, 0, 0, false);
	assert(!state.usingPad);
	pad = {};
	pad.leftX = 7000;
	pad.rightY = -7000;
	pad.rightTrigger = 20;
	update();
	assert(!state.usingPad);
	pad.leftX = -20000;
	update();
	assert(state.usingPad);
	keys[18] = 0x80;
	pad.buttons = 0x2000;
	update();
	assert(!state.usingPad);
	update();
	assert(!state.usingPad);
	puts("PASS device activity, look axes, remap-independent keys, drift, mixed input and disconnect");
}
