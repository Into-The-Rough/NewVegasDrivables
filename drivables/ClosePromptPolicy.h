#pragma once
#include <cstdint>

//closing F10 over unapplied changes asks apply, discard or cancel
namespace Drivables::ClosePromptPolicy {
	enum class Choice : uint8_t {
		Apply,
		Discard,
		Cancel,
		Count
	};
	enum class Outcome : uint8_t {
		None,
		Close,
		Prompt,
		Apply,
		Stay
	};

	struct State {
		bool open = false, applying = false;
		Choice focus = Choice::Apply;

		Outcome Request(bool unapplied)
		{
			if (applying) return Outcome::None;
			if (open) {
				open = false;
				return Outcome::Stay;
			}
			if (!unapplied) return Outcome::Close;
			open = true;
			focus = Choice::Apply;
			return Outcome::Prompt;
		}

		void Move(int direction)
		{
			if (!open || !direction) return;
			unsigned count = (unsigned)Choice::Count;
			focus = (Choice)(((unsigned)focus + count + (direction > 0 ? 1 : count - 1)) % count);
		}

		Outcome Choose(Choice choice)
		{
			if (!open || choice >= Choice::Count) return Outcome::None;
			open = false;
			if (choice == Choice::Apply) {
				applying = true;
				return Outcome::Apply;
			}
			return choice == Choice::Discard ? Outcome::Close : Outcome::Stay;
		}

		//the close waits for every queued save, a change still unapplied after its save keeps the menu open
		Outcome Applied(bool unapplied)
		{
			if (!applying) return Outcome::None;
			applying = false;
			return unapplied ? Outcome::Stay : Outcome::Close;
		}

		bool Active() const { return open || applying; }

		void Reset() { *this = {}; }
	};
}
