#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "PresentationFeed.h"
#include "Config.h"
#include "../dynamics/TumbleCore.h"
#include "../dynamics/TyrePatch.h"
#include "../dynamics/SkidMarks.h"
#include "../audio/FnvImpactBackend.h"
#include "CoreState.h"
#include "RideControls.h"
#include "Hints.h"
#include "AwardNotification.h"
#include "HorseAffinityFeedback.h"
#include "PilotAim.h"
#include "PlayerSeat.h"
#include "../src/HorseIntroduction.h"
#include "../src/FeatureGuides.h"
#include "MissileCamera.h"
#include "MissileWarning.h"
#include "ThermalView.h"
#include "SightView.h"
#include "Showtime.h"
#include "Records.h"
#include "StuntCourse.h"
#include "CrushArena.h"
#include "BalloonField.h"
#include "CarCrushClimb.h"
#include "JumpReadout.h"
#include "StuntDiagnostics.h"
#include "Racing.h"
#include "ConfigMenu.h"
#include "EngineUI.h"
#include "SceneApi.h"
#include "VehicleRefApi.h"
#include "DashboardAccess.h"
#include "DrivingWeapons.h"
#include "HeadlightRuntime.h"
#include "HungParts.h"
#include "ParachuteRuntime.h"
#include "Plane.h"
#include "RaceDynamite.h"
#include "HorseTethers.h"
#include "HorseOwnership.h"
#include "HorsePetApproach.h"
#include "HorseWhistle.h"
#include "RiderFitness.h"
#include "Trailer.h"
#include "../audio/LoopApi.h"
#include "FlatTyreFeel.h"
#include "IndustrialControls.h"
#include "HorseGateTransit.h"
#include "HorseGaitPolicy.h"
#include "HorseStaminaRuntime.h"
#include "DeckGrindRuntime.h"
#include "HintsPolicy.h"
#include "MountAbility.h"
#include "VehicleProfiles.h"

namespace Drivables::PresentationFeed {
	constexpr float kWhistleHintDistance = 300.0f;
	constexpr float kHorseTiredFraction = 0.5f;

	static void MountInHand(Hints::Inputs& in, const Config* mount)
	{
		if (!mount || !mount->livingMount) return;
		using namespace HintsPolicy;
		strncpy_s(in.mountNoun, MountAbility::Noun(mount), _TRUNCATE);
		in.mountAbilities = (MountAbility::Care(*mount) ? kNeedCare : 0) | (MountAbility::Kick(*mount) ? kNeedKick : 0)
			| (MountAbility::Rear(*mount) ? kNeedRear : 0) | (MountAbility::Jump(*mount) ? kNeedJump : 0)
			| (HorseGaitPolicy::Enabled(*mount, s_cfgGlobal.horseGaitLadder) ? kNeedGaitLadder : 0)
			| (MountAbility::Bond(*mount) ? kNeedBond : 0) | (MountAbility::HornClip(*mount) ? kNeedHornClip : 0);
		if (MountAbility::HornClip(*mount)) strncpy_s(in.mountHorn, mount->mountHornLabel, _TRUNCATE);
	}

	void Update(float dt, InterfaceManager* ui)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return;
		using RideControls::Action;
		const VehicleSessionState& player = s_playerSession;
		const Config& config = player.cfg;
		bool riding = player.driving && player.driveActive;
		TESObjectREFR* veh = riding ? ResolveVehicleRef(player.vehRefID) : nullptr;
		RideControls::Ride ride = RideControls::CurrentRide();
		bool aircraft = config.fixedWing || IsVtolAircraft(config);
		Hints::Inputs in;
		in.riding = riding || ride == RideControls::Ride::Parachute;
		in.ride = ride;
		in.x = pc->position.x;
		in.y = pc->position.y;
		in.z = pc->position.z;
		in.airborne = riding && (player.airborne || (aircraft && veh && DashboardAccess::GroundAltitude(veh) > 3.0f));
		in.railsNear = riding && ride == RideControls::Ride::Skateboard && DeckGrindRuntime::RailsNear();
		bool recoverable = !pc->isInCombat
			&& (player.rolloverPose.rollover || player.hkRollover.active || RecoveryPolicy::LooksStuck(player.recovery));
		in.inTrouble = riding && recoverable;
		in.bailout = in.airborne && aircraft && veh && DashboardAccess::HealthPercent(veh) < 35.0f;
		in.whipAir = in.airborne && config.whip;
		in.fighting = pc->isInCombat;
		in.weaponOut = riding && s_dbDrawn;
		in.engineOff = riding && !player.engineDemand.running && RideControls::Held(Action::MoveForward);
		in.night = veh && AutomaticHeadlightsWanted(veh);
		in.inRace = Racing::Active();
		in.underCanopy = ChuteCanopyOpen();
		static float s_postTimer = 0;
		static bool s_nearPost = false, s_nearDoor = false;
		s_postTimer -= dt;
		bool horse = riding && config.livingMount && veh && veh->IsActor();
		if (!horse) s_nearPost = s_nearDoor = false;
		else if (s_postTimer <= 0) {
			s_postTimer = 1.0f;
			s_nearPost = HorseTethers::NearestPost((Actor*)veh) != nullptr;
			s_nearDoor = HorseGateTransit::DoorNear(pc, (Actor*)veh);
		}
		in.nearPost = s_nearPost;
		in.nearDoor = s_nearDoor;
		if (horse) {
			MountInHand(in, &config);
			in.horseRefID = veh->refID;
			in.horseUnstabled = !HorseOwnership::IsStabled(veh->refID);
			in.horseUnnamed = HorseOwnership::AwaitsName(veh->refID);
			in.horseGhoul = config.mountGhoul;
			BaseProcess* process = pc->baseProcess;
			in.walkSpeed = config.animSpeedBase;
			in.viewSteer = config.mountViewSteer && !(process && (process->IsWeaponOut() || process->GetWantsWeaponOut()));
			in.gait = HorseGaitPolicy::Enabled(config, s_cfgGlobal.horseGaitLadder) ? player.mountGaitInput.livingMountGait : -1;
			in.horseTired = config.mountStamina && player.livingMountStamina.initialized
				&& player.livingMountStamina.current < kHorseStaminaCapacity * kHorseTiredFraction;
		}
		in.feedRail = in.nearPost && in.horseTired && s_cfgGlobal.horseFeedDrops;
		//the balloon burns Flamer Fuel, its own tip covers it
		static float s_previousFuel = 1.0f;
		float fuel = riding && veh && config.fuelOn && config.fuelCap > 0 && ride != RideControls::Ride::Balloon
			? DashboardAccess::Fuel(veh->refID, config) / config.fuelCap : 1.0f;
		in.fuelLow = HintsPolicy::FuelLow(fuel, s_previousFuel);
		s_previousFuel = fuel;
		static float s_fitnessTimer = 0;
		static bool s_loaded = false, s_hurt = false;
		s_fitnessTimer -= dt;
		if (!riding || !veh) s_loaded = s_hurt = false;
		else if (s_fitnessTimer <= 0) {
			s_fitnessTimer = 1.0f;
			auto fitness = RiderFitness::Evaluate(pc, veh, config);
			s_loaded = fitness.loadTop < 0.99f;
			s_hurt = fitness.riderHurt;
		}
		in.loaded = s_loaded;
		in.hurt = s_hurt;
		in.missileInbound = riding && MissileWarning::Inbound();
		in.tyreFlat = riding && FlatTyreFeel::Flat(player.tyreDeflate);
		unsigned kit = riding ? HungParts::Wears(player.vehRefID) : 0;
		in.kitGuns = (kit & HungParts::kFiresGuns) != 0;
		in.kitFlames = (kit & HungParts::kFiresFlames) != 0;
		in.kitCannon = (kit & HungParts::kFiresCannon) != 0;
		in.kitBoostFire = (kit & HungParts::kFiresOnBoost) != 0;
		in.kitSpikes = (kit & HungParts::kGores) != 0;
		in.kitBlades = (kit & HungParts::kSlices) != 0;
		using Guide = IndustrialControls::Guide;
		Guide guide = IndustrialControls::CurrentGuide(veh ? veh->refID : 0);
		in.cleaner = guide == Guide::Cleaner;
		in.loaderTravel = guide == Guide::LoaderTravel;
		in.loaderWork = guide == Guide::LoaderWork;
		in.loaderBlocked = guide == Guide::LoaderBlocked;
		in.missileCamera = riding && MissileCamera::Active();
		in.cockpit = riding && config.fixedWing && !pc->IsThirdPerson() && !in.missileCamera;
		in.gunLead = riding && ThermalView::LeadPipShown();
		in.passenger = !riding && PlayerSeat::Vehicle() != 0;
		in.passengerThermal = in.passenger && PlayerSeat::ThermalFitted();
		in.passengerPilot = in.passenger && PilotAim::Offered(PlayerSeat::Vehicle());
		in.passengerKillCam = in.passenger && pc->killCamTimer > 0;
		in.passengerGuns = in.passenger && PlayerSeat::Guns() > 1;
		SightView::Mode sight = riding ? SightView::Current() : SightView::Mode::None;
		in.periscope = sight == SightView::Mode::Periscope;
		in.sightReady = in.periscope && SightView::HasGunSight(config);
		in.gunnerSight = sight == SightView::Mode::Gunner;
		in.trailerNear = riding && Trailer::NearTrailer();
		in.trailerHitched = riding && veh && Trailer::IsHitched(veh->refID) && !(horse && in.horseUnstabled);
		if (!riding) {
			TESForm* form = LookupForm(HorseOwnership::ActiveHorseRefID());
			Actor* horse = form && form->IsActor() ? (Actor*)form : nullptr;
			if (horse) MountInHand(in, ProfileForVehicle(horse));
			if (horse && !horse->GetDead()) {
				bool loaded = horse->parentCell && horse->GetRefNiNode() && pc->parentCell;
				float dx = horse->position.x - pc->position.x, dy = horse->position.y - pc->position.y;
				float range = HorsePetApproach::kMaximumDistance;
				float distanceSq = dx * dx + dy * dy;
				in.horseBeside = loaded && distanceSq <= range * range;
				char lame[96];
				in.horseLame = in.horseBeside && RiderFitness::LameLegs(horse, lame, sizeof(lame));
				in.horseElsewhere = (!loaded || distanceSq > kWhistleHintDistance * kWhistleHintDistance)
					&& pc->parentCell && !pc->parentCell->IsInterior() && !HorseTethers::Contains(horse->refID);
			}
		}
		//0x118C6F0 is the tm toggle, it starts at 1 and tm clears it to hide the hud
		in.calm = ui && ui->currentMode == 1 && !ui->pipBoyMode && !ConsoleIsOpen() && !ConfigMenu::IsOpen()
			&& *(UInt8*)0x118C6F0 && !player.transition.phase && !pc->GetDead();
		auto missing = [&](Action action) {
			in.unavailable |= 1ull << (unsigned)action;
		};
		if (riding) {
			if (!config.boostOn) missing(Action::Boost);
			in.nuclearRack = config.fixedWing && config.nukeBay && config.nukeCapacity;
			if (!config.hasRadio) {
				missing(Action::RadioPower);
				missing(Action::RadioNext);
			}
			if (!config.driveByWeapons) {
				missing(Action::WeaponToggle);
				if (!config.weaponLow) missing(Action::Fire);
				if (!config.fixedWing && !SightView::HasGunSight(config)) missing(Action::Aim);
				missing(Action::Reload);
			}
			if (!DrivingWeapons::PayloadFitted(config)) missing(Action::Payload);
			if (!HasHeadlights(config) && !UsesRotorcraftPresentation(config)) missing(Action::Lights);
			if (config.fixedWing && Plane::FixedGear()) missing(Action::LandingGear);
			if (!Dynamite::Running()) missing(Action::Throw);
			if ((ride == RideControls::Ride::Car || ride == RideControls::Ride::Motorbike || ride == RideControls::Ride::Bicycle
					|| ride == RideControls::Ride::Boat)
				&& SoundDisabled(config.sndHorn)) missing(Action::Horn);
		}
		if (ride == RideControls::Ride::Parachute && !ChuteStocked()) missing(Action::Exit);
		if (riding) {
			if (ride == RideControls::Ride::Motorbike) {
				if (player.motorcyclePitch.raised) Hints::Used("moto.wheelie");
				if (player.motorcyclePitch.stoppie) Hints::Used("moto.stoppie");
				if (player.dynamics.donut.active) Hints::Used("moto.burnout");
			}
			if (ride == RideControls::Ride::Bicycle && player.cyclePresentation.wheelieTime > 0.3f) Hints::Used("bike.wheelie");
			if (ride == RideControls::Ride::Skateboard && player.deckRide.manualTime > 0.3f) Hints::Used("deck.manual");
			if (ride == RideControls::Ride::Hoverbike && player.hoverDodge.active) Hints::Used("hover.dodge");
			if (ride == RideControls::Ride::Balloon) {
				if (RideControls::Held(Action::MoveLeft) || RideControls::Held(Action::MoveRight)) Hints::Used("balloon.turn");
				if (RideControls::Held(Action::MoveForward) || RideControls::Held(Action::MoveBack)) Hints::Used("balloon.creep");
			}
		}
		static float s_sprintHeld = 0;
		s_sprintHeld = riding && ride == RideControls::Ride::Horse && RideControls::Held(Action::Boost) ? s_sprintHeld + dt : 0;
		if (s_sprintHeld > 0.5f) Hints::Used("horse.sprint");
		if (!riding && HorseWhistleRefID()) Hints::Used("foot.whistle");
		in.crusherBed = riding && FeatureGuides::CrusherReminder(player.vehRefID);
		in.feedback = s_cfgGlobal.ridePopups && (AwardNotification::HasCard() || HorseAffinityFeedback::HasCard());
		Hints::Update(in, dt);
		Showtime::Inputs show;
		show.riding = riding;
		show.aircraft = aircraft;
		show.bomber = config.nukeBay != 0;
		show.airborne = player.airborne;
		show.airTime = player.landing.airDur;
		show.verticalSpeed = player.chassisAttitude.fVertVel;
		show.tumbling = player.rolloverPose.rollover || player.hkRollover.active;
		show.altitude = aircraft && veh ? DashboardAccess::GroundAltitude(veh) : -1.0f;
		show.fighting = pc->isInCombat;
		show.calm = in.calm;
		show.stingers = s_cfgGlobal.stingers != 0;
		show.volume = s_cfgGlobal.stingerVolume;
		show.minAir = config.slowmoMinAir;
		show.minVerticalSpeed = config.slowmoMinVz;
		Showtime::Update(show, dt);
		Records::Inputs rec;
		rec.riding = riding;
		rec.ride = ride;
		rec.vehicle = riding ? ConfigMenu::GetRiddenProfile() : 0;
		rec.x = pc->position.x;
		rec.y = pc->position.y;
		rec.z = pc->position.z;
		rec.airborne = player.airborne || (config.livingMount && player.mountJump.livingMountJumping);
		rec.tumbling = show.tumbling;
		if (NiNode* body = veh ? (NiNode*)GetVehicleNode(veh) : nullptr) {
			const NiMatrix33& rotation = body->m_transformWorld.rotate;
			rec.haveUp = true;
			rec.upX = rotation.cr[0][2];
			rec.upY = rotation.cr[1][2];
			rec.upZ = rotation.cr[2][2];
			rec.rotation = &rotation.cr[0][0];
		}
		rec.aircraft = aircraft;
		rec.engineOn = player.engineDemand.running;
		rec.altitude = show.altitude;
		rec.wheelie = player.motorcyclePitch.raised || (ride == RideControls::Ride::Bicycle && player.cyclePresentation.wheelieTime > 0.3f);
		rec.stoppie = player.motorcyclePitch.stoppie;
		rec.manual = player.deckRide.manualTime > 0.3f;
		rec.gallop = riding && config.livingMount && (player.mountGaitInput.livingMountGait >= 3 || s_sprintHeld > 0.5f);
		rec.imperial = s_cfgGlobal.speedUnits == 0;
		rec.judged = riding && JumpReadout::Active();
		Records::Update(rec, dt);
		StuntCourse::Inputs course;
		course.riding = riding && veh;
		course.aircraft = aircraft;
		course.airborne = in.airborne;
		course.imperial = rec.imperial;
		course.world = pc->parentCell ? pc->parentCell->worldSpace : nullptr;
		if (NiNode* body = veh ? (NiNode*)GetVehicleNode(veh) : nullptr) {
			const NiMatrix33& rotation = body->m_transformWorld.rotate;
			const NiVector3& at = body->m_transformWorld.translate;
			course.position = {at.x, at.y, at.z};
			course.up = {rotation.cr[0][2], rotation.cr[1][2], rotation.cr[2][2]};
		} else course.riding = false;
		StuntCourse::Update(course, dt);
		CrushArena::Inputs crush;
		crush.riding = course.riding;
		crush.crusher = course.riding && CarCrushClimb::Supports(config);
		crush.airborne = course.riding && player.airborne;
		crush.world = course.world;
		crush.position = course.riding ? CrushCourse::Vec{course.position.x, course.position.y, course.position.z}
									   : CrushCourse::Vec{pc->position.x, pc->position.y, pc->position.z};
		CrushArena::Update(crush, dt);
		BalloonField::Inputs field;
		field.balloon = course.riding && ride == RideControls::Ride::Balloon;
		field.world = course.world;
		field.position = course.riding ? BalloonCourse::Vec{course.position.x, course.position.y, course.position.z}
									   : BalloonCourse::Vec{pc->position.x, pc->position.y, pc->position.z};
		BalloonField::Update(field, dt);
		StuntDiagnostics::Update(dt);
		HorseIntroduction::Update(in, dt);
		if (pc == PlayerCharacter::GetSingleton())
			FeatureGuides::Update(in, pc, riding ? player.vehRefID : 0, config.partsProfile, dt);
	}

}
