#include "BoardShortcut.h"
#include "RideControls.h"

#include <cstdio>
#include <cstdlib>

namespace Drivables::BoardShortcut {
	using namespace RideControls;

	namespace {
		Binding s_binding;
		bool s_keyBlocked = true, s_chordBlocked = true, s_keyOwned = false, s_chordOwned = false, s_pending = false;

		bool ValidKey(unsigned key, unsigned menuKey)
		{
			//escape, backspace, console, quicksave, quickload and f10
			return key > 0 && key < 255 && key != 0x01 && key != 0x0E && key != 0x29
				&& key != 0x3F && key != 0x43 && key != 0x44 && key != menuKey;
		}

		bool Button(uint8_t code)
		{
			return code != kPadStart && (PadMask(code) || code == kPadLT || code == kPadRT);
		}

		bool IsMenuChord(uint8_t a, uint8_t b, unsigned menuChoice)
		{
			const auto& chord = MenuChordFor(menuChoice);
			return (a == chord.first && b == chord.second) || (a == chord.second && b == chord.first);
		}

		bool Save(const Binding& binding, char* status, size_t size)
		{
			Binding previous = s_binding;
			s_binding = binding;
			if (!SaveUserPadOverrides()) {
				s_binding = previous;
				snprintf(status, size, "COULD NOT SAVE SKATEBOARD BINDING");
				return false;
			}
			Reset();
			snprintf(status, size, "SKATEBOARD BINDING SAVED");
			return true;
		}
	}

	const Binding& Get() { return s_binding; }

	void Clear(bool key, bool chord)
	{
		if (key) s_binding.key = 0;
		if (chord) s_binding.first = s_binding.second = 0;
		Reset();
	}

	bool Read(const char* name, const char* value, bool user)
	{
		if (SameName(name, "OnFoot.SkateboardKey")) {
			char* end;
			unsigned long key = strtoul(value, &end, 0);
			if (user && end != value && !*end && key < 255 && ValidKey((unsigned)key, 0))
				s_binding.key = (uint8_t)key;
			return true;
		}
		if (!SameName(name, "OnFoot.SkateboardChord")) return false;
		const char* split = strchr(value, '+');
		char first[16];
		if (!user || !split || (size_t)(split - value) >= sizeof(first)) return true;
		memcpy(first, value, split - value);
		first[split - value] = 0;
		uint8_t a, b;
		if (ParsePadCode(first, a) && ParsePadCode(split + 1, b) && Button(a) && Button(b) && a != b) {
			s_binding.first = a;
			s_binding.second = b;
		}
		return true;
	}

	unsigned Write(char* out, size_t size)
	{
		unsigned lines = 0;
		size_t used = 0;
		if (size) *out = 0;
		if (s_binding.key) {
			int count = snprintf(out, size, "OnFoot.SkateboardKey=%u\n", s_binding.key);
			if (count < 0 || (size_t)count >= size) return 0;
			used = (size_t)count;
			++lines;
		}
		if (s_binding.first) {
			int count = snprintf(out + used, size - used, "OnFoot.SkateboardChord=%s+%s\n",
				PadCodeName(s_binding.first), PadCodeName(s_binding.second));
			if (count >= 0 && (size_t)count < size - used) ++lines;
		}
		return lines;
	}

	bool SetKey(unsigned key, unsigned menuKey, char* status, size_t size)
	{
		if (key && !ValidKey(key, menuKey)) {
			snprintf(status, size, "THAT KEY IS RESERVED");
			return false;
		}
		Binding next = s_binding;
		next.key = (uint8_t)key;
		return Save(next, status, size);
	}

	bool SetChord(uint8_t first, uint8_t second, unsigned menuChoice, char* status, size_t size)
	{
		if ((first || second) && (!Button(first) || !Button(second) || first == second || IsMenuChord(first, second, menuChoice))) {
			snprintf(status, size, "CHOOSE TWO DIFFERENT BUTTONS, LEAVE THE SETTINGS CHORD FREE");
			return false;
		}
		return Save({s_binding.key, first, second}, status, size);
	}

	void ChordLabel(char* out, size_t size)
	{
		if (s_binding.first)
			snprintf(out, size, "%s + %s", PadButtonLabel(s_binding.first), PadButtonLabel(s_binding.second));
		else snprintf(out, size, "UNBOUND");
	}

	bool ButtonDown(const PadState& pad, uint8_t code)
	{
		if (code == kPadLT) return pad.leftTrigger > 64;
		if (code == kPadRT) return pad.rightTrigger > 64;
		return PadHeld(pad, code);
	}

	bool Capture::Update(const uint8_t* keys, const uint8_t* previous, const PadState& pad,
		unsigned menuKey, unsigned menuChoice, char* status, size_t size)
	{
		if (keyboard) {
			for (unsigned key = 1; key < 255; ++key)
				if (keys[key] && !previous[key]) {
					SetKey(key, menuKey, status, size);
					return true;
				}
			return false;
		}
		uint8_t pair[2]{};
		unsigned count = 0;
		for (const auto& button : kPadNames) {
			if (!ButtonDown(pad, button.code) || !Button(button.code)) continue;
			if (count == 2) {
				armed = false;
				snprintf(status, size, "RELEASE THE BUTTONS, THEN HOLD JUST TWO");
				return false;
			}
			pair[count++] = button.code;
		}
		if (!count) armed = true;
		if (!armed || count != 2) return false;
		SetChord(pair[0], pair[1], menuChoice, status, size);
		return true;
	}

	void Reset()
	{
		s_keyOwned = s_chordOwned = s_pending = false;
		s_keyBlocked = s_chordBlocked = true;
	}

	Consumed Poll(bool gameplay, const uint8_t* keys, const PadState& pad, unsigned menuKey, unsigned menuChoice)
	{
		Consumed result;
		if (!gameplay || (!s_binding.key && !s_binding.first)) {
			Reset();
			return result;
		}
		bool key = ValidKey(s_binding.key, menuKey) && keys[s_binding.key];
		bool a = ButtonDown(pad, s_binding.first), b = ButtonDown(pad, s_binding.second);
		if (!key) s_keyOwned = s_keyBlocked = false;
		else if (!s_keyBlocked) s_keyOwned = s_keyBlocked = s_pending = true;
		if (!a && !b) s_chordOwned = s_chordBlocked = false;
		else if (a && b && !s_chordBlocked && !IsMenuChord(s_binding.first, s_binding.second, menuChoice))
			s_chordOwned = s_chordBlocked = s_pending = true;
		if (s_keyOwned) result.key = s_binding.key;
		if (s_chordOwned) {
			result.buttons = PadMask(s_binding.first) | PadMask(s_binding.second);
			result.leftTrigger = s_binding.first == kPadLT || s_binding.second == kPadLT;
			result.rightTrigger = s_binding.first == kPadRT || s_binding.second == kPadRT;
		}
		return result;
	}

	bool Take()
	{
		bool pressed = s_pending;
		s_pending = false;
		return pressed;
	}
}
