#pragma once

#include <cstdint>

namespace Drivables::InputDevicePolicy {
	constexpr unsigned kStickAxes = 4, kAxes = 6;
	constexpr int kStickDeadzone = 7849, kStickChange = 2048;
	constexpr int kTriggerDeadzone = 30, kTriggerChange = 16;

	struct Pad {
		uint16_t buttons = 0;
		uint8_t leftTrigger = 0, rightTrigger = 0;
		int16_t leftX = 0, leftY = 0, rightX = 0, rightY = 0;
	};

	struct State {
		bool usingPad = false;
		uint8_t keys[256] = {}, mouse[8] = {};
		uint16_t buttons = 0;
		int axes[kAxes] = {};
	};

	inline bool Moved(int value, int& last, int deadzone, int step)
	{
		if (value >= -deadzone && value <= deadzone) {
			last = 0;
			return false;
		}
		int change = value - last;
		if (last && change > -step && change < step) return false;
		last = value;
		return true;
	}

	inline void Update(State& state, const uint8_t* keys, const uint8_t* mouse,
		int mouseX, int mouseY, int wheel, const Pad& pad, bool connected)
	{
		bool keyboard = mouseX || mouseY || wheel;
		for (unsigned i = 0; i < sizeof(state.keys); i++) {
			keyboard |= keys[i] && !state.keys[i];
			state.keys[i] = keys[i];
		}
		for (unsigned i = 0; i < sizeof(state.mouse); i++) {
			keyboard |= mouse[i] && !state.mouse[i];
			state.mouse[i] = mouse[i];
		}
		bool controller = connected && (pad.buttons & ~state.buttons);
		state.buttons = connected ? pad.buttons : 0;
		const int values[] = {pad.leftX, pad.leftY, pad.rightX, pad.rightY, pad.leftTrigger, pad.rightTrigger};
		for (unsigned i = 0; i < kAxes; i++)
			controller |= Moved(connected ? values[i] : 0, state.axes[i],
				i < kStickAxes ? kStickDeadzone : kTriggerDeadzone, i < kStickAxes ? kStickChange : kTriggerChange);
		if (!connected || keyboard) state.usingPad = false;
		else if (controller) state.usingPad = true;
	}
}
