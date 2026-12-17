#pragma once

#include "Config.h"
#include "RideControlsPolicy.h"

namespace Drivables::RideKeyBindings {
	struct KeyAction {
		UInt32 Config::* member;
		RideControls::Action action;
	};

	inline constexpr KeyAction kKeyActions[] = {
		{&Config::keyHandbrake, RideControls::Action::Handbrake},
		{&Config::keyBoost, RideControls::Action::Boost},
		{&Config::keyAirLeanForward, RideControls::Action::AirLeanForward},
		{&Config::keyAirLeanBack, RideControls::Action::AirLeanBack},
		{&Config::keyHorn, RideControls::Action::Horn},
		{&Config::keyLights, RideControls::Action::Lights},
		{&Config::keyRadioToggle, RideControls::Action::RadioPower},
		{&Config::keyRadioNext, RideControls::Action::RadioNext},
		{&Config::keyLookBack, RideControls::Action::LookBack},
		{&Config::keyIgnition, RideControls::Action::Ignition},
		{&Config::keyReset, RideControls::Action::Recover},
		{&Config::keyWeaponToggle, RideControls::Action::WeaponToggle},
		{&Config::keyLandingGear, RideControls::Action::LandingGear},
		{&Config::keyCruise, RideControls::Action::Cruise},
		{&Config::keyFlare, RideControls::Action::Flare},
		{&Config::keyHorseWhistle, RideControls::Action::HorseCare},
		{&Config::keyWork, RideControls::Action::Work},
		{&Config::keyThermal, RideControls::Action::Thermal},
		{&Config::keyPayload, RideControls::Action::Payload},
		{&Config::keyTrimToggle, RideControls::Action::TrimToggle},
		{&Config::keyTrimUp, RideControls::Action::TrimUp},
		{&Config::keyTrimDown, RideControls::Action::TrimDown},
		{&Config::keyTrimIn, RideControls::Action::TrimIn},
		{&Config::keyTrimOut, RideControls::Action::TrimOut},
		{&Config::keyTrimReset, RideControls::Action::TrimReset},
	};

	inline RideControls::Action ActionFor(UInt32 Config::* member)
	{
		for (const auto& key : kKeyActions)
			if (key.member == member) return key.action;
		return RideControls::Action::Count;
	}

	inline void Apply(Config& mounted, const Config& loaded)
	{
		for (const auto& key : kKeyActions) mounted.*key.member = loaded.*key.member;
	}
}
