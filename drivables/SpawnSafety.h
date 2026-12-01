#pragma once
#include "drivables/SpawnPoints.h"
#include "drivables/RideDestinations.h"
struct NiVector3;
class TESObjectREFR;

//where ambient riders may appear and when they may vanish: never inside a town anchor or a
//radiation source's radius, never near a fight, never removed while the camera faces them.
//a destination under a town anchor or a wide radiation source is reached at that circle's edge

namespace Drivables
{
	namespace SpawnSafety
	{
		void Configure(float combatClearance);
		//snapshots the town anchors, loaded radiation sources and fighting actors for one spawn search, a
		//search that ignores towns snapshots no anchors
		void Begin(bool avoidCombat, bool avoidTowns = true);
		//a candidate point passes the snapshot taken by Begin, outside every town anchor and clear of
		//danger, why names the refusal
		bool Clear(const NiVector3& at, const char** why);
		//this actor and someone near the point, placed there or riding by, would fight by the engine's own rule, whichever
		//of them starts it, over the Begin snapshot
		bool Unwelcome(unsigned actorID, const NiVector3& at, unsigned* who = nullptr);
		//radiation and fights only, for a rider whose trip already puts it at the point
		bool ClearOfDanger(const NiVector3& at, const char** why);
		//radius along the bearing from the origin pushed past every anchor of the Begin snapshot it lands in
		float OutsideTown(const NiVector3& from, float bearing, float radius, float margin);
		//the point lies inside an anchor of the Begin snapshot
		bool InTown(const NiVector3& at);
		//the ref has loaded 3D inside the camera's horizontal view cone
		bool InView(TESObjectREFR* ref);
		//the point lies inside the camera's horizontal view cone
		bool PointInView(const NiVector3& at);
		//heading of the view both tests use, clockwise from north
		float ViewHeading();
		//the list's marker refs in the player's cell or worldspace within the band around the player, shuffled
		unsigned MarkerBand(unsigned listID, float minReach, float maxReach, SpawnPoints::Marker* out);
		bool MarkerInView(const SpawnPoints::Marker& marker);
		//the marker fails Clear, why names the refusal
		bool MarkerUnsafe(const SpawnPoints::Marker& marker, const char** why);
		//one ref of the list in the player's worldspace drawn as a ride's destination, never one whose arrival
		//radius already holds the point, unbound when none is left
		RideDestinations::Destination Destination(unsigned listID, const NiVector3& from);
		//the marker ref as a destination, its arrival at the edge of the town anchor round it
		RideDestinations::Destination DestinationAt(unsigned refID);
	}
}
