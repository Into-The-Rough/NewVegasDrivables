#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "drivables/CowboyLasso.h"
#include "drivables/HangGlider.h"
#include "drivables/Hints.h"
#include "drivables/HordeChallenge.h"
#include "drivables/HorseCommandMenu.h"
#include "drivables/HorseMount.h"
#include "drivables/KitPage.h"
#include "drivables/Log.h"
#include "drivables/PluginFiles.h"
#include "drivables/ScrapyardCrusher.h"
#include "drivables/SceneApi.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/WingsuitRuntime.h"
#if DRIVABLES_RAIL
#include "drivables/TrainCab.h"
#endif
#include "dynamics/DeckSlope.h"
#include "FeatureGuides.h"
#include <cstdio>
#include <cstring>

namespace Drivables::FeatureGuides {
	const char* Title(unsigned index)
	{
		static const char* const titles[] = {
			"WINGSUIT",
			"HANG GLIDER",
			"COWBOY LASSO",
			"PACK BRAHMIN",
			"BIGHORNER",
			"FUSION FLEA",
			"CAR CRUSHER",
			"CUSTOMISE",
#if DRIVABLES_RAIL
			"LOCOMOTIVE CAB",
#endif
			"SKATEBOARD RAMPS",
		};
		static_assert(sizeof(titles) / sizeof(*titles) == Count);
		return index < Count ? titles[index] : "";
	}

	void Describe(unsigned index, bool pad, Card& out)
	{
		using namespace RideControls;
		out.title = Title(index);
		char jump[48], use[48], forward[48], back[48], horn[48], aim[48], fire[48], sneak[48], grab[48];
		const char* text = "";
		switch (index) {
			case Wingsuit:
				Hints::ControlLabel(eCtrlID_Jump, jump, pad);
				Hints::ControlLabel(eCtrlID_Forward, forward, false);
				Hints::ControlLabel(eCtrlID_Backward, back, false);
				snprintf(out.text, sizeof(out.text),
					"Step off a high ledge and press %s as you fall. If you jump, release the button first and press it again in mid-air.\n\n"
					"Hold %s to dive. %s to glide. Steer left or right.\n\n"
					"Hold %s early to slow down. Aim for LANDING SPEED on the gauge. Pressing %s again folds your wings.",
					jump, pad ? "the left stick forward" : forward, pad ? "Centre it" : "Release it",
					pad ? "the left stick back" : back, jump);
				return;
			case Glider:
				Hints::RideLabel(Ride::Glider, Action::Jump, jump, pad);
				snprintf(out.text, sizeof(out.text),
					"Drop one Packed Hang Glider from your Pip-Boy outdoors. Leave room ahead for takeoff.\n\n"
					"Select Fly and hold %s to launch. Hold it in the air for lift, or circle in rising air to climb.\n\n"
					"Lean forward to dive and pull back to slow down.",
					jump);
				return;
			case Lasso:
				Hints::ControlLabel(eCtrlID_AimBlock, aim, pad);
				Hints::ControlLabel(eCtrlID_Attack, fire, pad);
				Hints::ControlLabel(eCtrlID_Crouch, sneak, pad);
				Hints::ControlLabel(eCtrlID_Activate, use, pad);
				Hints::ControlLabel(eCtrlID_Grab, grab, pad);
				snprintf(out.text, sizeof(out.text),
					"With the lasso drawn, hold %s to wind up and press %s to cast.\n\n"
					"Hold %s to reel in your catch. Press %s again to let go.\n\n"
					"Get close and press %s to hogtie. Use %s to carry them or set them down. Press %s to untie them. You can also stow a captive on your mount or in an open boot.",
					aim, fire, sneak, fire, use, grab, use);
				return;
			case Brahmin:
			case Bighorner:
				Hints::RideLabel(Ride::Horse, Action::Horn, horn, pad);
				snprintf(out.text, sizeof(out.text), index == Brahmin ? "Two heads. Four legs. Absolutely no sense of urgency.\n\n"
																		"A pack Brahmin can carry heavier loads and pull heavier carts than a horse.\n\n"
																		"With your weapon holstered, press %s to moo."
																	  : "Give those horns a little room.\n\n"
																		"With your weapon holstered, press %s to headbutt. At speed your Bighorner lunges forward.\n\n"
																		"A sprinting Bighorner can knock people down and shove vehicles out of its way.",
					horn);
				return;
			case Flea:
				text = "NOW WITH CHRYSLUS ATOMGLAS!\n\n"
					   "Originally developed for observation windows at nuclear test sites, the Fusion Flea's bubble canopy is guaranteed never to shatter.\n\n"
					   "Chryslus includes this revolutionary safety feature as standard. Seat belts sold separately.";
				break;
			case Crusher:
				text = "Turn unwanted vehicles into caps and Scrap Metal.\n\n"
					   "Park on the crusher bed, step out and empty the boot. Use the controls beside the press to see the offer.\n\n"
					   "The press crushes all accepted vehicles together, boots and all. Anyone standing on the bed or riding in those vehicles will be killed. Skipped vehicles and their occupants are spared.";
				break;
			case SkateRamp: {
				char left[48], right[48];
				Hints::RideLabel(Ride::Skateboard, Action::MoveLeft, left, pad);
				Hints::RideLabel(Ride::Skateboard, Action::MoveRight, right, pad);
				snprintf(out.text, sizeof(out.text),
					"As you slow to a stop going up a steep ramp, hold %s or %s.\n\n"
					"Keep your wheels on the ramp and you'll kickturn 180 degrees to ride back down nose first.\n\n"
					"Leave the steering centred to roll down backwards.",
					left, right);
				return;
			}
			case Customise:
				text = "Preview parts from the driver's seat or beside your own parked car. Review the total before you buy. Some parts also need Scrap Metal and enough Repair skill.\n\n"
					   "Once you buy a part, you can refit it to this car for free. Removing it gives no refund. The crusher pays back a quarter of what you spent on parts still fitted.";
				break;
#if DRIVABLES_RAIL
			case Train:
				text = "Press F to switch between autopilot and manual control. In manual, use W and S for the throttle. Hold Space for the air brake.\n\n"
					   "Press H for the horn, V for the camera and E to leave the cab.\n\n"
					   "Give yourself plenty of track to stop.";
				break;
#endif
		}
		snprintf(out.text, sizeof(out.text), "%s", text);
	}

	struct Session {
		unsigned world = 0;
		unsigned vehicle = 0;
		unsigned deferred = 0;
		unsigned waiting = 0;
		unsigned present = 0;
		unsigned read = 0;
		Guide candidate = Count;
		Guide showing = Count;
		float quiet = 0;
		float inventoryWait = 0;
		bool packed = false;
		bool rampPending = false;
		bool climbing = false;
		bool asking = false;
	};

	static Session s;
	static Card s_card;

	static constexpr unsigned Bit(Guide guide)
	{
		//bit 8 is reserved for the locomotive even in builds without rail
		unsigned index = guide;
#if !DRIVABLES_RAIL
		if (guide >= SkateRamp) ++index;
#endif
		return 1u << index;
	}

	static constexpr unsigned AllGuides()
	{
		unsigned mask = 0;
		for (unsigned i = 0; i < Count; ++i) mask |= Bit(static_cast<Guide>(i));
		return mask;
	}

	void ObserveRamp(const DeckSlope::TurnInput& in)
	{
		if (s.read & Bit(SkateRamp)) return;
		bool climbing = in.grounded && !in.blocked && in.noseZ >= in.slope && in.speed > 0;
		if (climbing && !s.climbing && !s.rampPending) {
			s.rampPending = true;
			Log("hints: skateboard ramp queued at %.2f m/s, climb %.2f", in.speed, in.noseZ);
		}
		s.climbing = climbing;
	}

	static bool Current() { return s.world == SpawnedActorWorld() && !SaveLoadWindowOpen(); }

	bool Active() { return s.showing != Count && Current(); }

	bool Pending()
	{
		bool ramp = s.candidate == SkateRamp && s.vehicle;
		return s.candidate != Count && (ramp || s.quiet >= 0.8f) && Current();
	}

	static void ClearCandidate()
	{
		s.candidate = Count;
		s.quiet = 0;
	}

	bool AskFirst()
	{
		if (!Pending() || s.candidate == SkateRamp || Hints::ChoiceAnswered()) return false;
		s.asking = true;
		s.deferred |= Bit(s.candidate);
		ClearCandidate();
		return true;
	}

	const Card* Open(bool pad, bool garage)
	{
		if (Active() || SaveLoadWindowOpen()) return nullptr;
		if ((garage || s.candidate != SkateRamp) && !Hints::Enabled()) return nullptr;
		if (garage) {
			if (!KitPage::IsOpen() || (Hints::ReadGuides() & Bit(Customise))) return nullptr;
			s.world = SpawnedActorWorld();
		} else if (!Pending()) return nullptr;
		s.showing = garage ? Customise : s.candidate;
		ClearCandidate();
		Describe(s.showing, pad, s_card);
		return &s_card;
	}

	void Dismiss(bool acknowledged, bool postponed)
	{
		if (Active() && (acknowledged || postponed)) {
			if (s.showing == SkateRamp) {
				s.rampPending = false;
				s.present &= ~Bit(SkateRamp);
			} else if (!acknowledged) s.deferred |= Bit(s.showing);
			if (s.showing != Customise) s.waiting = s.present;
			if (acknowledged) {
				if (s.showing == SkateRamp) Hints::Used("deck.turnround");
				Hints::CompleteGuide(Bit(s.showing));
			}
		}
		s.showing = Count;
		ClearCandidate();
	}

	static bool HasPack(PlayerCharacter* pc)
	{
		UInt8 index = PluginFiles::FullIndex("New Vegas Drivables.esm");
		if (index == 0xFF) return false;
		TESForm* pack = LookupForm((static_cast<UInt32>(index) << 24) | HangGlider::kPackItemBase);
		return pack && pc->GetItemCount(pack) > 0;
	}

	static unsigned Available(const Hints::Inputs& in, PlayerCharacter* pc, unsigned vehicle, const char* parts, float dt)
	{
		unsigned mask = ScrapyardCrusher::VehicleOnBed() ? Bit(Crusher) : 0;
#if DRIVABLES_RAIL
		if (TrainCab::Active()) return TrainCab::IsPassenger() ? 0 : Bit(Train);
#endif
		if (vehicle) {
			if (in.horseRefID) {
				if (!_stricmp(in.mountNoun, "brahmin")) mask |= Bit(Brahmin);
				if (!_stricmp(in.mountNoun, "bighorner")) mask |= Bit(Bighorner);
			} else if (!_stricmp(parts, "chryslus.flea:body")) mask |= Bit(Flea);
			else if (HangGlider::Piloted() == vehicle) mask |= Bit(Glider);
		}
		if ((!vehicle || in.horseRefID) && !(s.read & Bit(Lasso))) {
			auto* info = pc->baseProcess->GetWeaponInfo();
			if (info && info->type && CowboyLasso::IsLassoWeapon(info->type->refID)) mask |= Bit(Lasso);
		}
		if (vehicle || in.riding) return mask;
		if (!(s.read & Bit(Wingsuit)) && WingsuitRuntime::Equipped()) mask |= Bit(Wingsuit);
		if (!(s.read & Bit(Glider))) {
			s.inventoryWait -= dt;
			if (s.inventoryWait <= 0) {
				s.packed = HasPack(pc);
				s.inventoryWait = 1.0f;
			}
			if (s.packed) mask |= Bit(Glider);
		}
		return mask;
	}

	bool CrusherReminder(unsigned vehicle)
	{
		return vehicle && ScrapyardCrusher::VehicleOnBed() == vehicle && (Hints::ReadGuides() & Bit(Crusher));
	}

	static bool Grounded(PlayerCharacter* pc)
	{
#if DRIVABLES_RAIL
		if (TrainCab::Active()) return true;
#endif
		auto* controller = pc->baseProcess->GetCharacterController();
		return controller && controller->surfaceInfo.supportedState && pc->actorMover && !pc->IsPlayerSwimming();
	}

	void Update(const Hints::Inputs& in, PlayerCharacter* pc, unsigned vehicle, const char* parts, float dt)
	{
		unsigned world = SpawnedActorWorld();
		unsigned read = Hints::ReadGuides();
		if (s.world != world || (s.read & ~read)) s = {};
		s.world = world;
		s.read = read;
		bool answered = Hints::ChoiceAnswered();
		constexpr unsigned others = AllGuides() & ~Bit(SkateRamp);
		bool rampOnly = (answered && !Hints::Enabled()) || (read & others) == others;
		bool loading = SaveLoadWindowOpen();
		bool skating = in.riding && in.ride == RideControls::Ride::Skateboard && vehicle;
		if (loading || !skating) s.climbing = false;
		if (loading || (read & Bit(SkateRamp)) || (in.riding && !skating)) s.rampPending = false;
		if (loading || (rampOnly && !s.rampPending)) {
			ClearCandidate();
			s.showing = Count;
			return;
		}
		if (!in.calm) s.inventoryWait = 0;
		if (!Hints::Still()) s.waiting = 0;
		bool danger = in.fighting || in.inTrouble || in.inRace || in.airborne || in.underCanopy || in.passenger
			|| !pc->baseProcess || pc->GetDead() || pc->baseProcess->GetKnockedState() || WingsuitRuntime::Active()
			|| HordeChallenge::Active();
		if (s.showing != Count) {
			bool needsStop = s.showing != SkateRamp || !skating;
			if (danger || (s.showing != Customise && (s.vehicle != vehicle || (needsStop && !Hints::Still()) || (!vehicle && !Grounded(pc)))))
				Dismiss(false, false);
			return;
		}
		if (s.vehicle != vehicle || (s.asking && answered)) {
			s.asking = false;
			s.vehicle = vehicle;
			s.waiting = 0;
			s.deferred = 0;
			s.inventoryWait = 0;
			ClearCandidate();
		}
		bool ramp = skating && s.rampPending;
		if (danger || !in.calm || (!ramp && (!Hints::Still() || (in.riding && !answered)))
			|| MessageMenu::Get() || HorseCommandMenu::IsOpen() || HorseMount::ActionActive() || CowboyLasso::Active()) {
			ClearCandidate();
			return;
		}
		if (ramp) {
			s.present = Bit(SkateRamp);
			s.candidate = SkateRamp;
			s.quiet = 0;
			return;
		}
		if (!vehicle && !Grounded(pc)) {
			ClearCandidate();
			return;
		}
		unsigned present = rampOnly ? 0 : Available(in, pc, vehicle, parts, dt);
		if (s.rampPending) present |= Bit(SkateRamp);
		if (!Current()) {
			ClearCandidate();
			s.inventoryWait = 0;
			return;
		}
		s.deferred &= present;
		s.present = present;
		s.waiting &= present;
		unsigned due = present & ~(s.read | s.deferred | s.waiting);
		Guide next = Count;
		static constexpr Guide priority[] = {
			Crusher,
			SkateRamp,
			Wingsuit,
			Glider,
			Lasso,
			Brahmin,
			Bighorner,
			Flea,
#if DRIVABLES_RAIL
			Train,
#endif
		};
		for (Guide guide : priority) {
			if (due & Bit(guide)) {
				next = guide;
				break;
			}
		}
		if (s.candidate != next) ClearCandidate();
		s.candidate = next;
		if (next != Count && dt > 0) s.quiet += dt < 0.1f ? dt : 0.1f;
	}
}
