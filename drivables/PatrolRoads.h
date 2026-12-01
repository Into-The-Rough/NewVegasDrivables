#pragma once
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "drivables/DriveActions.h"
#include "src/LaneRoad.h"
#include "src/RouteAccess.h"
#include "src/RoadControlFilter.h"
#include "drivables/EncounterRefusals.h"
#include "drivables/RoadObstacles.h"
#include <vector>

//authored roads a passive population rides between its destinations. config/drivables/patrols/patrols.ini names each
//road's file, its world and the two destination markers it joins, either way along it. a ride bound to a road spawns
//on it, keeps to its lane as the lane traffic plans it and leaves it only to fight, flee or follow its leader

namespace Drivables::PatrolRoads {
	//the steepest ground a patrol road is built over, so a ride may stand anywhere on its road
	constexpr float kGroundTilt = .4716f;
	constexpr float kClearSearch = 150.0f; //a patrol footprint stays on its road strip
	struct Placement {
		NiVector3 at;
		float heading = 0;
		UInt32 road = 0;
		UInt32 generation = 0;
		UInt8 direction = 0;
		float progress = 0;
		UInt32 destinationID = 0; //the marker the road ends at going this way
	};

	//points on two lane stretches of roads that end at one of the list's markers, in the band round the player, out of
	//view and passing the SpawnSafety snapshot, with room behind for a column clear of the rides already there and a
	//trip ahead before the destination's arrival, shuffled, the count written, with none the filter that emptied the
	//band in why, and in kind whether the player's place has no road or the roads in reach are busy for now
	UInt32 Candidates(UInt32 destinationsListID, float minReach, float maxReach, float column, Placement* out, UInt32 max,
		UInt32 leaderClasses, UInt32 escortClasses, const char** why = nullptr, EncounterRefusals::Kind* kind = nullptr);
	//lane points of the player's world's roads between the two reaches of the origin, kSampleStep of road apart, known
	//tells whether the world has patrol roads at all
	UInt32 Points(const NiVector3& origin, float minReach, float maxReach, NiVector3* out, UInt32 max, bool* known);
	RouteAccess::Policy Access(const Placement& placement);
	//whether a bound ride of this route class may turn round and ride the other way, else it gives up and is moved on unseen
	bool MayTurn(UInt32 road, UInt8 direction, UInt32 routeClass);
	//the same road this far back from a placement, for the next rider of a column
	bool Behind(const Placement& lead, float back, Placement* out);
	bool Bind(UInt32 vehID, const Placement& placement);
	//how many roads the player's world has
	UInt32 Count();
	//the forward along of the road's node nearest a point and how far off it lies
	bool Nearest(UInt32 road, const NiVector3& at, float* along, float* reach);
	//the lane point of a way at a forward along of its road, wherever the player looks, for a ride started by command
	bool PlaceAt(UInt32 road, UInt8 direction, float along, Placement* out);
	void Unbind(UInt32 vehID);
	//drives a bound ride along its lane, false when it is not bound. cruise caps its plan, a column rider's comes from
	//its gap to its leader
	bool Controls(TESObjectREFR* vehicle, const Config& config, float heading, float speed, float cruise, float dt,
		bool held, DriveActions& out, UInt32 leader = 0, bool actionActive = false, RoadControlFilter filter = {});
	UInt32 Generation();
	//builds every world's road network at the main menu, so no spawn frame pays for it
	void Prebuild();
	UInt32 Serial(UInt32 vehicle);
	//held, giving way to people, or the lanes owning its stuck clock, so the unstick leaves it alone
	bool Waiting(UInt32 vehicle);
	//steered by the arc pilot, which gives people on foot their berth itself
	bool Piloted(UInt32 vehID);
	//a ride that gave up again after being put back further along, its rider gets out
	bool GaveUp(UInt32 vehID);
	//a follower bound to its leader's road and direction, or turning round onto it
	bool Column(UInt32 vehID, UInt32 leaderID);
	//the marker a road ends at going this way, 0 for no such road
	UInt32 End(UInt32 road, UInt8 direction);
	//asks a bound ride to turn round where it stands when next it drives, kept until it has
	void TurnRound(UInt32 vehID);
	//how far along their shared road a bound leader is ahead of a bound follower, false when they are not on one road
	bool Gap(UInt32 vehID, UInt32 leaderID, float* gap);
	//consumes the previous control update, including a known clear lane with blocker zero
	bool TakeObstruction(UInt32 vehID, UInt32& blocker);
	//consumes a turn round: the ride drives its road the other way now, toward this marker
	bool TakeTurn(UInt32 vehID, UInt32& destinationID);
	//a point on the bound ride's lane this far ahead of it, the road's heading its way and the distance along it there
	bool Ahead(UInt32 vehID, float distance, NiVector3* at, float* heading, float* progress);
	//the lanes gave up on the ride, it is stuck until it is put back further along
	bool Blocked(UInt32 vehID);
	//the ride gave up or its road was blocked since it was last reseated
	bool EndedStuck(UInt32 vehID);
	//negative progress keeps its last place
	void Reseat(UInt32 vehID, float progress);
	void Reset();

	struct Bound {
		UInt32 vehID = 0, serial = 0, road = 0;
		UInt8 direction = 0;
		//forward along of its last place
		float along = 0;
		//its control update's pace cap, negative before the first
		float cruise = -1;
		bool held = false;
		bool turnRound = false;
		//on a way round over open ground, off its lane
		bool away = false;
	};

	//the loaded roads, indexed as Placement.road
	const std::vector<Lanes::Road>& Roads();
	//the stretches the roads share, indexed as Roads
	const std::vector<Lanes::Link>& Links();
	//the obstacle bucket indices built with the network, indexed as Roads, null when none is loaded
	const std::vector<RoadObstacles::Index>* ObstacleIndices();
	const char* RoadName(UInt32 road);
	UInt32 Bindings(Bound* out, UInt32 max);
	void Placed(UInt32 vehID, UInt32 serial, float along, float halfWidth);
}
