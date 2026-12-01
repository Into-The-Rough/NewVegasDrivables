#pragma once
#include <cstdint>

//the settings page reset asks what to clear, the panel itself is the confirmation
namespace Drivables::ResetPromptPolicy {
	enum class Choice : uint8_t {
		Settings,
		Tips,
		Cancel,
		Count
	};

	struct State {
		bool open = false;
		Choice focus = Choice::Cancel;

		void Open()
		{
			open = true;
			focus = Choice::Cancel;
		}

		void Move(int direction)
		{
			if (!open || !direction) return;
			unsigned count = (unsigned)Choice::Count;
			focus = (Choice)(((unsigned)focus + count + (direction > 0 ? 1 : count - 1)) % count);
		}

		//the choice to carry out, Count when the panel was not open
		Choice Choose(Choice choice)
		{
			if (!open || choice >= Choice::Count) return Choice::Count;
			open = false;
			return choice;
		}

		void Reset() { *this = {}; }
	};
}
