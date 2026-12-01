#include "commands/JourneyCommands.h"
#include "drivables/ArcPilot.h"
#include "nvse/PluginAPI.h"
#include "nvse/CommandTable.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/JourneyContent.h"
#include "drivables/PatrolRoads.h"
#include "drivables/RideApi.h"
#include "drivables/RiderJourneys.h"
#include "drivables/SceneApi.h"
#include "drivables/SpawnSafety.h"
#include "drivables/Traffic.h"
#include "drivables/TrafficDraw.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/Log.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <string>

namespace Drivables {
	static NVSEScriptInterface* s_journeyScript = nullptr;
	constexpr UInt32 kNoTrip = 0xFFFFFFFF;
	//the plugin's own rusty bicycle and the list traffic riders are drawn from
	constexpr UInt32 kRustyBicycleLocal = 0x000AE6, kTrafficDriversLocal = 0x000B51;
	constexpr ParamInfo kParams_StartJourney[] = {{"trip", kParamType_Integer, 1}, {"direction", kParamType_Integer, 1},
		{"ride base", kParamType_AnyForm, 1}, {"along", kParamType_Float, 1}, {"rider base", kParamType_AnyForm, 1}};
	DEFINE_COMMAND_PLUGIN(DrvStartJourney, 0, kParams_StartJourney);
	constexpr UInt32 kNoRoad = 0xFFFFFFFF;
	constexpr float kNoAlong = -1;
	constexpr float kListReach = 12000;
	constexpr ParamInfo kParams_StartPatrol[] = {{"road", kParamType_Integer, 1}, {"direction", kParamType_Integer, 1},
		{"ride base", kParamType_AnyForm, 1}, {"along", kParamType_Float, 1}, {"rider base", kParamType_AnyForm, 1}};
	DEFINE_COMMAND_PLUGIN(DrvStartPatrol, 0, kParams_StartPatrol);
	constexpr ParamInfo kParams_ArcPilot[] = {{"on", kParamType_Integer, 1}};
	DEFINE_COMMAND_PLUGIN(DrvArcPilot, 0, kParams_ArcPilot);
	DEFINE_COMMAND_PLUGIN(DrvTrafficDraw, 0, kParams_ArcPilot);

	static void JourneyConsole(const char* format, ...)
	{
		//gameapi.cpp is not linked, native print takes format + va_list, ret 8
		auto* console = CdeclCall<ConsoleManager*>(0x71B160, false);
		if (!console) return;
		va_list args;
		va_start(args, format);
		ThisCall(0x71D0A0, console, format, args);
		va_end(args);
	}

	//with no trip the trips in reach are listed, with one a rider starts it from its first stop, or from its last with direction 1,
	//or that many units along the road, below zero that far short of its end
	bool Cmd_DrvStartJourney_Execute(COMMAND_ARGS)
	{
		*result = 0;
		UInt32 trip = kNoTrip, direction = 0;
		TESForm* ride = nullptr;
		TESForm* riderBase = nullptr;
		float along = 0;
		if (!s_journeyScript || !s_journeyScript->ExtractArgsEx(EXTRACT_ARGS_EX, &trip, &direction, &ride, &along, &riderBase)) return true;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return true;
		if (trip == kNoTrip) {
			unsigned shown = 0;
			for (unsigned i = 0; i < JourneyContent::Count(); ++i) {
				const auto& t = JourneyContent::At(i);
				if (!t.valid || !t.bounded) continue;
				float reach = std::hypot((std::max)({t.low[0] - player->position.x, 0.0f, player->position.x - t.high[0]}),
					(std::max)({t.low[1] - player->position.y, 0.0f, player->position.y - t.high[1]}));
				if (reach > 12000) continue;
				JourneyConsole("%u  %s  (wheeled to %.0f, mounts %s)", i, t.name.c_str(), t.rideHalfWidth, t.mounts ? "yes" : "no");
				++shown;
			}
			JourneyConsole(shown ? "DrvStartJourney <trip> [0 from its first place, 1 from its last] [ride base] [units along, below 0 short of the end] [rider base]"
								 : "DrvStartJourney: no journey road is within reach of here.");
			return true;
		}
		if (!JourneyContent::At(trip).valid) {
			JourneyConsole("DrvStartJourney: there is no usable trip %u. DrvStartJourney alone lists the ones in reach.", trip);
			return true;
		}
		//the spawn may load roads and move the trip table, what is said of the trip is taken first
		const std::string name = JourneyContent::At(trip).name;
		const unsigned quest = JourneyContent::At(trip).quest;
		if (!ride) ride = LookupForm(SharedVehicleForm(kRustyBicycleLocal));
		if (!riderBase) riderBase = LookupForm(SharedVehicleForm(kTrafficDriversLocal));
		RiderJourneys::Start start{trip, direction ? 1u : 0u, along};
		unsigned rider = 0;
		const char* error = nullptr;
		if (!RiderJourneys::Spawn(quest, ride, riderBase, true, rider, &error, nullptr, &start)) {
			Log("DrvStartJourney refused: %s", error ? error : "no reason");
			JourneyConsole("DrvStartJourney: %s", error ? error : "refused.");
			return true;
		}
		*result = 1;
		JourneyConsole("DrvStartJourney: rider %08X starts %s%s%s.", rider, name.c_str(), direction ? ", from its last place" : "", along ? ", part way along" : "");
		return true;
	}

	//with no road the patrol roads in reach are listed with the along nearest the player, with one a rider starts on it at that
	//along, or at the one given, riding the forward way, or the other with direction 1
	bool Cmd_DrvStartPatrol_Execute(COMMAND_ARGS)
	{
		*result = 0;
		UInt32 road = kNoRoad, direction = 0;
		TESForm* ride = nullptr;
		TESForm* riderBase = nullptr;
		float along = kNoAlong;
		if (!s_journeyScript || !s_journeyScript->ExtractArgsEx(EXTRACT_ARGS_EX, &road, &direction, &ride, &along, &riderBase)) return true;
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return true;
		const UInt32 count = PatrolRoads::Count();
		if (road == kNoRoad) {
			unsigned shown = 0;
			for (UInt32 i = 0; i < count; ++i) {
				float nearest = 0, reach = 0;
				if (!PatrolRoads::Nearest(i, player->position, &nearest, &reach) || reach > kListReach) continue;
				JourneyConsole("%u  %s  (%.0f long, nearest here at %.0f, %.0f away)", i, PatrolRoads::RoadName(i), PatrolRoads::Roads()[i].length,
					nearest, reach);
				++shown;
			}
			JourneyConsole(shown ? "DrvStartPatrol <road> [0 the forward way, 1 the other] [ride base] [units along, the nearest here when left out] [rider base]"
								 : "DrvStartPatrol: no patrol road is within reach of here.");
			return true;
		}
		float reach = 0, nearest = 0;
		if (!PatrolRoads::Nearest(road, player->position, &nearest, &reach)) {
			JourneyConsole("DrvStartPatrol: there is no usable road %u. DrvStartPatrol alone lists the ones in reach.", road);
			return true;
		}
		if (along < 0) along = nearest;
		if (!ride) ride = LookupForm(SharedVehicleForm(kRustyBicycleLocal));
		if (!riderBase) riderBase = LookupForm(SharedVehicleForm(kTrafficDriversLocal));
		PatrolRoads::Placement place;
		const char* error = nullptr;
		UInt32 vehicle = 0, rider = 0;
		if (!ride || !riderBase) error = "the ride or rider base is missing.";
		else if (!PatrolRoads::PlaceAt(road, direction ? 1 : 0, along, &place)) error = "the road has no lane point there.";
		else if (!PatrolRoads::Access(place).AllowsWay(RouteAccess::VehicleClass(ride->refID), place.direction)) error = "the road does not admit that ride that way.";
		else {
			//town streets included, as a road patrol starts anywhere along its road
			SpawnSafety::Begin(false, false);
			Traffic::SpawnOptions options;
			options.clearSearch = PatrolRoads::kClearSearch;
			options.exactFootprint = true;
			options.groundTilt = PatrolRoads::kGroundTilt;
			options.destination = SpawnSafety::DestinationAt(place.destinationID);
			if (!Traffic::SpawnRide(place.at, place.heading, ride, riderBase, 0, 0, false, &vehicle, &rider, &options)) error = "the ride could not be placed there, the log names why.";
			else if (!PatrolRoads::Bind(vehicle, place)) {
				StopRideByVehicle(vehicle, false);
				error = "the road refused the ride.";
			}
		}
		if (error) {
			Log("DrvStartPatrol refused: %s", error);
			JourneyConsole("DrvStartPatrol: %s", error);
			return true;
		}
		*result = 1;
		JourneyConsole("DrvStartPatrol: ride %08X, rider %08X, starts %s at %.0f%s.", vehicle, rider, PatrolRoads::RoadName(road), along,
			direction ? ", the other way" : "");
		return true;
	}

	//patrol rides steer by the arc pilot with 1, as they do unless told, by the lanes with 0, with nothing it says which
	bool Cmd_DrvArcPilot_Execute(COMMAND_ARGS)
	{
		UInt32 on = 2;
		if (!s_journeyScript || !s_journeyScript->ExtractArgsEx(EXTRACT_ARGS_EX, &on)) return true;
		if (on < 2) ArcPilot::Enable(on != 0);
		*result = ArcPilot::Enabled();
		Log("DrvArcPilot: patrol and trip rides steer by %s", ArcPilot::Enabled() ? "the arc pilot" : "the lanes and the trip follower");
		JourneyConsole("DrvArcPilot: patrol and trip rides steer by %s.", ArcPilot::Enabled() ? "the arc pilot" : "the lanes and the trip follower");
		return true;
	}

	//each road rider's aim, path and what stands in its way are drawn over the game with 1, not with 0, with nothing it says which
	bool Cmd_DrvTrafficDraw_Execute(COMMAND_ARGS)
	{
		UInt32 on = 2;
		if (!s_journeyScript || !s_journeyScript->ExtractArgsEx(EXTRACT_ARGS_EX, &on)) return true;
		if (on < 2) TrafficDraw::Enable(on != 0);
		*result = TrafficDraw::Enabled();
		JourneyConsole("DrvTrafficDraw: the riders' view is %s.", TrafficDraw::Enabled() ? "drawn" : "off");
		return true;
	}

	bool RegisterJourneyCommands(const NVSEInterface* nvse)
	{
		s_journeyScript = (NVSEScriptInterface*)nvse->QueryInterface(kInterface_Script);
		if (!s_journeyScript) return false;
		nvse->SetOpcodeBase(0x40F4);
		bool ok = nvse->RegisterCommand(&kCommandInfo_DrvStartJourney);
		ok = nvse->RegisterCommand(&kCommandInfo_DrvStartPatrol) && ok;
		ok = nvse->RegisterCommand(&kCommandInfo_DrvArcPilot) && ok;
		ok = nvse->RegisterCommand(&kCommandInfo_DrvTrafficDraw) && ok;
		Log("journey debug commands %s at 0x40F4", ok ? "registered" : "FAILED");
		return ok;
	}
}
