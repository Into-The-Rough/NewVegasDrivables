#pragma once
#include <cstdint>

namespace Drivables::RideViewPolicy
{
	constexpr unsigned kRecoveryHoldMs = 700;
	enum class Gesture { None, Camera, Recover };

	//a view input of its own acts as it goes down, one shared with recover waits for a short release
	struct State
	{
		uint32_t owner = 0, pressedAt = 0;
		bool held = false, blocked = true, fired = false, shared = true;

		void Cancel() { owner = 0; held = false; blocked = true; fired = false; }

		Gesture Update(uint32_t ride, bool down, uint32_t now, bool sharedWithRecover)
		{
			if (!ride || owner != ride || shared != sharedWithRecover) {
				Cancel();
				owner = ride;
				shared = sharedWithRecover;
			}
			if (!ride) return Gesture::None;
			if (blocked) {
				if (!down) blocked = false;
				return Gesture::None;
			}
			if (!shared) {
				bool pressed = down && !held;
				held = down;
				return pressed ? Gesture::Camera : Gesture::None;
			}
			if (down && !held) { pressedAt = now; fired = false; }
			bool wasHeld = held;
			held = down;
			if (!down && !wasHeld) return Gesture::None;
			if (now - pressedAt >= kRecoveryHoldMs) {
				if (fired) return Gesture::None;
				fired = true;
				return Gesture::Recover;
			}
			return !down && wasHeld && !fired ? Gesture::Camera : Gesture::None;
		}
	};
}
