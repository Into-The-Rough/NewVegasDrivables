#pragma once

namespace Drivables::RaceSettings
{
	enum Setting : unsigned {
		Opponents,
		Laps,
		PlayerCar,
		Catchup,
		Slipstream,
		Obstacles,
		Raiders,
		LoadRoad,
		CheckpointBeep,
		CountdownBeep,
		Announcer,
		AnnouncerVolume,
		CrowdVolume,
		CrowdDensity,
		CrowdFigures,
		Count
	};
	enum Kind : unsigned { Slider, Choice, Toggle };
	struct Definition {
		const char* key;
		const char* label;
		const char* description;
		Kind kind;
		unsigned minimum, maximum, step, initial;
		const char* const* choices;
	};
	inline constexpr const char* kPlayerCarChoices[]={"Hotrod","Highwayman","Patrol Car","Corvega","Type 736 Buggy","Death Car","Old Rusty"};
	inline constexpr const char* kObstaclesChoices[]={"Off","Light","Normal","Heavy"};
	inline constexpr const char* kRaidersChoices[]={"Off","Light","Normal","Heavy"};
	inline constexpr const char* kCrowdDensityChoices[]={"Sparse","Normal","Packed"};
	inline constexpr const char* kAnnouncerChoices[] = {"Off", "Sparse", "Normal", "Chatty"};
	//the announcer is on and on the menu in developer builds only, elsewhere the ini alone turns it on
#if DRIVABLES_BUILD_MODE == 0
	inline constexpr unsigned kAnnouncerInitial = 2, kAnnouncerRows = 2;
#else
	inline constexpr unsigned kAnnouncerInitial = 0, kAnnouncerRows = 0;
#endif
	inline constexpr Definition kDefinitions[] = {
		{"iOpponents", "Opponents", "Up to seven opponents: Easy Pete, Sunny Smiles, Chet, Trudy, Doc Mitchell, Boone and Cass. Eight racers including you. Random cars and personalities. Applies next race.", Slider, 1, 7, 1, 7, nullptr},
		{"iLaps", "Laps", "Number of laps when starting from the race board. Applies next race. An explicit console lap count overrides this.", Slider, 1, 10, 1, 2, nullptr},
		{"iPlayerCar", "Player car", "Your loan car for the next race. Hotrod is the default, with stronger acceleration than Old Rusty. Start on foot to borrow this car; starting while driving keeps your current car. Changing this during a race applies next race.", Choice, 0, 6, 1, 0, kPlayerCarChoices},
		{"bLightCatchup", "Light catch-up", "Up to 6% extra target pace for opponents well behind you. Builds gradually; does not slow the leader.", Toggle, 0, 1, 1, 1, nullptr},
		{"bSlipstream", "Slipstreaming", "Follow a moving rival closely to reduce air resistance. The HUD bar shows your slipstream strength. Opponents receive the same benefit.", Toggle, 0, 1, 1, 1, nullptr},
		{"iObstacles", "Track debris", "Debris partly blocks the racing lanes; opponents plan around it. Light / Normal / Heavy: Nuka-Cola Speedway has 3 / 10 / 16 groups; Mojave Oval has 3 / 6 / 9. Applies next race.", Choice, 0, 3, 1, 2, kObstaclesChoices},
		{"iRaiders", "Roadside raiders", "Pairs of riflemen around the lap. Light / Normal / Heavy: Nuka-Cola Speedway has 4 / 14 / 28 raiders; Mojave Oval has 4 / 10 / 16. Killed raiders use normal cell respawning. Applies next race.", Choice, 0, 3, 1, 2, kRaidersChoices},
		{"bLoadDistantRoad", "Load distant road", "Loads road and course scenery ahead of you and opponents beyond the normal loaded area. Larger fields load more cells. Applies next race.", Toggle, 0, 1, 1, 1, nullptr},
		{"bCheckpointBeep", "Checkpoint beep", "Plays a short vanilla confirmation sound when you pass the next checkpoint or finish line in order.", Toggle, 0, 1, 1, 1, nullptr},
		{"bCountdownBeep", "Countdown beeps", "Three beeps for 3, 2, 1 and a higher GO tone.", Toggle, 0, 1, 1, 1, nullptr},
		{"iAnnouncer", "Announcer", "Oliver Swanick calls the race over the tannoy. Sparse, Normal and Chatty let him make about 3, 5 or 7 calls a minute, the lead changes, the last lap and the finish always get through. His lines show as subtitles when the game's general subtitles are on.", Choice, 0, 3, 1, kAnnouncerInitial, kAnnouncerChoices},
		{"iAnnouncerVolume", "Announcer volume", "How loud the announcer is. Zero turns him off.", Slider, 0, 100, 5, 80, nullptr},
		{"iCrowdVolume", "Crowd volume", "Crowd ambience near the start/finish area, a cheer at GO and varied cheers as racers finish. Fades with distance. Set to zero to mute crowd sounds.", Slider, 0, 100, 5, 65, nullptr},
		{"iCrowdDensity", "Crowd size", "How many spectators come out. The grandstand fills first, then the corners and the start, then the roadside. Sparse / Normal / Packed: about 2500 / 5000 / 8000 people.", Choice, 0, 2, 1, 1, kCrowdDensityChoices},
		{"iCrowdFigures", "Crowd detail", "How many of the nearest spectators are drawn as full animated figures, the rest are flat sprites. Figures are costly, most of all at night under the race floodlights. Zero draws sprites only.", Slider, 0, 160, 8, 48, nullptr},
	};
	static_assert(sizeof(kDefinitions)/sizeof(kDefinitions[0])==Count);
	struct Values { unsigned value[Count]{}; };
	inline unsigned Normalize(unsigned index, unsigned value)
	{
		const auto& def=kDefinitions[index];
		if ((index == CrowdVolume || index == AnnouncerVolume) && static_cast<int>(value) < 0) return 0;
		if (def.kind==Toggle) return value!=0;
		if (index==PlayerCar && value>def.maximum) return def.initial;
		if (value<def.minimum) return def.minimum;
		return value>def.maximum ? def.maximum : value;
	}
	inline bool Valid(const Values& values)
	{
		for (unsigned i=0;i<Count;++i)
			if (values.value[i]<kDefinitions[i].minimum || values.value[i]>kDefinitions[i].maximum) return false;
		return true;
	}
}
