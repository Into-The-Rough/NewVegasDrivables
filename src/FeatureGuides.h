#pragma once

class PlayerCharacter;

namespace DeckSlope {
	struct TurnInput;
}

namespace Drivables::Hints {
	struct Inputs;
}

namespace Drivables::FeatureGuides {
	enum Guide : unsigned {
		Wingsuit,
		Glider,
		Lasso,
		Brahmin,
		Bighorner,
		Flea,
		Crusher,
		Customise,
#if DRIVABLES_RAIL
		Train,
#endif
		SkateRamp,
		Count
	};

	struct Card {
		const char* title;
		char text[1024];
	};

	void ObserveRamp(const DeckSlope::TurnInput& in);
	void Update(const Hints::Inputs& in, PlayerCharacter* pc, unsigned vehicle, const char* parts, float dt);
	bool CrusherReminder(unsigned vehicle);
	bool Pending();
	bool Active();
	bool AskFirst();
	const Card* Open(bool pad, bool garage = false);
	void Dismiss(bool acknowledged, bool postponed);
	const char* Title(unsigned index);
	void Describe(unsigned index, bool pad, Card& out);
}
