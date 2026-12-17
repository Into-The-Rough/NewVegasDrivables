#pragma once
#include <cstdint>

//the garage manage panel, scrapping asks again on the same panel
namespace Drivables::GarageManagePolicy {
	enum class Choice : uint8_t {
		Send,
		Scrap,
		SendAll,
		Cancel,
		Count
	};

	struct State {
		bool open = false, confirming = false;
		Choice focus = Choice::Cancel;
		bool enabled[(unsigned)Choice::Count] = {};

		bool Shown(Choice choice) const { return !confirming || choice == Choice::Scrap || choice == Choice::Cancel; }

		bool Usable(Choice choice) const { return choice < Choice::Count && Shown(choice) && enabled[(unsigned)choice]; }

		void Open(bool send, bool scrap, bool sendAll)
		{
			*this = {};
			open = true;
			enabled[(unsigned)Choice::Send] = send;
			enabled[(unsigned)Choice::Scrap] = scrap;
			enabled[(unsigned)Choice::SendAll] = sendAll;
			enabled[(unsigned)Choice::Cancel] = true;
			while (!Usable(focus = (Choice)(((unsigned)focus + 1) % (unsigned)Choice::Count))) {}
		}

		void Move(int direction)
		{
			if (!open || !direction) return;
			unsigned count = (unsigned)Choice::Count, step = direction > 0 ? 1 : count - 1;
			do focus = (Choice)(((unsigned)focus + step) % count);
			while (!Usable(focus));
		}

		//the choice to carry out, Count while the panel stays open
		Choice Choose(Choice choice)
		{
			if (!open || !Usable(choice)) return Choice::Count;
			if (choice == Choice::Scrap && !confirming) {
				confirming = true;
				focus = Choice::Cancel;
				return Choice::Count;
			}
			open = confirming = false;
			return choice;
		}

		//back leaves the scrap question before the panel
		void Back()
		{
			if (!confirming) {
				open = false;
				return;
			}
			confirming = false;
			focus = Choice::Scrap;
		}
	};
}
