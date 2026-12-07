#pragma once

#include "RideControlsPolicy.h"

namespace Drivables::BoardShortcut {
	struct Binding {
		uint8_t key = 0;
		uint8_t first = 0;
		uint8_t second = 0;
	};

	const Binding& Get();
	void Clear(bool key, bool chord);
	bool Read(const char* name, const char* value, bool user);
	unsigned Write(char* out, size_t size);
	bool SetKey(unsigned key, unsigned menuKey, char* status, size_t size);
	bool SetChord(uint8_t first, uint8_t second, unsigned menuChoice, char* status, size_t size);
	void ChordLabel(char* out, size_t size);
	bool ButtonDown(const RideControls::PadState& pad, uint8_t code);

	struct Capture {
		bool active = false;
		bool keyboard = false;
		bool armed = false;
		bool Update(const uint8_t* keys, const uint8_t* previous, const RideControls::PadState& pad,
			unsigned menuKey, unsigned menuChoice, char* status, size_t size);
	};

	struct Consumed {
		uint8_t key = 0;
		uint16_t buttons = 0;
		bool leftTrigger = false, rightTrigger = false;
	};

	Consumed Poll(bool gameplay, const uint8_t* keys, const RideControls::PadState& pad,
		unsigned menuKey, unsigned menuChoice);
	void Reset();
	bool Take();
}
