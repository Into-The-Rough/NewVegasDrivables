#pragma once

#include "RideControlsPolicy.h"

namespace Drivables::Hints
{
	struct Inputs
	{
		bool riding = false;
		RideControls::Ride ride = RideControls::Ride::OnFoot;
		float x = 0, y = 0, z = 0;
		bool airborne = false;
		bool inTrouble = false;
		bool fighting = false;
		bool weaponOut = false;
		bool engineOff = false;
		bool night = false;
		bool inRace = false;
		bool nearPost = false;
		bool horseBeside = false;
		bool horseElsewhere = false;
		uint32_t horseRefID = 0;
		bool horseUnstabled = false;
		bool horseUnnamed = false;
		bool horseGhoul = false;
		bool calm = false;
		bool feedback = false;
		bool underCanopy = false;
		bool loaded = false;
		bool hurt = false;
		bool horseLame = false;
		bool missileInbound = false;
		bool missileCamera = false;
		bool gunLead = false;
		bool cockpit = false;
		bool periscope = false;
		bool sightReady = false;
		bool gunnerSight = false;
		bool trailerNear = false;
		bool trailerHitched = false;
		bool tyreFlat = false;
		bool cleaner = false, loaderTravel = false, loaderWork = false;
		bool loaderBlocked = false;
		bool crusherBed = false;
		bool bailout = false, whipAir = false;
		bool nuclearRack = false;
		bool viewSteer = false, horseTired = false, nearDoor = false;
		bool fuelLow = false, feedRail = false;
		bool railsNear = false;
		bool kitGuns = false, kitFlames = false, kitCannon = false, kitBoostFire = false, kitSpikes = false, kitBlades = false;
		bool passenger = false, passengerThermal = false, passengerPilot = false, passengerKillCam = false, passengerGuns = false;
		int gait = -1;
		float walkSpeed = 0;
		uint64_t unavailable = 0;
		//the mount in hand, ridden or the active one on foot
		char mountNoun[24] = "horse";
		char mountHorn[24] = "";
		uint8_t mountAbilities = 0;
	};

	void Update(const Inputs& inputs, float dt);
	void Used(const char* id);
	//a card shown once for good, kept beside the tips by its key
	bool NoticeSeen(const char* key);
	void NoticeShown(const char* key);

	struct Segment
	{
		bool key = false;
		char text[48] = {};
	};

	struct Card
	{
		static constexpr unsigned kSegments = 24;
		Segment segments[kSegments];
		unsigned count = 0;
		float alpha = 0;
		bool ticked = false;
		bool pad = false;
		bool available = true;
	};

	bool CurrentCard(Card& out);
	//alert cards stack above the current card, newest at the bottom
	unsigned AlertCards(Card* out, unsigned capacity);
	bool HasCard();
	bool HasPriorityAlert();
	bool RequestVehicleChoice();
	bool VehicleChoiceWaiting();
	bool ChoiceAnswered();
	void CancelVehicleChoice();
	bool InspectionGuidePending();
	void InspectionGuideShown();
	bool ChoicePending();
	void PostponeChoice();
	void Choose(bool show);
	bool Enabled();
	void SetEnabled(bool show);
	void Reset();
	bool Learned(const char* id);
	unsigned ReadGuides();
	void CompleteGuide(unsigned mask);
	void ControlLabel(uint8_t control, char (&out)[48], bool pad);
	void RideLabel(RideControls::Ride ride, RideControls::Action action, char (&out)[48], bool pad);
	unsigned HorseGuides();
	void CompleteHorseGuide(unsigned guides);
	bool Still();
	void MenuLabel(char (&out)[48], bool pad);
	void KeyLabel(RideControls::Action action, char (&out)[48], bool pad = false);
	unsigned TipsFor(RideControls::Ride ride, unsigned* indices, unsigned capacity);
	void TipText(unsigned index, RideControls::Ride ride, char* out, size_t size, bool pad);
	bool TipLearned(unsigned index);
}
