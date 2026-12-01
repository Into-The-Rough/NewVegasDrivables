#pragma once
#include "drivables/RideDestinations.h"
#include "drivables/UnderFire.h"
#include "drivables/PopulationRules.h"
#include "drivables/EncounterRefusals.h"
#include <vector>
struct NiVector3;
class TESForm;
class TESObjectREFR;
class Actor;
struct NVSESerializationInterface;

namespace Drivables { struct RideRequest; }
namespace Drivables::SpawnTiming {
	struct Rider;
}

//ambient traffic: occasionally spawns an npc-driven vehicle near the player
//that wanders the roads, despawned once the player is far away

namespace Drivables
{
	namespace Traffic
	{
		void Init();
		//rereads DrivablesTraffic.ini, pools and resolved forms start over, riders stay
		void ReloadSettings();
		//bTraffic, the master switch for the encounter director, the ini spawner and the mounted travellers
		bool Enabled();
		void Update(float dt);
		void OnWorldReset();
		//the leftover ledger plus every tracked ride, which retires after a load
		void Save(NVSESerializationInterface* ser);
		//the tracked ride of a traffic rider, 0 when the rider is not tracked
		UInt32 RideOfRider(UInt32 riderRefID);
		//the rider a tracked traffic ride spawned with, mounted or not, 0 when untracked
		UInt32 RiderOfRide(UInt32 vehRefID);
		//a ride traffic still holds, riding or parked beside its rider
		bool Tracks(UInt32 vehRefID);
		//a parked traffic pair getting back on rides as traffic again
		bool AdoptRemount(RideRequest& request);
		//a traffic vehicle took a hit, its rider answers on the next update, see UnderFire
		void NoteAttacked(UInt32 vehRefID);
		//a random npc base from the sDrivers pool, 0 when the pool is empty
		UInt32 RandomDriverBase();
		//the encounter director spawns through the same primitive and tracking, the
		//ini spawner stands down while it is directed
		void SetDirected(bool directed);
		//road behind the camera first, then any ground, then the half it faces, in rings out to the
		//reach (0 or over fEncounterSpawnReach takes that), clear of radiation, and of fights when asked,
		//with a base the point holds its footprint, else the first safe point is returned to drop on. a point
		//inside town limits moves out past the edge unless the search ignores towns
		bool FindEncounterSpawn(NiVector3* at, float* bearing, bool avoidCombat, TESForm* base, float reach,
			bool avoidTowns);
		//close-ring spawn strictly outside camera view, ignoring towns and fights
		bool FindCloseSpawn(NiVector3* at, float* bearing, TESForm* base, float reach);
		//why the last spawn search refused its final candidate, null when none was refused
		const char* LastRefusal();
		//whether that refusal holds for now or for the player's place
		EncounterRefusals::Kind LastRefusalKind();
		float RoadHeadingAt(const NiVector3& at, float towardPlayer);
		bool GroundSnap(NiVector3& at, float referenceZ);
		//an ordinary rider fits: the level budget counted over rides loaded near the player, and a driver
		//free beyond the companion reserve
		bool SpawnBudget();
		//drivers for this many riders are free beyond the companion reserve, the only budget for hunters, bosses and squads
		bool SessionBudget(UInt32 riders = 1);
		//the level budgets at the iDensity setting
		PopulationRules::Budgets LevelBudgets();
		//the player's level tier, 1 to 4
		UInt32 PlayerTier();
		//iDensity, 0 quiet, 1 normal, 2 busy
		UInt32 Density();
		//sets iDensity for the session and writes it to DrivablesTraffic.ini, false when the write failed
		bool SetDensity(UInt32 density);
		//sets bTraffic for the session and writes it to the player's settings, false when the write failed
		bool SetEnabled(bool enabled);
		//iRides, 0 every ride, 1 horses only, 2 no horses
		UInt32 Rides();
		bool SetRides(UInt32 rides);
		//comma-separated vehicle editor ids or hex form ids to registered vehicle bases, unknown names logged
		void ResolveVehicles(const char* list, std::vector<UInt32>& out);
		void ResolveDrivers(const char* list, std::vector<UInt32>& out);
		//group-budget groups with a live member loaded near the player, a follower counts under its leader
		UInt32 GroupsNear();
		float HorseCruise(TESObjectREFR* horse);
		//the player stands in a worldspace listed in sWorldspaces
		bool WorldAllowed();
		UInt32 AliveFor(UInt32 questID);
		//groups of the quest with a live member, a follower counts under its leader
		UInt32 GroupsFor(UInt32 questID);
		float SpawnInterval();
		//fSpawnDistance, the nearest any ride appears
		float SpawnDistance();
		//fEncounterSpawnReach, never under fSpawnDistance
		float EncounterReach();
		//out of view beyond this a ride retires
		float RetireDistance();
		//a point this near the loaded grid's edge is out of the player's range, the world past it has no ground
		bool NearGridEdge(const NiVector3& at);
		//a ride at the end of loaded ground with the camera on it stands in the saddle until the ground ahead loads or it is unseen
		bool HeldAtEdge(UInt32 vehID);
		//sConvoyRiders, how many riders a road convoy draws
		const PopulationRules::ConvoySizes& ConvoySizes();
		struct SpawnOptions {
			UInt32 huntTargetID = 0; //the ride hunts this ref from its first frame
			float leash = 0; //chase leash for the ride, 0 keeps the global
			float bailHull = 0; //hull fraction below which the driver bails out, 0 never
			bool airborne = false; //an aircraft placed in the air, rotors spooled before the ride starts
			Actor* driver = nullptr; //an existing actor takes the seat instead of a spawned base
			float clearSearch = 0; //how far the footprint may move from the point, 0 keeps the traffic default
			bool exactFootprint = false; //refuse instead of dropping level on the floor when no flat footprint fits
			float groundTilt = 0; //the steepest ground the footprint may stand on, 0 keeps the parking limit
			RideDestinations::Destination destination; //the brain rides here after fights and hunts, parks at its edge
			PopulationRules::Budget budget = PopulationRules::kBudgetOrdinary; //the road budget the ride counts against
			TESForm* orders = nullptr; //the spawned driver runs this base's ai packages in place of its own
			float fuelShare = -1; //share of the tank the ride starts with, below 0 keeps the vehicle's own reserve
			SpawnTiming::Rider* timing = nullptr; //each step of the placement adds its milliseconds here
			TESForm* trailer = nullptr; //the ride draws this trailer, placed behind it on its hitch
			TESForm* passengers = nullptr; //the crew's npc base, spawned into the passenger seats once the ride is live
			UInt32 passengerCount = 0;
			bool welcomeOnly = false; //refused where the spawned driver and the people near the point would fight
		};
		//places the vehicle on the nearest flat clear footprint to the point facing the
		//heading, spawns the driver beside it and starts a wander ride, tracked under
		//the quest for caps and despawn, refuses when no footprint sits clear out of view
		bool SpawnRide(const NiVector3& at, float heading, TESForm* vehBase,
			TESForm* driverBase, UInt32 questID, UInt32 leaderVehID, bool persistent,
			UInt32* outVehID, UInt32* outDriverID, const SpawnOptions* options = nullptr);
		//the last SpawnRide refusal came from its footprint search, a point elsewhere may still pass
		bool PlacementRefused();
		//the last SpawnRide was refused because its driver and the people there would fight
		bool ResidentsRefused();
		//a freed created refid is reused by the next placement, the records of the ride that held it are dropped
		void ForgetRecycledID(UInt32 refID);
		//a world vehicle is ridden by a spawned driver, never deleted and moved home once the ride is over
		bool BorrowRide(TESObjectREFR* vehicle, TESForm* driverBase, UInt32 questID, bool persistent,
			const SpawnOptions* options, UInt32* outDriverID);
		//the hull fraction a bailed-out ride is never remounted below, 0 for rides that never bailed
		float RemountFloor(UInt32 vehRefID);
		//the destination a tracked ride spawned with or bound when it fled fire, false when it has none
		bool DestinationOf(UInt32 vehRefID, RideDestinations::Destination* out);
		//how the driver of a tracked passive ride answers fire, kUnrolled until it is first hit in its seat
		UnderFire::Response UnderFireResponse(UInt32 vehRefID);
		//the driver of a tracked ride turns its fights into hunts, true for a ride traffic does not track
		bool HuntsFights(UInt32 vehRefID);
	}
}
