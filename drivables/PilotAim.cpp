#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameExtraData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameUI.h"
#include "drivables/RideContinuation.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/BicycleAudioState.h"
#include "audio/VehicleImpactProfile.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/Hostility.h"
#include "drivables/HudApi.h"
#include "drivables/PilotAim.h"
#include "drivables/RideApi.h"
#include "drivables/VehicleCombat.h"
#include <cmath>
#include <cstdio>

namespace Drivables::PilotAim {
	enum Kind : UInt8 {
		kNone,
		kTour,
		kMarker,
		kHunt,
		kLand
	};

	//what the pilot circles: nothing yet, where the order was given, the player's marker, a place or a hostile by id
	constexpr UInt32 kCentreNone = 0, kCentreHome = 1, kCentreMarker = 2;
	constexpr UInt8 kPending = 0xFF;
	constexpr float kTurn = 6.2831853f;
	//0x575D70 = TESObjectREFR::GetWorldspace
	constexpr UInt32 kGetWorld = 0x575D70;
	//the sdk declares these primitives in its unlinked gameapi/gameobjects translation units
	static const _ShowMessageBox Show = (_ShowMessageBox)0x703E80;
	static const _ShowMessageBox_Callback ReadButton = (_ShowMessageBox_Callback)0x5B4A70;
	static UInt8* const Button = (UInt8*)0x118C684;

	static UInt32 s_vehicleID = 0;
	static Kind s_kind = kNone;
	//the navigation is this module's: the mode it last wrote, the pilot's own cruise and brain to hand back
	static bool s_owned = false, s_priorBrain = false;
	static UInt8 s_mode = 0;
	static float s_priorCruise = 0;
	//a ride set down by an order stays this module's to send up again
	static UInt32 s_landedID = 0;
	static bool s_landedBrain = false;
	static bool s_wanted = false, s_asking = false;
	//a loaded ride and the aim its save recorded
	static UInt32 s_restoreID = 0;
	static Kind s_restoreKind = kNone;
	static UInt8 s_button = kPending;
	static float s_homeX = 0, s_homeY = 0;
	static UInt32 s_centre = kCentreNone, s_placeID = 0, s_preyID = 0;
	//the ride whose pilot has broken off, a hostile it could not get round
	static UInt32 s_brokeID = 0, s_blockedPreyID = 0;
	//the height added to get over what stopped the craft, s since it last was stopped
	static float s_clearLift = 0, s_clearClock = 0;
	static float s_seenX[kVisited] = {}, s_seenY[kVisited] = {};
	static UInt32 s_visits = 0;
	static bool s_circling = false, s_hunting = false, s_markerSet = false;
	static float s_angle = 0, s_swept = 0, s_scan = 0;

	static const VehicleSessionState* Pilot(UInt32 vehicleID)
	{
		const VehicleSessionState* bank = vehicleID ? SessionForVehicle(vehicleID) : nullptr;
		return bank && IsAiBank(bank) && bank->driving && bank->aiDriving && IsVtolAircraft(bank->cfg) ? bank : nullptr;
	}

	bool Offered(UInt32 vehicleID)
	{
		const VehicleSessionState* bank = Pilot(vehicleID);
		if (!bank) return false;
		if (s_owned && s_vehicleID == vehicleID) return bank->navigation.mode == s_mode;
		return bank->navigation.mode == kNav_Wander || bank->navigation.mode == kNav_Hold;
	}

	void Ask(UInt32 vehicleID)
	{
		if (Offered(vehicleID)) s_wanted = true;
	}

	static void Forget()
	{
		s_vehicleID = 0;
		s_kind = kNone;
		s_owned = s_wanted = s_asking = s_circling = s_hunting = s_markerSet = false;
		s_button = kPending;
		s_centre = kCentreNone;
		s_placeID = s_preyID = s_blockedPreyID = s_visits = 0;
		s_swept = s_scan = 0;
		s_clearLift = s_clearClock = 0;
	}

	float Lift(UInt32 vehicleID) { return s_owned && s_vehicleID == vehicleID ? s_clearLift : 0; }

	void Reset()
	{
		Forget();
		s_landedID = s_restoreID = s_brokeID = 0;
	}

	UInt8 Recorded(UInt32 vehicleID, UInt8& navMode, UInt32& destRefID, float& cruise)
	{
		bool owned = s_owned && s_vehicleID == vehicleID && s_kind != kNone;
		if (!owned) return s_landedID == vehicleID ? kLand : kNone;
		navMode = s_kind == kLand ? kNav_Hold : kNav_Wander;
		destRefID = 0;
		cruise = s_priorCruise;
		return s_kind;
	}

	void Restore(UInt32 vehicleID, UInt8 aim)
	{
		if (!vehicleID || aim == kNone || aim > kLand) return;
		s_restoreID = vehicleID;
		s_restoreKind = Kind(aim);
		//a ride saved set down is this module's to send up again, its pilot's brain was the wander's
		if (aim != kLand) return;
		s_landedID = vehicleID;
		s_landedBrain = true;
	}

	void Grounded(UInt32 vehicleID)
	{
		s_landedID = vehicleID;
		s_landedBrain = true;
	}

	bool Aimed(UInt32 vehicleID)
	{
		return vehicleID && ((s_owned && s_vehicleID == vehicleID && s_kind != kNone) || s_restoreID == vehicleID);
	}

	void Clear(UInt32 vehicleID)
	{
		VehicleSessionState* bank = s_owned && s_vehicleID == vehicleID ? SessionForVehicle(vehicleID) : nullptr;
		if (bank && bank->navigation.mode == s_mode) {
			bank->navigation.cruise = s_priorCruise;
			bank->navigation.destinationValid = false;
			if (s_kind == kLand) s_landedBrain = s_priorBrain;
			else {
				bank->navigation.mode = kNav_Wander;
				bank->intent.enabled = s_priorBrain;
			}
			Log("pilot aim: %08X handed back, %s", vehicleID, s_kind == kLand ? "set down and holding" : "its own wander");
		}
		Forget();
	}

	static void __cdecl Chosen()
	{
		ReadButton();
		if (s_asking) s_button = *Button;
		s_asking = false;
	}

	static void Open()
	{
		if (MessageMenu::Get() || SaveLoadWindowOpen()) return;
		s_wanted = false;
		s_asking = true;
		s_button = kPending;
		if (!Show("Give your pilot an order.", 0, 0, Chosen, 0, 0x17, 0.0f, 0.0f, "Tour the wasteland", "Fly to my map marker",
				"Hunt hostiles", "Land and wait", s_owned && s_kind != kNone ? "Carry on" : nullptr, nullptr))
			s_asking = false;
	}

	static void See(float x, float y)
	{
		s_seenX[s_visits % kVisited] = x;
		s_seenY[s_visits++ % kVisited] = y;
	}

	static void Order(VehicleSessionState& bank, TESObjectREFR* vehicle, UInt8 button)
	{
		if (button >= kLand) return;
		if (!s_owned) {
			s_owned = true;
			bool landed = s_landedID == vehicle->refID;
			s_priorBrain = landed ? s_landedBrain : bank.intent.enabled;
			s_priorCruise = bank.navigation.cruise;
			s_mode = bank.navigation.mode;
			bank.intent.enabled = false;
			bank.navigation.chaseTargetID = bank.navigation.destinationID = 0;
			bank.navigation.following = bank.navigation.holdAtDestination = false;
		}
		s_kind = Kind(button + 1);
		s_landedID = s_kind == kLand ? vehicle->refID : 0;
		s_homeX = vehicle->position.x;
		s_homeY = vehicle->position.y;
		s_centre = kCentreNone;
		s_placeID = s_preyID = 0;
		s_circling = s_hunting = s_markerSet = false;
		s_scan = 0;
		//a tour leaves where it was ordered
		if (s_kind == kTour) See(s_homeX, s_homeY);
		if (s_kind == kLand) CornerMessage("Your pilot sets down.");
		else if (s_kind == kHunt) CornerMessage("Your pilot looks for hostiles.");
		static const char* const kNames[] = {"none", "tour", "marker", "hunt", "land"};
		Log("pilot aim: %08X ordered to %s", vehicle->refID, kNames[s_kind]);
	}

	static Actor* Live(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->IsActor()) return nullptr;
		Actor* actor = (Actor*)form;
		return actor->GetDead() || actor->GetDisabled() || !actor->GetRefNiNode() ? nullptr : actor;
	}

	static float Range2(const TESObjectREFR* a, const TESObjectREFR* b)
	{
		float dx = a->position.x - b->position.x, dy = a->position.y - b->position.y;
		return dx * dx + dy * dy;
	}

	//the nearest living actor that would attack the player, kept until it is dead or left behind
	static Actor* Prey(PlayerCharacter* player, TESObjectREFR* vehicle, float dt)
	{
		Actor* prey = Live(s_preyID);
		if (prey && Range2(prey, vehicle) <= kPreyLost * kPreyLost) return prey;
		if (s_preyID) s_scan = 0;
		s_preyID = 0;
		s_scan -= dt;
		if (s_scan > 0) return nullptr;
		s_scan = kScanSeconds;
		UInt32 ids[kPreyChecked];
		float ranges[kPreyChecked];
		UInt32 kept = 0, walked = 0;
		if (ProcessManager* manager = ProcessManager::Get())
			for (auto node = manager->highActors.Head(); node && walked++ < kScanned; node = node->next) {
				Actor* actor = node->data;
				if (!actor || actor == player || actor->GetDead() || actor->GetDisabled() || !actor->GetRefNiNode()
					|| IsRegisteredVehicleActor(actor) || IsCombatSurrogate(actor->refID) || actor->refID == s_blockedPreyID) continue;
				float range = Range2(actor, vehicle);
				if (range > kPreyRange * kPreyRange) continue;
				UInt32 at = kept < kPreyChecked ? kept++ : kPreyChecked;
				while (at > 0 && range < ranges[at - 1]) {
					if (at < kPreyChecked) {
						ids[at] = ids[at - 1];
						ranges[at] = ranges[at - 1];
					}
					--at;
				}
				if (at < kPreyChecked) {
					ids[at] = actor->refID;
					ranges[at] = range;
				}
			}
		for (UInt32 i = 0; i < kept && !s_preyID; i++)
			if (Hostility::Attacks(ids[i], player->refID)) s_preyID = ids[i];
		prey = Live(s_preyID);
		if (!prey) s_preyID = 0;
		if (prey && !s_hunting) CornerMessage("Your pilot circles hostiles.");
		else if (!prey && s_hunting) CornerMessage("No more hostiles in sight.");
		if ((prey != nullptr) != s_hunting) Log("pilot aim: %s %08X", prey ? "circling hostile" : "no hostile left, last", s_preyID);
		s_hunting = prey != nullptr;
		return prey;
	}

	static bool Seen(const TESObjectREFR* place)
	{
		for (UInt32 i = 0; i < kVisited && i < s_visits; i++) {
			float dx = place->position.x - s_seenX[i], dy = place->position.y - s_seenY[i];
			if (dx * dx + dy * dy < kSeenRange * kSeenRange) return true;
		}
		return false;
	}

	//the nearest of the map's places out of sight of every spot seen lately, kept until it has been circled
	static TESObjectREFR* Place(PlayerCharacter* player, TESObjectREFR* vehicle)
	{
		TESForm* form = s_placeID ? LookupForm(s_placeID) : nullptr;
		TESObjectREFR* place = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		if (place && !place->GetDisabled()) return place;
		s_placeID = 0;
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(kGetWorld, vehicle);
		//0x9480C0 keeps the list to the map markers of the player's own worldspace
		if (!world || player->mapMarkersWorldspace != world) return nullptr;
		const char* name = nullptr;
		float best = 0;
		place = nullptr;
		for (auto node = player->mapMarkers.Head(); node; node = node->next) {
			PlayerCharacter::MapMarkerInfo* info = node->data;
			if (!info || !info->markerRef || !info->markerData || info->markerRef->GetDisabled() || Seen(info->markerRef))
				continue;
			float range = Range2(info->markerRef, vehicle);
			if (place && range >= best) continue;
			place = info->markerRef;
			best = range;
			name = info->markerData->fullName.name.m_data;
		}
		//every place seen: the tour starts over
		if (!place) {
			s_visits = 0;
			return nullptr;
		}
		s_placeID = place->refID;
		char line[96];
		snprintf(line, sizeof line, "Your pilot heads for %s.", name && *name ? name : "the next place");
		CornerMessage(line);
		Log("pilot aim: next place %08X %s, %.0f away", s_placeID, name && *name ? name : "unnamed", std::sqrt(best));
		return place;
	}

	static void Circle(UInt32 centre)
	{
		if (centre == s_centre) return;
		s_centre = centre;
		s_circling = false;
		s_swept = 0;
	}

	static void Bound(PlayerCharacter* player, TESObjectREFR* vehicle, float dt, float& x, float& y)
	{
		x = s_homeX;
		y = s_homeY;
		if (s_kind == kHunt) {
			UInt32 vehicleID = vehicle->refID;
			if (Actor* prey = Prey(player, vehicle, dt)) {
				Circle(prey->refID);
				x = prey->position.x;
				y = prey->position.y;
				return;
			}
			//a look for hostiles asks the engine about them, the ride is looked up again after it
			TESForm* form = LookupForm(vehicleID);
			if (!form || !form->GetIsReference()) return;
			vehicle = (TESObjectREFR*)form;
		}
		if (s_kind == kMarker) {
			//0x952E60 makes the ref when the marker is placed, 0x952F90 deletes it and clears the field
			TESObjectREFR* marker = player->placedMarkerRef;
			bool set = marker && ThisCall<TESWorldSpace*>(kGetWorld, marker) == ThisCall<TESWorldSpace*>(kGetWorld, vehicle);
			if (set != s_markerSet || s_centre == kCentreNone)
				CornerMessage(set ? "Your pilot heads for your map marker." : "Place a marker on your map and your pilot flies to it.");
			s_markerSet = set;
			Circle(set ? kCentreMarker : kCentreHome);
			if (set) {
				x = marker->position.x;
				y = marker->position.y;
			}
			return;
		}
		TESObjectREFR* place = Place(player, vehicle);
		Circle(place ? place->refID : kCentreHome);
		if (!place) return;
		x = place->position.x;
		y = place->position.y;
		//once round a place and the tour moves on
		if (s_swept < kTurn) return;
		See(x, y);
		s_placeID = 0;
	}

	//the craft is stopped by something on its way: the pilot climbs over it, and once it has climbed all it will gives
	//up what it flies to, before the steering it shares with the ground rides backs off too often and calls the ride wedged
	static void Blocked(RideNavigation::State& nav, const TESObjectREFR* vehicle)
	{
		nav.wander.strikes = 0;
		s_clearClock = 0;
		if (s_clearLift < kClimbMost) {
			s_clearLift += kClimbStep;
			CornerMessage("Your pilot climbs over what is in the way.");
			Log("pilot aim: %08X stopped at %.0f/%.0f/%.0f, climbing %.0f over its height", vehicle->refID, vehicle->position.x,
				vehicle->position.y, vehicle->position.z, s_clearLift);
			return;
		}
		s_clearLift = 0;
		TESForm* place = s_placeID ? LookupForm(s_placeID) : nullptr;
		if (s_kind == kHunt && s_preyID) {
			s_blockedPreyID = s_preyID;
			CornerMessage("Your pilot cannot get round them.");
		} else if (s_kind == kMarker) {
			s_kind = kTour;
			CornerMessage("Your pilot cannot reach your marker.");
		} else CornerMessage("Your pilot cannot get there and moves on.");
		//the place given up and where the craft was stopped both count as seen
		if (place && place->GetIsReference()) See(((TESObjectREFR*)place)->position.x, ((TESObjectREFR*)place)->position.y);
		See(vehicle->position.x, vehicle->position.y);
		Log("pilot aim: %08X stopped at %.0f/%.0f, place %08X hostile %08X given up", vehicle->refID, vehicle->position.x, vehicle->position.y,
			s_placeID, s_preyID);
		s_centre = kCentreNone;
		s_placeID = s_preyID = 0;
		s_circling = s_hunting = false;
	}

	//straight for the centre from afar, then round it anticlockwise from above, the left door on it
	static void Steer(RideNavigation::State& nav, const TESObjectREFR* vehicle, float x, float y)
	{
		float dx = vehicle->position.x - x, dy = vehicle->position.y - y;
		bool inside = dx * dx + dy * dy < kCircleRadius * kCircleNear * kCircleRadius * kCircleNear;
		float angle = std::atan2(dy, dx);
		if (inside && s_circling) s_swept += std::fabs(std::remainder(angle - s_angle, kTurn));
		s_circling = inside;
		s_angle = angle;
		if (inside) {
			x += std::cos(angle + kCircleLead) * kCircleRadius;
			y += std::sin(angle + kCircleLead) * kCircleRadius;
		}
		nav.mode = s_mode = kNav_Destination;
		nav.destinationID = 0;
		nav.destination.x = x;
		nav.destination.y = y;
		nav.destination.z = vehicle->position.z;
		nav.destinationValid = true;
		//the point steered for moves ahead of the craft, it is never arrived at
		nav.arriveRadius = 1.0f;
		nav.holdAtDestination = false;
		nav.cruise = inside ? kCircleMS : s_priorCruise;
	}

	void Update(UInt32 vehicleID, float dt)
	{
		//a ride given a route or ended under the aim is no longer this module's
		if (s_vehicleID && (s_vehicleID != vehicleID || !Offered(vehicleID))) Forget();
		if (!Offered(vehicleID)) return;
		VehicleSessionState* bank = SessionForVehicle(vehicleID);
		TESForm* form = LookupForm(vehicleID);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!bank || !player || !form || !form->GetIsReference()) return;
		TESObjectREFR* vehicle = (TESObjectREFR*)form;
		s_vehicleID = vehicleID;
		if (s_restoreID == vehicleID) {
			s_restoreID = 0;
			Order(*bank, vehicle, s_restoreKind - 1);
		}
		if (s_wanted && !s_asking) Open();
		if (s_button != kPending) {
			UInt8 button = s_button;
			s_button = kPending;
			Order(*bank, vehicle, button);
		}
		if (!s_owned || s_kind == kNone) return;
		if (s_kind != kLand && s_brokeID != vehicleID && bank->rotorDamageStage >= kBreakStage) {
			s_brokeID = vehicleID;
			See(vehicle->position.x, vehicle->position.y);
			s_kind = kTour;
			s_centre = kCentreNone;
			s_placeID = s_preyID = 0;
			s_circling = s_hunting = false;
			CornerMessage("Your pilot breaks off. The craft is badly damaged.");
			Log("pilot aim: %08X breaks off at damage stage %d", vehicleID, bank->rotorDamageStage);
		}
		RideNavigation::State& nav = bank->navigation;
		if (s_kind == kLand) {
			nav.mode = s_mode = kNav_Hold;
			nav.destinationValid = false;
			nav.cruise = s_priorCruise;
			return;
		}
		if (nav.wander.strikes > 0) Blocked(nav, vehicle);
		s_clearClock += dt;
		if (s_clearLift > 0 && s_clearClock >= kClimbHold) {
			s_clearLift -= kClimbStep;
			s_clearClock = 0;
		}
		float x = 0, y = 0;
		Bound(player, vehicle, dt, x, y);
		bank = Offered(vehicleID) ? SessionForVehicle(vehicleID) : nullptr;
		form = LookupForm(vehicleID);
		if (bank && form && form->GetIsReference()) Steer(bank->navigation, (TESObjectREFR*)form, x, y);
	}
}
