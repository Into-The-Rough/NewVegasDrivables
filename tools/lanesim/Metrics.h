#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace Sim {
	//why a ride stood still: the plan's wait, or for a plan that said go, what Drive did about it
	enum Still : uint8_t {
		StillNone,
		StillLeader,
		StillOncoming,
		StillExit,
		StillClosed,
		StillMerge,
		StillArrived,
		StillSwept,
		StillReversing,
		StillGivenUp,
		StillContact,
		StillCount
	};

	constexpr const char* kStillNames[StillCount] = {"none", "leader", "oncoming", "exit", "closed", "merge", "arrived", "swept", "reversing", "givenup", "contact"};

	struct RideMetrics {
		uint32_t id = 0;
		std::string cls;
		int direction = 0;
		float startOwn = 0, startTime = 0, endTime = -1;
		std::string outcome = "running";
		float baseline = -1;
		float seconds = 0, still[StillCount] = {};
		float stillRun = 0, longestStill = 0, firstStill = -1;
		float exposure = 0, exposureUnheld = 0;
		float reversed = 0;
		uint32_t flips = 0, reverses = 0, turns = 0, wrongLeg = 0, locateFails = 0;
		float stillInside = 0;
		float maxOwn = 0;
	};

	struct Cost {
		double total = 0, worst = 0;
		uint64_t count = 0;
		std::vector<float> samples;

		void Add(double us)
		{
			total += us;
			worst = std::max(worst, us);
			++count;
			samples.push_back(float(us));
		}

		double Mean() const { return count ? total / count : 0; }

		double Percentile(double share)
		{
			if (samples.empty()) return 0;
			size_t k = std::min(samples.size() - 1, size_t(share * double(samples.size())));
			std::nth_element(samples.begin(), samples.begin() + k, samples.end());
			return samples[k];
		}
	};

	struct Totals {
		uint32_t collisionsVehicle = 0, collisionsStatic = 0;
		float overlapSeconds = 0;
		//touches no deeper than a brush at a crawl, the clearances were designed to allow them
		uint32_t brushes = 0, brushesStatic = 0;
		float brushSeconds = 0;
		float minSeparation = 1.0e9f;
		float conflictSeconds = 0;
		uint32_t conflicts = 0, grantExpiries = 0, grants = 0;
		float longestUnbakedSection = 0;
		//a ride held at a free section with no grant: as a stuck blocker, with both ways waiting, or neither
		float starvedStuck = 0, starvedBoth = 0, starvedOther = 0;
		//two still rides each the other's plan blocker
		float mutualSeconds = 0;
		uint32_t mutuals = 0, holdSwings = 0;
		uint32_t maxSections = 0, spawned = 0;
		Cost step, drive;
		//how far a moving body stands off the line it is held to, units, the slack every clearance in the model assumes:
		//all told, then following on a straight, following through a bend, and on a nudge, borrow or yield line
		Cost tracking, trackStraight, trackBend, trackShift;
		//shift line tracking split by whether the line jumped within kRelaidWindow, and by class
		Cost trackRelaid, trackSettled, trackHorse, trackBike, trackCar;
		uint32_t relays = 0;
		//tracking and line jumps by the plan's mode, Follow Nudge Borrow Yield Hold Recover
		Cost trackMode[6];
		uint32_t relaysMode[6] = {};
		//the body against its path, the line with the lag the model expects, all told and by mode
		Cost pathOff, pathMode[6];
		//how far the body passes from where its path foretold it one, two and three profile steps ahead
		Cost foresight[3];
		uint32_t staticsLoaded = 0, staticsOnRoad = 0, blockers = 0;
		bool staticsFile = false;
	};

	inline void WriteRide(FILE* f, const RideMetrics& m)
	{
		std::fprintf(f, "{\"id\":%u,\"class\":\"%s\",\"direction\":%d,\"startOwn\":%.0f,\"startTime\":%.2f,\"endTime\":%.2f,\"outcome\":\"%s\",", m.id,
			m.cls.c_str(), m.direction, m.startOwn, m.startTime, m.endTime, m.outcome.c_str());
		std::fprintf(f, "\"baseline\":%.2f,\"seconds\":%.2f,\"still\":{", m.baseline, m.seconds);
		for (int k = 0; k < StillCount; ++k) std::fprintf(f, "%s\"%s\":%.2f", k ? "," : "", kStillNames[k], m.still[k]);
		std::fprintf(f, "},\"longestStill\":%.2f,\"firstStill\":%.2f,\"exposure\":%.2f,\"exposureUnheld\":%.2f,\"reversed\":%.0f,", m.longestStill, m.firstStill,
			m.exposure, m.exposureUnheld, m.reversed);
		std::fprintf(f, "\"flips\":%u,\"reverses\":%u,\"turns\":%u,\"wrongLeg\":%u,\"locateFails\":%u,\"stillInside\":%.2f,\"maxOwn\":%.0f}", m.flips, m.reverses, m.turns, m.wrongLeg,
			m.locateFails, m.stillInside, m.maxOwn);
	}
}
