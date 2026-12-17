#pragma once

#include "RideControlsPolicy.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace Drivables::RecordsPolicy
{
	using RideControls::Ride;
	constexpr unsigned kRideCount = RideControls::kRideCount;

	enum class Stat : uint8_t
	{
		TopSpeed, Airtime, JumpHeight, Distance, LongestRide, Wheelie, Stoppie, Manual,
		Altitude, Dive, Glide, LowestPull, Gallop, Kickflips, Flips, Knockdowns, RunOver,
		LongestJump, BiggestDrop, BarrelRolls, Spin, CrashImpact, CrashDamage, CrashRolls,
		PlaneRolls, PlaneLoops, Inverted, HoopCourse, PylonLap, TrucksCleared, SetPieces,
		CrushLine,
		CarsCrushed,
		CrushPit,
		CarTower,
		BalloonFlight,
		BalloonDistance,
		SoftLanding,
		KeyGrab,
		FlyIn,
		BestCombo,
		Count
	};
	constexpr unsigned kStatCount = (unsigned)Stat::Count;

	enum class Unit : uint8_t {
		Speed,
		Seconds,
		Height,
		Distance,
		Count_,
		Degrees,
		Percent,
		Laptime,
		Sink
	};

	//the order stats appear in F10, independent of the saved stat order
	enum class Group : uint8_t { Speed, Air, Tricks, Crashes, Arena, Count };
	constexpr const char* kGroupLabels[(unsigned)Group::Count] = { "SPEED", "AIR", "TRICKS", "CRASHES", "ARENA" };

	constexpr uint32_t Rides(std::initializer_list<Ride> rides)
	{
		uint32_t mask = 0;
		for (Ride ride : rides) mask |= 1u << (unsigned)ride;
		return mask;
	}

	constexpr uint32_t kGround = Rides({ Ride::Car, Ride::Motorbike, Ride::Bicycle, Ride::Skateboard,
		Ride::Hopper, Ride::Horse, Ride::Hoverbike, Ride::Boat, Ride::Tank });
	constexpr uint32_t kMotor = Rides({Ride::Car, Ride::Motorbike, Ride::Bicycle, Ride::Skateboard,
		Ride::Hopper, Ride::Horse, Ride::Hoverbike, Ride::Boat, Ride::Vertibird, Ride::Plane, Ride::Tank, Ride::Balloon, Ride::Glider});
	constexpr uint32_t kAir = Rides({ Ride::Vertibird, Ride::Plane });
	//the rides that can press a car flat
	constexpr uint32_t kCrushers = Rides({ Ride::Car, Ride::Tank });
	//aircraft and boats read speed in knots on their own instruments
	constexpr uint32_t kNautical = Rides({Ride::Vertibird, Ride::Plane, Ride::Boat, Ride::Balloon, Ride::Glider});
	inline bool Nautical(Ride ride) { return (kNautical >> (unsigned)ride) & 1u; }

	struct StatDef
	{
		const char* label;
		Unit unit;
		uint32_t rides;
		bool lowerBetter;
		bool quiet;
		float margin;
		float floor;
		float minGain;
	};

	//a value below floor is never a record. a card needs both the fractional margin and minGain,
	//in the stat's own units, over the last value that earned one
	constexpr StatDef kStats[kStatCount] = {
		{"Top speed", Unit::Speed, kMotor, false, false, 0.05f, 4.5f, 2.2f},
		{"Longest airtime", Unit::Seconds, kGround, false, false, 0.05f, 0.5f, 0.3f},
		{"Biggest jump", Unit::Height, kGround, false, false, 0.05f, 1.0f, 0.5f},
		{"Distance travelled", Unit::Distance, kMotor, false, true, 0, 0, 0},
		{"Longest ride", Unit::Distance, kMotor, false, true, 0, 0, 0},
		{"Longest wheelie", Unit::Seconds, Rides({Ride::Motorbike, Ride::Bicycle}), false, false, 0.05f, 1.0f, 0.3f},
		{"Longest stoppie", Unit::Seconds, Rides({Ride::Motorbike}), false, false, 0.05f, 0.5f, 0.3f},
		{"Longest manual", Unit::Seconds, Rides({Ride::Skateboard}), false, false, 0.05f, 1.0f, 0.3f},
		{"Highest altitude", Unit::Height, kAir | Rides({Ride::Balloon, Ride::Glider}), false, false, 0.05f, 20.0f, 20.0f},
		{"Fastest dive", Unit::Speed, kAir | Rides({Ride::Glider}), false, false, 0.05f, 10.0f, 3.0f},
		{"Longest engine-off glide", Unit::Seconds, kAir, false, false, 0.05f, 2.0f, 0.5f},
		{"Lowest pull", Unit::Height, Rides({Ride::Parachute}), true, false, 0.05f, 2.0f, 2.0f},
		{"Longest gallop", Unit::Seconds, Rides({Ride::Horse}), false, false, 0.05f, 3.0f, 1.0f},
		{"Kickflips in one ride", Unit::Count_, Rides({Ride::Skateboard}), false, false, 0, 1, 1},
		{"Flips in one jump", Unit::Count_, Rides({Ride::Car, Ride::Motorbike, Ride::Bicycle, Ride::Skateboard, Ride::Hoverbike}), false, false, 0, 1, 1},
		{"Knocked down by one pulse", Unit::Count_, Rides({Ride::Hoverbike}), false, false, 0, 1, 1},
		{"Run over in one ride", Unit::Count_, kGround, false, false, 0, 1, 1},
		{"Longest jump", Unit::Height, kGround, false, false, 0.05f, 5.0f, 2.0f},
		{"Biggest drop", Unit::Height, kGround, false, false, 0.05f, 2.0f, 1.0f},
		{"Barrel rolls in one jump", Unit::Count_, Rides({Ride::Car, Ride::Motorbike, Ride::Bicycle, Ride::Skateboard, Ride::Hoverbike}), false, false, 0, 1, 1},
		{"Spin in one jump", Unit::Degrees, Rides({Ride::Car, Ride::Motorbike, Ride::Bicycle, Ride::Skateboard, Ride::Hoverbike}), false, false, 0, 180, 180},
		{"Biggest crash", Unit::Speed, kGround, false, false, 0.05f, 10.0f, 2.0f},
		{"Most damage in one crash", Unit::Percent, kGround, false, false, 0.05f, 5.0f, 5.0f},
		{"Most rolls in one crash", Unit::Count_, kGround, false, false, 0, 1, 1},
		{"Rolls in a row", Unit::Count_, Rides({Ride::Plane}), false, false, 0, 1, 1},
		{"Loops in one flight", Unit::Count_, Rides({Ride::Plane}), false, false, 0, 1, 1},
		{"Longest inverted flight", Unit::Seconds, Rides({Ride::Plane}), false, false, 0.05f, 2.0f, 0.5f},
		{"Hoop course", Unit::Laptime, kAir, true, false, 0.02f, 5.0f, 0.5f},
		{"Pylon lap", Unit::Laptime, kAir, true, false, 0.02f, 5.0f, 0.5f},
		{"Trucks cleared", Unit::Count_, kGround, false, false, 0, 1, 1},
		{"Set pieces in one ride", Unit::Count_, kMotor, false, false, 0, 1, 1},
		{"Crush line", Unit::Laptime, kCrushers, true, false, 0.02f, 1.0f, 0.3f},
		{"Cars crushed in one run", Unit::Count_, kCrushers, false, false, 0, 1, 1},
		{"Crush pit score", Unit::Count_, kCrushers, false, false, 0, 1, 1},
		{"Car tower climb", Unit::Laptime, kCrushers, true, false, 0.02f, 1.0f, 0.3f},
		{"Longest flight", Unit::Laptime, Rides({Ride::Balloon}), false, false, 0.05f, 30.0f, 10.0f},
		{"Farthest flight", Unit::Distance, Rides({Ride::Balloon}), false, false, 0.05f, 100.0f, 50.0f},
		{"Softest landing", Unit::Sink, Rides({Ride::Balloon}), true, false, 0.1f, 0.05f, 0.05f},
		{"Key grab", Unit::Laptime, Rides({Ride::Balloon}), true, false, 0.02f, 5.0f, 0.5f},
		{"Closest to the cross", Unit::Height, Rides({Ride::Balloon}), true, false, 0.05f, 0.1f, 0.3f},
		{"Best trick combo", Unit::Count_, Rides({Ride::Skateboard}), false, false, 0.05f, 200.0f, 100.0f},
	};

	constexpr Group kGroups[kStatCount] = {
		Group::Speed,
		Group::Air,
		Group::Air,
		Group::Speed,
		Group::Speed,
		Group::Tricks,
		Group::Tricks,
		Group::Tricks,
		Group::Air,
		Group::Air,
		Group::Air,
		Group::Air,
		Group::Speed,
		Group::Tricks,
		Group::Tricks,
		Group::Crashes,
		Group::Crashes,
		Group::Air,
		Group::Air,
		Group::Tricks,
		Group::Tricks,
		Group::Crashes,
		Group::Crashes,
		Group::Crashes,
		Group::Tricks,
		Group::Tricks,
		Group::Tricks,
		Group::Arena,
		Group::Arena,
		Group::Arena,
		Group::Arena,
		Group::Arena,
		Group::Arena,
		Group::Arena,
		Group::Arena,
		Group::Air,
		Group::Air,
		Group::Air,
		Group::Arena,
		Group::Arena,
		Group::Tricks,
	};

	inline bool Applies(Stat stat, Ride ride)
	{
		return (unsigned)stat < kStatCount && (kStats[(unsigned)stat].rides & (1u << (unsigned)ride)) != 0;
	}

	inline const char* Label(Stat stat, Ride ride)
	{
		if (stat == Stat::JumpHeight && ride == Ride::Hopper) return "Highest bounce";
		if (stat == Stat::JumpHeight && ride == Ride::Horse) return "Highest mount jump";
		if (stat == Stat::Airtime && ride == Ride::Hoverbike) return "Longest hop";
		if (stat == Stat::RunOver && ride == Ride::Horse) return "Trampled in one ride";
		return kStats[(unsigned)stat].label;
	}

	struct Line
	{
		bool header = false;
		Group group = Group::Speed;
		Stat stat = Stat::TopSpeed;
	};

	//the stats a ride keeps, under a heading per group that has any
	inline unsigned Lines(Ride ride, Line* out, unsigned capacity)
	{
		unsigned count = 0;
		for (unsigned g = 0; g < (unsigned)Group::Count; g++) {
			bool headed = false;
			for (unsigned s = 0; s < kStatCount; s++) {
				if (kGroups[s] != (Group)g || !Applies((Stat)s, ride)) continue;
				if (!headed) {
					if (count < capacity) out[count] = { true, (Group)g, Stat::TopSpeed };
					count++;
					headed = true;
				}
				if (count < capacity) out[count] = { false, (Group)g, (Stat)s };
				count++;
			}
		}
		return count;
	}

	//a ride type's records stay quiet until this much real time has been spent on it, so the
	//first card ever seen beats everything managed in that first stretch rather than a first lap
	constexpr float kSettleSeconds = 90.0f;

	struct Sheet
	{
		float value[kStatCount] = {};
		float baseline[kStatCount] = {};
		bool set[kStatCount] = {};
		float settled = 0;	//real seconds ridden on this type
	};

	struct Book
	{
		Sheet sheets[kRideCount];
	};

	enum class Offered : uint8_t { Ignored, First, Improved, Celebrated };

	//a better value is always kept, a card only follows a real margin over the last value that earned one.
	//cardAllowed false keeps the gain but leaves the baseline, so the card comes once cards are allowed again
	inline Offered Offer(Book& book, Ride ride, Stat stat, float value, float& previous, bool cardAllowed = true)
	{
		unsigned r = (unsigned)ride, s = (unsigned)stat;
		if (r >= kRideCount || s >= kStatCount || !Applies(stat, ride) || !std::isfinite(value) || value <= 0) return Offered::Ignored;
		const StatDef& def = kStats[s];
		if (value < def.floor) return Offered::Ignored;
		Sheet& sheet = book.sheets[r];
		previous = sheet.value[s];
		if (!sheet.set[s]) {
			sheet.set[s] = true;
			sheet.value[s] = sheet.baseline[s] = value;
			return Offered::First;
		}
		bool better = def.lowerBetter ? value < previous : value > previous;
		if (!better) return Offered::Ignored;
		sheet.value[s] = value;
		if (def.quiet) return Offered::Improved;
		//an unsettled type keeps its baseline on its best, the quiet period sets the bar
		if (sheet.settled < kSettleSeconds) { sheet.baseline[s] = value; return Offered::Improved; }
		float base = sheet.baseline[s];
		bool margin = def.lowerBetter ? value <= base * (1 - def.margin) && value <= base - def.minGain
			: value >= base * (1 + def.margin) && value >= base + def.minGain;
		if (!margin || !cardAllowed) return Offered::Improved;
		sheet.baseline[s] = value;
		return Offered::Celebrated;
	}

	//internal units: metres per second, seconds, metres, whole counts
	inline void Format(Stat stat, float value, bool imperial, Ride ride, char* out, size_t size)
	{
		switch (kStats[(unsigned)stat].unit) {
		case Unit::Speed:
			if (Nautical(ride)) snprintf(out, size, "%.0f kn", value * 1.94384f);
			else if (imperial) snprintf(out, size, "%.0f mph", value * 2.23694f);
			else snprintf(out, size, "%.0f km/h", value * 3.6f);
			break;
		case Unit::Seconds: snprintf(out, size, "%.1f s", value); break;
		case Unit::Laptime: snprintf(out, size, "%d:%04.1f", (int)(value / 60), value - 60 * (int)(value / 60)); break;
		case Unit::Sink:
			if (imperial) snprintf(out, size, "%.0f ft/min", value * 196.85f);
			else snprintf(out, size, "%.1f m/s", value);
			break;
		case Unit::Degrees: snprintf(out, size, "%.0f deg", value); break;
		case Unit::Percent: snprintf(out, size, "%.0f%%", value); break;
		case Unit::Height:
			if (imperial) snprintf(out, size, "%.0f ft", value * 3.28084f);
			else snprintf(out, size, "%.1f m", value);
			break;
		case Unit::Distance:
			if (imperial) snprintf(out, size, "%.1f mi", value / 1609.34f);
			else snprintf(out, size, "%.1f km", value / 1000.0f);
			break;
		default: snprintf(out, size, "%.0f", value); break;
		}
	}
}
