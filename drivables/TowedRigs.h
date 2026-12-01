#pragma once

typedef unsigned char UInt8;
typedef unsigned long UInt32;

class TESForm;
class TESObjectREFR;
class Actor;

namespace Drivables::RouteAccess {
	struct Pool;
}

//a rig is a tug spawned with its trailer coupled behind it: the trailer stands with its coupler on the tug's hitch,
//owned like the tug, and couples once its hull is ready for drive. traffic, encounters and the debug spawn share it

namespace Drivables::TowedRigs {
	//the ground under a trailer's place is probed from this far above the hitch's height to this far below it, a
	//horse's harness and a truck's ball stand well inside it on any slope a trailer takes
	constexpr float kLayProbeAbove = 300.0f;
	constexpr float kLayProbeBelow = 600.0f;

	//shafts take a living mount, a lunette takes a hull with a ball hitch
	inline bool Fits(bool towHitch, bool livingMount, bool trailer, bool shafts) { return towHitch && trailer && shafts == livingMount; }

	//the trailer's datum along the tug's heading from the tug's, the hitch behind it less the coupler ahead of the trailer's
	inline float Offset(float hitchX, float couplerX) { return hitchX - couplerX; }

	//how far behind the tug's datum the rig ends
	inline float Reach(float hitchX, float couplerX, float trailerRadius) { return couplerX - hitchX + trailerRadius; }

	bool Fits(UInt32 tugBase, UInt32 trailerBase);
	float Reach(UInt32 tugBase, UInt32 trailerBase);
	//a trailer from the pool the tug can draw, drawn at random among those that fit, 0 when none
	UInt32 TrailerFor(UInt32 tugBase, UInt32 trailersPool);
	//the vehicles of a pool that can draw a trailer from the trailer pool, their classes with their trailers'
	RouteAccess::Pool Tugs(const RouteAccess::Pool& pool, UInt32 trailersPool);
	UInt32 TrailerClass(UInt32 trailerBase);
	//the trailer placed behind a placed tug facing its heading, owned by the tug's rider when it has one and paired with
	//the tug at once, laid on the hitch as the tug then stands before it tows, 0 when it could not be placed
	UInt32 Attach(TESObjectREFR* tug, TESForm* trailerBase, float heading, Actor* owner);
	//pairs a parked trailer with a tug, the nearest hull it fits when none is named, and lays it on the hitch, the
	//tug's ref id or 0 with *error naming the refusal
	UInt32 Hitch(TESObjectREFR* trailer, TESObjectREFR* tug, const char** error);
	//a rig ahead of the player facing away, driven by a spawned npc of the driver base when one is named, the tug's ref
	//id or 0 with *error naming the refusal
	UInt32 SpawnRig(TESForm* tugBase, TESForm* trailerBase, TESForm* driverBase, const char** error);
	//a trailer placed for a ride that never started is deleted with it
	void Discard(UInt32 trailer);
	//a ride traffic stops tracking leaves its trailer to the leftovers ledger beside its tug, unless the player has
	//it or drives off with it
	void Leave(UInt32 trailer, UInt32 tug, UInt8 kind);
	//lays each paired trailer on its tug's hitch once both stand configured and still, and checks it is there
	void Update(float dt);
	void Reset();
}
