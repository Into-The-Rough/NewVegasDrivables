#pragma once
#include "dynamics/RoadSectionFollow.h"
#include "src/LaneRoad.h"
#include <string>

namespace Drivables::JourneyContent
{
	//a stop is a place: the markers are shared references moved there when the trip is chosen
	struct Stop { unsigned parking = 0, activity = 0, anchor = 0; float seconds = 90; float parkingAt[3] = {}, activityAt[3] = {}; };
	struct Trip
	{
		unsigned quest = 0, world = 0, revision = 0, index = 0;
		Stop stops[2];
		RoadSectionFollow::Route roads[2];
		//each road as the lanes its pilot rides, laid by the pilot when first ridden. tried with no ready road: no lanes could be made of it
		struct Laned {
			Lanes::Road road;
			bool tried = false;
		};
		mutable Laned lanes[2];
		std::vector<double> travelSeconds[2];
		std::string name;
		//the census kind whose own riders alone ride this trip, empty for anyone's
		std::string faction;
		//the box its roads lie in, when the catalogue gives one
		float low[3] = {}, high[3] = {};
		bool bounded = false;
		//the widest wheeled ride its roads were shown to carry from end to end and whether a mount gets along them, a catalogue that says nothing carries a bicycle
		float rideHalfWidth = 35;
		bool mounts = false;
		//the catalogue it belongs to and the pace its riders keep
		unsigned line = 0;
		float cruise = 4;
		bool enabled = false, approved = false, valid = false;
	};
	//one line of trips in a world, ridden by one encounter quest: trips first to first+count-1
	struct Catalogue {
		unsigned quest = 0, world = 0, revision = 0, count = 0, first = 0;
		float cruise = 4;
		bool enabled = false, approved = false, valid = false;
	};
	//population settings from DrivablesTraffic.ini [Journeys]
	struct Settings {
		unsigned journeys = 8, loaded = 4, legsMin = 2, legsMax = 4;
		//a rider held where its road follower finds no way past seeks one round over open ground
		bool detours = true;
	};
	//loads every catalogue for this world (0 keeps whichever is loaded) and returns the one the quest rides,
	//the first when quest is 0. the pilot manifest is the fallback
	const Catalogue& Load(unsigned world, unsigned quest = 0);
	//builds every catalogued world and its trip roads at the main menu, so no spawn frame pays for them
	void Prebuild();
	const Trip& Get();
	const Trip& At(unsigned index);
	//trips of every catalogue loaded, valid or not
	unsigned Count();
	//the trip with its roads loaded, invalid when a road file fails
	const Trip& Roads(unsigned index);
	//indices of the usable trips of this quest that start or end at this settlement marker, any quest when 0
	unsigned Edges(unsigned anchor, unsigned* out, unsigned max, unsigned quest = 0);
	bool Select(unsigned index);
	const Settings& Population();
	const char* Failure();
	void Reset();
	bool ForQuest(unsigned quest);
	bool Enabled();
	bool SetEnabled(bool enabled);
	void ReloadSettings();
}
