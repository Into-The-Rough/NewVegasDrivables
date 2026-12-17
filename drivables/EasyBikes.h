#pragma once

#include "dynamics/EasyRoads.h"
#include "drivables/DeckSlopeRuntime.h"

//include after drivables/CoreState.h
namespace Drivables::EasyBikes {
	//two wheels under a rider whose balance is not the ride's own game
	inline bool Bike(const Config& c)
	{
		return (c.motorcycle || c.bicycle) && !c.hoverBike && !c.deckPropulsion && !(c.riderBalanceLimitG > 0);
	}

	//the player rides this session's bike with easy roads on
	inline bool Active()
	{
		return s_cfgGlobal.easyRoads && s_cur == &s_playerSession && s_cur->driving && !s_aiDriving && !s_cur->passiveMotion
			&& Bike(s_cfg);
	}

	//the bike's tilt is held to the ground unless the rider has it in a wheelie, a hop or a turn on a lip
	inline bool Hold()
	{
		return Active() && !s_cur->motorcyclePitch.leanBack && !s_cur->motorcyclePitch.gestureArmed
			&& !(s_cur->cyclePresentation.wheelieTime > 0) && !DeckSlopeRuntime::Turning() && !DeckSlopeRuntime::AirHeld();
	}

	//arcade's rider assists while active, the ride's own preset otherwise
	inline UInt32 Preset(const Config& c)
	{
		return Active() && Bike(c) ? (UInt32)DrivingDynamics::kHandlingArcade : c.handlingPreset;
	}

	//an impact throws an exposed rider, on an easy bike it costs speed and the rider stays on
	inline bool Thrown(float strength)
	{
		return !Active() && strength >= EasyRoads::kRiderThrow;
	}
}
