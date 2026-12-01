#pragma once

#include "RecordsPolicy.h"
#include "../dynamics/JumpJudge.h"
#include "../dynamics/LoopJudge.h"
#include <cmath>
#include <cstdint>

//what a stunt is worth in xp: its size for the ride type that did it, how cleanly it landed, how often
//that stunt has been done before, and the records it broke. small by design, a whole stunt pays at most kMost
namespace Drivables::StuntXPPolicy
{
	using RideControls::Ride;
	using RecordsPolicy::Stat;

	constexpr unsigned kBands = 5;
	//the payout of each size band
	constexpr float kLadder[kBands] = { 5, 10, 20, 35, 50 };
	constexpr float kMost = 50;
	//beating the best the ride type ever managed, and beating only this vehicle's best
	constexpr float kTypeRecord = 15, kVehicleRecord = 3;
	//each repeat of a stunt in the same band halves it, never below this share of the first payout
	constexpr float kRepeatShare = 0.5f, kRepeatFloor = 0.1f;
	//a stat with no card of its own counts as a record once it beats the best by this share and this much
	constexpr float kQuietMargin = 0.1f, kQuietMinGain = 800.0f;
	//one-off payouts as a ride type's total distance passes each mark, in metres
	constexpr unsigned kMilestones = 4;
	constexpr float kMilestoneMetres[kMilestones] = { 1609.34f, 16093.4f, 80467.0f, 160934.0f };
	constexpr float kMilestoneXP[kMilestones] = { 10, 20, 35, 50 };
	//finishing a timed course, and a podium place in a race, before repeats
	constexpr float kHoopCourse = 40, kPylonLap = 30;
	//a crush line with every car flattened, and a car tower climbed to the top
	constexpr float kCrushLine = 30, kCarTower = 30;
	//taking the prize off the key pole, whatever the time
	constexpr float kKeyGrab = 30;
	constexpr float kPodium[3] = { 50, 30, 20 };

	//a value reaching at[i] earns band i+1, a zero is reached by any value. lower-better stats count down
	struct Bands { float at[kBands]; };

	//how far and high each kind of ride can throw itself, so the top band is huge for that ride
	enum class Build : uint8_t { Road, Light, Horse, Hopper, Hover, Heavy, Count };

	inline Build BuildOf(Ride ride)
	{
		switch (ride) {
		case Ride::Bicycle: case Ride::Skateboard: return Build::Light;
		case Ride::Horse: return Build::Horse;
		case Ride::Hopper: return Build::Hopper;
		case Ride::Hoverbike: return Build::Hover;
		case Ride::Tank: return Build::Heavy;
		default: return Build::Road;
		}
	}

	struct BuildBands { Bands airtime, height, length, drop, impact; };

	//seconds, metres, metres, metres, metres per second
	constexpr BuildBands kBuilds[(unsigned)Build::Count] = {
		{ { 1, 2, 3, 4.5f, 6.5f }, { 2, 4, 7, 12, 20 }, { 10, 20, 35, 60, 100 }, { 3, 6, 10, 16, 25 }, { 10, 15, 22, 30, 40 } },
		{ { 0.6f, 1.1f, 1.7f, 2.5f, 3.5f }, { 1, 2, 3.5f, 5.5f, 8 }, { 4, 8, 14, 22, 35 }, { 2, 4, 6, 9, 14 }, { 6, 9, 13, 18, 25 } },
		{ { 0.5f, 0.8f, 1.1f, 1.5f, 2 }, { 1, 1.6f, 2.3f, 3, 4 }, { 3, 5, 7, 9, 12 }, { 2, 3.5f, 5, 7, 10 }, { 6, 9, 13, 18, 25 } },
		{ { 1, 2, 3, 4, 5.5f }, { 3, 6, 10, 15, 22 }, { 6, 12, 20, 30, 45 }, { 4, 8, 12, 18, 26 }, { 10, 15, 22, 30, 40 } },
		{ { 1.5f, 3, 4.5f, 6, 8 }, { 3, 6, 10, 16, 25 }, { 15, 30, 50, 80, 120 }, { 4, 8, 14, 20, 30 }, { 10, 15, 22, 30, 40 } },
		{ { 0.6f, 1.2f, 2, 3, 4.5f }, { 1, 2, 4, 7, 12 }, { 5, 10, 20, 35, 60 }, { 2, 4, 7, 11, 17 }, { 6, 10, 15, 20, 28 } },
	};

	//stats that are hard on any ride they apply to
	constexpr Bands kTurns = { { 0, 0, 1, 2, 3 } };
	constexpr Bands kSpin = { { 180, 360, 540, 720, 1080 } };
	constexpr Bands kKickflips = { { 1, 3, 6, 10, 20 } };
	constexpr Bands kBalance = { { 2, 4, 7, 12, 20 } };
	constexpr Bands kStoppie = { { 1, 2, 3.5f, 5, 8 } };
	constexpr Bands kGlide = { { 5, 10, 20, 40, 60 } };
	constexpr Bands kLowestPull = { { 30, 20, 12, 8, 5 } };
	constexpr Bands kAerobatics = { { 1, 2, 3, 5, 8 } };
	constexpr Bands kInverted = { { 3, 6, 10, 16, 25 } };
	constexpr Bands kTrucks = { { 1, 2, 3, 4, 6 } };
	constexpr Bands kCrashDamage = { { 10, 25, 45, 70, 100 } };
	constexpr Bands kCrashRolls = { { 1, 2, 3, 5, 8 } };
	//loop height in metres, the two Thunderdome loops stand about 17 and 29 m
	constexpr Bands kLoop = { { 5, 8, 12, 16, 25 } };
	//cars flattened in one crush run, and a crush pit's score
	constexpr Bands kCarsCrushed = { { 1, 3, 5, 8, 12 } };
	constexpr Bands kCrushPit = { { 2, 4, 7, 10, 14 } };
	//a balloon flight's seconds and metres from where it lifted off, its touchdown sink in metres per second
	//and how near the cross it came down, in metres
	constexpr Bands kBalloonFlight = {{60, 180, 420, 900, 1800}};
	constexpr Bands kBalloonDistance = {{250, 750, 1500, 3000, 6000}};
	constexpr Bands kSoftLanding = {{1.5f, 1.0f, 0.6f, 0.35f, 0.2f}};
	constexpr Bands kFlyIn = {{20, 10, 5, 2.5f, 1}};
	//a skateboard combo's score
	constexpr Bands kCombo = {{300, 800, 2000, 4000, 8000}};

	//null for a stat that pays only when it sets a record: speed, distance and harming people
	inline const Bands* StatBands(Ride ride, Stat stat)
	{
		const BuildBands& build = kBuilds[(unsigned)BuildOf(ride)];
		switch (stat) {
		case Stat::Airtime: return &build.airtime;
		case Stat::JumpHeight: return &build.height;
		case Stat::LongestJump: return &build.length;
		case Stat::BiggestDrop: return &build.drop;
		case Stat::CrashImpact: return &build.impact;
		case Stat::Flips: case Stat::BarrelRolls: return &kTurns;
		case Stat::Spin: return &kSpin;
		case Stat::Kickflips: return &kKickflips;
		case Stat::Wheelie: case Stat::Manual: return &kBalance;
		case Stat::Stoppie: return &kStoppie;
		case Stat::Glide: return &kGlide;
		case Stat::LowestPull: return &kLowestPull;
		case Stat::PlaneRolls: case Stat::PlaneLoops: return &kAerobatics;
		case Stat::Inverted: return &kInverted;
		case Stat::TrucksCleared: return &kTrucks;
		case Stat::CrashDamage: return &kCrashDamage;
		case Stat::CrashRolls: return &kCrashRolls;
		case Stat::CarsCrushed: return &kCarsCrushed;
		case Stat::CrushPit: return &kCrushPit;
		case Stat::BalloonFlight: return &kBalloonFlight;
		case Stat::BalloonDistance: return &kBalloonDistance;
		case Stat::SoftLanding: return &kSoftLanding;
		case Stat::FlyIn: return &kFlyIn;
		case Stat::BestCombo: return &kCombo;
		default: return nullptr;
		}
	}

	//the band a value reaches, 0 for none
	inline unsigned Band(const Bands& bands, float value, bool lowerBetter)
	{
		if (!std::isfinite(value) || value <= 0) return 0;
		unsigned band = 0;
		for (unsigned i = 0; i < kBands; i++)
			if (lowerBetter ? bands.at[i] > 0 && value <= bands.at[i] : value >= bands.at[i]) band = i + 1;
		return band;
	}

	inline float JumpGrade(JumpJudge::Grade grade)
	{
		switch (grade) {
		case JumpJudge::kPerfect: return 1;
		case JumpJudge::kClean: return 0.8f;
		case JumpJudge::kRough: return 0.5f;
		case JumpJudge::kBarely: return 0.25f;
		default: return 0;
		}
	}

	inline float LoopGrade(LoopJudge::Grade grade)
	{
		return grade == LoopJudge::kClean ? 1 : grade == LoopJudge::kScraped ? 0.7f : 0.5f;
	}

	inline float Repeat(unsigned done)
	{
		float share = 1;
		for (unsigned i = 0; i < done && share > kRepeatFloor; i++) share *= kRepeatShare;
		return share < kRepeatFloor ? kRepeatFloor : share;
	}

	//a stunt worth anything pays at least 1
	inline float FeatValue(float base, float grade, unsigned done)
	{
		float value = base * grade * Repeat(done);
		if (!std::isfinite(value) || value <= 0) return 0;
		return value < 1 ? 1 : value;
	}

	inline unsigned Total(float best, float records)
	{
		float total = best + records;
		if (!std::isfinite(total) || total < 0.5f) return 0;
		return (unsigned)(std::fmin(total, kMost) + 0.5f);
	}

	inline bool QuietRecord(float previous, float value)
	{
		return previous > 0 && value >= previous * (1 + kQuietMargin) && value >= previous + kQuietMinGain;
	}

	//the vehicle sheet beats its own best by the stat's card margin
	inline bool VehicleRecord(Stat stat, float previous, float value)
	{
		const RecordsPolicy::StatDef& def = RecordsPolicy::kStats[(unsigned)stat];
		if (!(previous > 0) || def.quiet) return false;
		return def.lowerBetter ? value <= previous * (1 - def.margin) && value <= previous - def.minGain
			: value >= previous * (1 + def.margin) && value >= previous + def.minGain;
	}

	inline uint32_t Key(uint32_t kind, uint32_t a, uint32_t b)
	{
		uint32_t hash = 2166136261u;
		for (uint32_t word : { kind, a, b })
			for (unsigned i = 0; i < 4; i++) hash = (hash ^ ((word >> (i * 8)) & 0xFF)) * 16777619u;
		return hash ? hash : 1;
	}

	inline uint32_t NameHash(const char* name)
	{
		uint32_t hash = 2166136261u;
		for (; name && *name; name++) hash = (hash ^ (uint8_t)*name) * 16777619u;
		return hash;
	}

	enum KeyKind : uint32_t { kStatKey = 1, kLoopKey, kPieceKey, kRaceKey };

	inline uint32_t StatKey(Ride ride, Stat stat, unsigned band) { return Key(kStatKey, (uint32_t)ride << 8 | (uint32_t)stat, band); }
}
