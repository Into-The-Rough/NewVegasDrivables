#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameData.h"
#include "RiderJourneys.h"
#include "SceneApi.h"
#include "JourneyContent.h"
#include "JourneyLedger.h"
#include "JourneySchedule.h"
#include "JourneyPackages.h"
#include "JourneyPair.h"
#include "JourneyStops.h"
#include "JourneyNavigation.h"
#include "JourneyDetour.h"
#include "JourneyPilot.h"
#include "MineHazards.h"
#include "RideApi.h"
#include "AiRideEnd.h"
#include "RiderWhistle.h"
#include "RiderStepsAside.h"
#include "ReferenceMoveApi.h"
#include "RideReadiness.h"
#include "RideClaims.h"
#include "RiderBrain.h"
#include "SpawnRetirement.h"
#include "SpawnSafety.h"
#include "Traffic.h"
#include "RideShares.h"
#include "TrafficOwnership.h"
#include "TrafficLeftovers.h"
#include "TrafficNotices.h"
#include "CensusKinds.h"
#include "PlacementCensus.h"
#include "CensusRiders.h"
#include "VehicleProfiles.h"
#include "VehicleAccess.h"
#include "OneBody.h"
#include "FlightQuery.h"
#include "Log.h"
#include "src/RiderOnFootTrace.h"
#include <cstring>
#include <cstdio>
#include <cstdlib>

namespace Drivables::RiderJourneys
{
	using JourneyLedger::Entry;
	using JourneyLedger::Stage;
	constexpr unsigned kMaxJourneys = JourneyLedger::kMaxEntries;
	//one rider, one bicycle and their plan; the saved entry is the plan, the rest is this session's state
	struct Journey
	{
		Entry trip;
		JourneyPair::Identity bike, rider;
		RoadSectionFollow::State road;
		RoadSectionFollow::Command command;
		JourneyNavigation::Trace navigation;
		const char* loggedReason = nullptr;
		float retry = 0, navigationLog = 0;
		unsigned riderSignature = 0;
		bool interrupted = false, expectedEnd = false, restoreStops = false;
		//blocked on this leg it has already turned for the stop it left
		bool turnedBack = false;
		//stopped where loaded ground ends, it waits there to be let go
		bool atEdge = false;
		//parked with no level step off, it rolls on for these seconds, so many times
		float nudge = 0;
		unsigned nudges = 0;
		//seconds the pair has gone unseen past the suspend distance
		float unwatched = 0;
		//seconds its ride has stood still in the saddle, none while its way round is sought
		float stood = 0;
		//its pilot rides it, its follower when not. what its last frame stood behind, and whether it stood where no ground lies under its road ahead
		bool piloted = false, pilotEdge = false;
		unsigned blocker = 0;
		RiderOnFootTrace::State onFootTrace;
	};
	static Journey s_journeys[kMaxJourneys];
	static JourneyLedger::Clock s_clock;
	static unsigned s_generation = 0, s_depth = 0;
	static bool s_residentsRefused = false;
	static float s_poll = 0;
	//seconds this poll answers for
	static float s_polled = 0;
	static bool s_loaded = false;
	//the ride is stopped before the engine unloads the pair, far enough that the stop is not watched
	constexpr float kSuspendDistance = 8500, kResumeDistance = 7000, kObservedDistance = 2200;
	//seconds a pair goes unseen out there before its ride is stopped, a glance away stops nothing
	constexpr float kUnwatched = 6;
	//a ride parked with no level step off rolls on this long at this pace before it tries again, this many times
	constexpr float kNudgeSeconds = 1.5f, kNudgePace = .8f;
	//a rider this far from his road walks back before mounting, from no further than the reach, at a walk plus slack to arrive
	constexpr float kRoadside = 200, kReturnReach = 4000, kReturnPace = 70, kReturnSlack = 15;
	constexpr unsigned kNudges = 3;
	//the room a pair waiting to set out keeps round it
	constexpr float kStartRoom = 600;
	//a ride stood under this m/s for these seconds stands for everyone who meets it, a way round is sought past it
	constexpr float kStoodSpeed = .5f, kStoodAfter = 5;
	//a journey's next legs come from its own quest's trips
	//a trip carries a mount when its roads were shown to, and a wheeled ride no wider than they were shown to carry
	static bool Carries(const JourneyContent::Trip& trip, unsigned vehicleBase)
	{
		const Config* profile = ProfileForForm(vehicleBase);
		if (profile && profile->livingMount) return trip.mounts;
		return (profile ? JourneyNavigation::RideHalfWidth(*profile) : 35.0f) <= trip.rideHalfWidth;
	}
	struct Provider
	{
		unsigned quest = 0;
		//the ride, a trip that does not carry it is no next leg
		unsigned vehicleBase = 0;
		const JourneyContent::Trip& Roads(unsigned index) { return JourneyContent::Roads(index); }
		unsigned Edges(unsigned anchor, unsigned* out, unsigned max)
		{
			unsigned count = JourneyContent::Edges(anchor, out, max, quest), kept = 0;
			for (unsigned i = 0; i < count; ++i)
				if (Carries(JourneyContent::At(out[i]), vehicleBase)) out[kept++] = out[i];
			return kept;
		}
		unsigned Random(unsigned count) { return count ? unsigned(rand()) % count : 0; }
	};
	static unsigned Index(const Journey& j) { return unsigned(&j - s_journeys); }
	//its way round ends, its follower's and its pilot's with what its pilot knows of its road
	static void DropWay(const Journey& j, const char* why)
	{
		JourneyDetour::Drop(Index(j), why);
		JourneyPilot::Forget(j.trip.vehicle, why);
	}
	static const char* PhaseName(RoadSectionFollow::Phase phase)
	{
		static const char* const kNames[] = {"driving", "arrived", "blocked", "invalid"};
		return kNames[unsigned(phase)];
	}
	static TESObjectREFR* Bike(const Journey& j) { return JourneyPair::Resolve(j.bike); }
	static Actor* Rider(const Journey& j)
	{
		TESObjectREFR* ref = JourneyPair::Resolve(j.rider);
		return ref && ref->IsActor() ? static_cast<Actor*>(ref) : nullptr;
	}
	static bool Current(const Journey& j, unsigned generation) { return generation == s_generation && Bike(j) && Rider(j); }
	static bool Active(const Journey& j) { return JourneyLedger::Valid(j.trip) && j.trip.stage != Stage::Finished; }
	static void Store(Journey& j) { JourneyLedger::Put(Index(j), j.trip); }
	static const JourneyContent::Trip& Content(const Journey& j) { return JourneyContent::Roads(j.trip.trip); }
	static TESObjectREFR* Marker(unsigned id) { return JourneyStops::Marker(id); }
	static bool InWorld(TESObjectREFR* ref, unsigned world)
	{
		TESWorldSpace* parent = ref ? ref->GetParentWorld() : nullptr;
		return parent && parent->refID == world;
	}
	static float Distance(const NiVector3& a, const NiVector3& b)
	{
		float x = a.x-b.x, y = a.y-b.y, z = a.z-b.z;
		return std::sqrt(x*x+y*y+z*z);
	}
	static unsigned ActiveCount()
	{
		unsigned count = 0;
		for (const Journey& j : s_journeys) count += Active(j);
		return count;
	}
	static unsigned LoadedCount()
	{
		unsigned count = 0;
		for (const Journey& j : s_journeys) count += Active(j) && !j.trip.suspended;
		return count;
	}
	//the engine hands a removed pair's ids to the next refs it makes, a journey has an id only while it is still the same object
	static Journey* ByVehicle(unsigned vehicle)
	{
		for (Journey& j : s_journeys)
			if (vehicle && JourneyLedger::Valid(j.trip) && j.trip.vehicle == vehicle && Bike(j)) return &j;
		return nullptr;
	}
	static Journey* ByRider(unsigned rider)
	{
		for (Journey& j : s_journeys)
			if (rider && JourneyLedger::Valid(j.trip) && j.trip.rider == rider && Rider(j)) return &j;
		return nullptr;
	}
	//an empty slot first, then one whose pair has already ended and is retiring on its own
	static Journey* FreeSlot()
	{
		for (Journey& j : s_journeys) if (!JourneyLedger::Valid(j.trip)) return &j;
		for (Journey& j : s_journeys) if (!Active(j)) return &j;
		return nullptr;
	}
	//a start holds one pair at a time, the next waits for it to ride on
	static bool Occupied(const NiVector3& at, unsigned world, const char** why)
	{
		for (const Journey& j : s_journeys) {
			if (!Active(j) || j.trip.world != world) continue;
			TESObjectREFR* bike = Bike(j);
			Actor* rider = Rider(j);
			if ((bike && Distance(bike->position, at) < kStartRoom) || (rider && Distance(rider->position, at) < kStartRoom)) {
				*why = "another pair stands at the start";
				return true;
			}
		}
		return false;
	}
	static void StageTo(Journey& j, Stage stage)
	{
		if (j.trip.stage != stage) Log("journey: bike %08X stage %u -> %u direction %u at %.0f",
			j.trip.vehicle, unsigned(j.trip.stage), unsigned(stage), j.trip.direction, j.trip.progress);
		j.trip.stage = stage; j.trip.seconds = j.trip.observedSeconds = 0; j.retry = 0;
		DropWay(j, "trip stage changed");
		j.nudge = 0;
		j.nudges = 0;
		j.stood = 0;
		j.command = {}; j.navigation = {}; j.loggedReason = nullptr; j.navigationLog = 0; Store(j);
	}
	//the rider is stood down, on the far side from the one it would take when other is set
	static void StopOn(Journey& j, bool other)
	{
		j.expectedEnd = true;
		if (other) AiRideEnd::ExitOther(j.trip.vehicle);
		StopRideByVehicle(j.trip.vehicle, false);
		AiRideEnd::ExitOther(0);
		j.expectedEnd = false;
	}
	//a rider steps down on the side away from the middle of the road wherever there is level ground for it
	static void Stop(Journey& j)
	{
		const Config* config = RideStateForVehicle(j.trip.vehicle) != kState_None ? ProfileForForm(j.trip.vehicleBase) : nullptr;
		bool verge = config && JourneyNavigation::VergeOther(j.trip.vehicle, *config);
		StopOn(j, verge && JourneyNavigation::DismountClear(Bike(j), Rider(j), *config, nullptr, true));
	}
	static void Notice(const Journey& j, const char* text)
	{
		TESObjectREFR* bike = Bike(j);
		if (bike) TrafficNotices::Journey(bike->position, text);
	}
	//a trip that ends short of where it was going leaves a rider who never chose to stop: its brain puts it back on its
	//ride to go as it pleases and the pair clears once unseen. Clears does without the remount, Stays keeps the pair where it is
	enum class Ending : UInt8 {
		RidesOn,
		Clears,
		Stays,
		Completed,
		RiderDead
	};
	static void Finish(Journey& j, const char* why, Ending ending = Ending::RidesOn)
	{
		if (!Active(j)) return;
		Entry old = j.trip;
		unsigned generation = s_generation;
		StageTo(j, Stage::Finished);
		Log("journey: bike %08X ended (%s)", old.vehicle, why);
		char text[160];
		snprintf(text, sizeof text, "%s ended, %s", Content(j).name.c_str(), why);
		Notice(j, text);
		if (generation != s_generation) return;
		JourneyPackages::End(old.rider);
		if (generation != s_generation) return;
		Stop(j);
		if (generation != s_generation) return;
		RiderBrain::ForgetParked(old.rider);
		if (Actor* rider = Rider(j)) TrafficOwnership::Release(old.vehicle, rider, false);
		if (generation != s_generation) return;
		TrafficLeftovers::Kind kind = ending == Ending::Stays ? TrafficLeftovers::kLeftover : TrafficLeftovers::kAbandoned;
		TrafficLeftovers::Kind riderKind = ending == Ending::Completed || ending == Ending::RiderDead ? TrafficLeftovers::kLeftover : kind;
		bool free = Bike(j) && !VehicleAccess::IsRetained(old.vehicle) && !RideClaims::PlayerClaims(old.vehicle);
		if (free) TrafficLeftovers::Add(old.vehicle, kind, true, old.rider);
		if (Rider(j)) TrafficLeftovers::Add(old.rider, riderKind, false, old.vehicle);
		if (generation != s_generation) return;
		if (ending == Ending::Completed && free) {
			TrafficLeftovers::LetGo(old.vehicle);
			TrafficLeftovers::NoteBlocking(old.vehicle);
		} else if (ending == Ending::RidesOn && free && Rider(j)) {
			TrafficLeftovers::LetGo(old.vehicle);
			TrafficLeftovers::LetGo(old.rider);
			RiderBrain::NoteUnseated(old.rider, old.vehicle);
		}
		if (generation != s_generation) return;
		JourneyStops::Retire(j.trip);
		if (generation == s_generation) Store(j);
	}
	//a ride nobody is coming back for goes the moment it is unseen once it is caught standing in the lane, the rider behind waits that long
	static bool BlockerClearing(const Journey& j)
	{
		unsigned blocker = j.blocker;
		if (!blocker || blocker == j.trip.vehicle) return false;
		TrafficLeftovers::NoteBlocking(blocker);
		return TrafficLeftovers::Clearing(blocker);
	}
	static bool Order(Journey& j, JourneyPackages::Kind kind, unsigned target, unsigned radius, bool run = false)
	{
		unsigned generation = s_generation;
		auto result = JourneyPackages::Set(j.trip.rider, j.trip.riderBase, kind, target, radius, JourneyPackages::Pool::Journey, run);
		if (!Current(j, generation)) return false;
		//engine orders (spectating, chatter, blocked movement) are busy time, a script order is final
		if (result == JourneyPackages::Result::Foreign) Finish(j, "rider given a scripted order", Ending::Stays);
		return result == JourneyPackages::Result::Installed;
	}
	static bool Unseen(TESObjectREFR* ref, PlayerCharacter* player, unsigned world)
	{
		return ref && (!InWorld(player, world) || Distance(ref->position, player->position) > kObservedDistance)
			&& !SpawnSafety::InView(ref);
	}
	static NiVector3 RoadPoint(const Journey& j, const JourneyContent::Trip& content)
	{
		auto p = RoadSectionFollow::At(content.roads[j.trip.direction], j.trip.progress);
		return NiVector3(p.x, p.y, p.z);
	}
	//the pilot accepts the instant seat placement, so reaching the bike is a matter of distance
	static bool BoardingClear(const Journey& j)
	{
		TESObjectREFR* bike = Bike(j); Actor* rider = Rider(j);
		return bike && rider && InWorld(bike, j.trip.world) && InWorld(rider, j.trip.world)
			&& Distance(bike->position, rider->position) <= 130 && std::fabs(bike->position.z-rider->position.z) <= 80;
	}
	constexpr float kFacesRoad = 1.0f; //radians a parked ride may stand turned from its road and still be ridden off as it stands
	//from a standstill a wheeled ride cannot come about within its road, one left facing away is set to face the leg its rider takes it on
	static void FaceRoad(Journey& j, PlayerCharacter* player)
	{
		TESObjectREFR* bike = Bike(j);
		const auto& content = Content(j);
		if (!bike || !content.valid || OneBody::IsBumped(j.trip.vehicle)) return;
		const auto& road = content.roads[j.trip.direction];
		if (!road.ready) return;
		unsigned segment = RoadSectionFollow::Segment(road, j.trip.progress);
		auto a = road.nodes[segment].point, b = road.nodes[segment + 1].point;
		float heading = std::atan2(b.x - a.x, b.y - a.y);
		if (bike->IsActor()) {
			//a horse comes about on its own legs where it is watched, unwatched it is stood to face its road
			if (std::fabs(std::remainder(heading - bike->rotation.z, 6.28318530718f)) < kFacesRoad || !Unseen(bike, player, j.trip.world)) return;
			SetAngleZ(bike, 0, 0, heading);
			if (Bike(j)) Log("journey: horse %08X stood to face its road at %.0f", j.trip.vehicle, j.trip.progress);
			return;
		}
		if (JourneyNavigation::TurnedFrom(bike, heading) < kFacesRoad) return;
		NiVector3 at = bike->position;
		if (OneBody::Relocate(bike, at, heading)) Log("journey: bike %08X turned to face its road at %.0f", j.trip.vehicle, j.trip.progress);
	}
	static bool PlaceStops(Journey& j, const JourneyContent::Trip& content)
	{
		unsigned generation = s_generation;
		bool placed = JourneyStops::Place(j.trip, content);
		if (generation != s_generation) return false;
		Store(j);
		return placed;
	}
	//the bicycle stands near the road: its progress is the nearest point of the strip
	//with a reach only the road within that far of the trip's own place is searched, so a road that doubles back keeps its leg
	//beside: a bike off the strip is placed by the nearest stretch the follower still steers it back onto
	static bool Locate(Journey& j, const RoadSectionFollow::Route& road, float reach = 0, bool beside = false)
	{
		TESObjectREFR* bike = Bike(j);
		if (!bike) return false;
		RoadSectionFollow::Point point{bike->position.x, bike->position.y, bike->position.z};
		float best = 1.0e9f, around = j.trip.progress;
		for (unsigned i = 0; i+1 < road.nodes.size(); ++i) {
			if (reach > 0 && (road.distance[i + 1] < around - reach || road.distance[i] > around + reach)) continue;
			auto a = road.nodes[i].point, b = road.nodes[i+1].point;
			float dx = b.x-a.x, dy = b.y-a.y;
			float share = std::clamp(((point.x-a.x)*dx+(point.y-a.y)*dy)/(dx*dx+dy*dy), 0.0f, 1.0f);
			float gap = std::hypot(point.x-a.x-dx*share, point.y-a.y-dy*share);
			if (beside ? gap > (std::min)(road.nodes[i].halfWidth, road.nodes[i + 1].halfWidth) + RoadSectionFollow::kRejoinReach
						|| std::fabs(point.z - (a.z + (b.z - a.z) * share)) > (std::min)(road.nodes[i].heightTolerance, road.nodes[i + 1].heightTolerance) + gap
					   : !RoadSectionFollow::InStrip(road, i, point, 35)) continue;
			if (gap < best) { best = gap; j.trip.progress = road.distance[i]+(road.distance[i+1]-road.distance[i])*share; }
		}
		return best < 1.0e9f;
	}
	//a ride that cannot get on goes back the way it came, by the trip's other road to the stop it left
	static bool TurnBack(Journey& j)
	{
		const auto& content = Content(j);
		if (j.turnedBack || !content.valid) return false;
		auto came = j.trip.direction;
		float stood = j.trip.progress;
		j.trip.direction ^= 1;
		const auto& road = content.roads[j.trip.direction];
		if (!Locate(j, road) && !Locate(j, road, 0, true)) {
			j.trip.direction = came;
			j.trip.progress = stood;
			return false;
		}
		j.turnedBack = true;
		DropWay(j, "turned back");
		j.road = {};
		j.road.progress = j.road.progressAnchor = j.trip.progress;
		Store(j);
		Log("journey: bike %08X blocked at %.0f, turns back by road %u from %.0f", j.trip.vehicle, stood, unsigned(j.trip.direction), j.trip.progress);
		Notice(j, "road blocked, turning back");
		return true;
	}
	static void Restore()
	{
		s_loaded = true;
		JourneyDetour::Reset();
		JourneyPilot::Reset();
		for (Journey& j : s_journeys) {
			j = {};
			if (!JourneyLedger::Read(Index(j), j.trip)) {
				j.trip = {};
				continue;
			}
			j.bike = JourneyPair::Capture(j.trip.vehicle, j.trip.vehicleBase);
			j.rider = JourneyPair::Rider(j.trip.rider);
			if (j.rider.base && j.rider.base != j.trip.riderBase) {
				j.trip.riderBase = j.rider.base;
				Store(j);
			}
			j.road = {}; j.road.progress = j.road.progressAnchor = j.trip.progress;
			if (j.trip.stage == Stage::Finished) {
				if (Bike(j) && !VehicleAccess::IsRetained(j.trip.vehicle) && !RideClaims::PlayerClaims(j.trip.vehicle))
					TrafficLeftovers::Add(j.trip.vehicle, TrafficLeftovers::kLeftover, true, j.trip.rider);
				if (Rider(j)) TrafficLeftovers::Add(j.trip.rider, TrafficLeftovers::kLeftover, false, j.trip.vehicle);
				continue;
			}
			j.restoreStops = true;
		}
	}
	bool Owns(unsigned vehicle) { return ByVehicle(vehicle) != nullptr; }
	bool OwnsPair(unsigned vehicle, unsigned rider) { Journey* j = ByVehicle(vehicle); return j && j->trip.rider == rider; }
	unsigned RideOf(unsigned rider) { Journey* j = ByRider(rider); return j ? j->trip.vehicle : 0; }
	unsigned RiderOf(unsigned vehicle) { Journey* j = ByVehicle(vehicle); return j ? j->trip.rider : 0; }
	UInt32 Riding(UInt32* out, UInt32 max)
	{
		UInt32 count = 0;
		for (const Journey& j : s_journeys)
			if (count < max && Active(j) && j.trip.stage == Stage::Riding && !j.trip.suspended) out[count++] = j.trip.vehicle;
		return count;
	}
	bool Stood(unsigned vehicle)
	{
		const Journey* j = ByVehicle(vehicle);
		return j && Active(*j) && j->trip.stage == Stage::Riding && !j->trip.suspended && !j->interrupted && j->stood >= kStoodAfter;
	}
	unsigned AliveFor(unsigned quest)
	{
		unsigned count = 0;
		for (const Journey& j : s_journeys) count += Active(j) && j.trip.quest == quest;
		return count;
	}
	void Census(UInt32& riding, UInt32& parked, UInt32& total)
	{
		//a journey away from the player only runs a clock and is held by iJourneys alone
		for (const Journey& j : s_journeys) {
			if (!Active(j) || j.trip.suspended) continue;
			++total;
			if (RideStateForVehicle(j.trip.vehicle) != kState_None) ++riding; else ++parked;
		}
	}
	bool MayBoard(unsigned vehicle, unsigned rider, unsigned source)
	{
		Journey* j = ByVehicle(vehicle);
		if (!j) return source != kRide_Journey;
		return Active(*j) && j->trip.rider == rider && source == kRide_Journey
			&& !j->trip.suspended && !j->trip.handoff && s_loaded && BoardingClear(*j);
	}
	void Ended(unsigned vehicle, unsigned rider, unsigned reason)
	{
		Journey* j = ByVehicle(vehicle);
		if (j && !j->expectedEnd && Active(*j) && j->trip.rider == rider && reason != kEnd_WorldReset) j->interrupted = true;
	}
	void BeforeSave() { for (Journey& j : s_journeys) if (JourneyLedger::Valid(j.trip)) Store(j); JourneyPackages::End(); }
	void Reset()
	{
		++s_generation;
		for (Journey& j : s_journeys) j = {};
		s_clock = {};
		s_loaded = false;
		s_poll = s_polled = 0;
		JourneyPackages::Reset();
		JourneyLedger::Clear();
		RiderWhistle::Reset();
		RiderStepsAside::Reset();
		MineHazards::Reset();
		JourneyDetour::Reset();
		JourneyPilot::Reset();
	}
	DriveActions Controls(TESObjectREFR* vehicle, const Config& config, float heading, float speed, float dt, bool held, float cruise)
	{
		DriveActions out; out.analogueSteer = true; out.brake = 1;
		Journey* found = vehicle ? ByVehicle(vehicle->refID) : nullptr;
		if (found && (found->restoreStops || !InWorld(PlayerCharacter::GetSingleton(), found->trip.world))) return out;
		if (found && Active(*found) && found->trip.stage == Stage::Parking && !found->trip.suspended && found->nudge > 0) {
			found->nudge -= dt;
			out.brake = 0;
			out.throttle = .35f;
			out.pace = kNudgePace;
			return out;
		}
		if (!found || !Active(*found) || found->trip.stage != Stage::Riding || found->trip.suspended || found->interrupted) {
			if (found) found->stood = 0;
			return out;
		}
		Journey& j = *found;
		unsigned generation = s_generation;
		JourneyNavigation::Trace trace;
		const auto& content = Content(j);
		if (!content.valid) return out;
		const unsigned slot = Index(j);
		//its pilot rides the trip's road and its ways round as it rides a patrol road, its follower where the pilot does not
		JourneyPilot::Frame frame;
		const bool piloted = JourneyPilot::Controls(vehicle, config, content, UInt8(j.trip.direction), j.trip.progress, heading, speed, cruise, dt, held, out, frame);
		if (!Current(j, generation)) return out;
		if (piloted != j.piloted) {
			j.piloted = piloted;
			if (piloted) JourneyDetour::Drop(slot, "its pilot rides it");
			j.road = {};
			j.road.progress = j.road.progressAnchor = j.trip.progress;
			j.pilotEdge = false;
			j.blocker = 0;
		}
		if (piloted) {
			j.trip.progress = j.road.progress = j.road.progressAnchor = frame.progress;
			//blocked stays until its poll has answered it
			if (frame.phase != RoadSectionFollow::Phase::Driving || j.road.phase != RoadSectionFollow::Phase::Blocked) j.road.phase = frame.phase;
			j.blocker = frame.blocker;
			if (frame.askOn && frame.askOn != j.trip.vehicle) TrafficLeftovers::NoteBlocking(frame.askOn);
			j.pilotEdge = frame.edge;
			j.stood = std::fabs(speed) < kStoodSpeed && !frame.searching ? j.stood + dt : 0;
			j.command = {};
			j.command.throttle = out.throttle;
			j.command.brake = out.brake;
			j.command.steer = out.steer;
			j.command.pace = out.pace;
			j.command.reverse = out.reverse;
			Store(j);
			return out;
		}
		out = {};
		out.analogueSteer = true;
		out.brake = 1;
		//a way round is ridden as a road of its own with its own follower, the trip's road waits where the ride left it
		JourneyDetour::Detour* detour = JourneyDetour::Route(slot, j.trip.vehicle);
		RoadSectionFollow::State state = detour ? detour->state : j.road;
		auto command = JourneyNavigation::Controls(detour ? detour->route : content.roads[j.trip.direction], state,
			vehicle, j.trip.rider, config, heading, speed, dt, held, &trace, cruise, 0, content.cruise);
		if (!Current(j, generation)) return out;
		if (!detour) {
			j.road = state;
			j.trip.progress = state.progress;
			auto want = JourneyDetour::Wanted(slot, j.trip.vehicle, config, Content(j).roads[j.trip.direction], state, trace, held, heading, speed, dt);
			if (want != JourneyDetour::Want::None && Content(j).valid) {
				JourneyDetour::Ask(slot, want, vehicle, j.trip.rider, config, Content(j).roads[j.trip.direction], state.progress, trace, heading);
				if (!Current(j, generation)) return out;
			}
		} else if (JourneyDetour::Route(slot, j.trip.vehicle) == detour) {
			float main = j.trip.progress;
			auto leg = JourneyDetour::Advance(slot, state, trace, heading, dt, main);
			j.trip.progress = main;
			//held, beside or facing away on its way round it seeks a way again from where it stands
			if (leg == JourneyDetour::Leg::Riding && JourneyDetour::Route(slot, j.trip.vehicle) == detour) {
				auto want = JourneyDetour::Wanted(slot, j.trip.vehicle, config, detour->route, state, trace, held, heading, speed, dt);
				if (want != JourneyDetour::Want::None && Content(j).valid) {
					JourneyDetour::Ask(slot, want, vehicle, j.trip.rider, config, Content(j).roads[j.trip.direction], main, trace, heading);
					if (!Current(j, generation)) return out;
				}
			}
			//a wheeled ride backs through the points its way round starts from before it rides on forwards
			const JourneyDetour::Detour* backing = JourneyDetour::Route(slot, j.trip.vehicle);
			if (leg == JourneyDetour::Leg::Riding && backing && backing->backing) {
				command.throttle = command.brake = 0;
				command.steer = backing->steer;
				command.reverse = std::clamp((RoadSectionFollow::kBackPace - std::fabs(speed)) * 2, 0.0f, 1.0f);
			}
			//blocked on the way round it is blocked on its road, rejoined or lost it rides its road on from where the way round left it
			if (leg == JourneyDetour::Leg::Blocked) {
				j.road.progress = (std::max)(j.road.progress, main);
				j.road.phase = RoadSectionFollow::Phase::Blocked;
			} else if (leg != JourneyDetour::Leg::Riding) {
				j.road = {};
				j.road.progress = j.road.progressAnchor = main;
			}
		}
		//a way round is sought from where the ride stands, on its road or its way round, it waits there for it
		const bool searching = JourneyDetour::Searching(slot, j.trip.vehicle);
		if (searching) {
			command.throttle = command.steer = command.reverse = 0;
			command.brake = 1;
		}
		j.stood = std::fabs(speed) < kStoodSpeed && !searching ? j.stood + dt : 0;
		j.command = command;
		j.navigation = trace;
		j.blocker = trace.lanes[1].hit;
		Store(j);
		out.throttle = command.throttle; out.brake = command.brake; out.steer = command.steer; out.pace = command.pace;
		out.reverse = command.reverse;
		return out;
	}
	static bool Loaded(const NiVector3& at, PlayerCharacter* player, unsigned world)
	{
		if (!InWorld(player, world) || !player->parentCell || !player->parentCell->worldSpace) return false;
		auto* cell = player->parentCell->worldSpace->GetCellAtPos(at.PS());
		return cell && cell->IsAttached();
	}
	//a watched pair this near its place is taken as standing at it
	constexpr float kStandsBy = 600;
	//the pair comes back only where the engine has ground for it: a loaded cell in the band below the suspend distance
	static bool Resumable(const NiVector3& at, PlayerCharacter* player, unsigned world)
	{
		if (!InWorld(player, world)) return false;
		float distance = Distance(at, player->position);
		return distance >= kObservedDistance && distance <= kResumeDistance && Loaded(at, player, world);
	}
	//a ride's road has no loaded ground within this far and what it takes to stop
	constexpr float kEdgeAhead = 600;
	static bool LeavesLoaded(const Journey& j, const RoadSectionFollow::Route& road, float progress, PlayerCharacter* player)
	{
		TESObjectREFR* bike = Bike(j);
		if (!bike || road.nodes.size() < 2 || !InWorld(player, j.trip.world) || Distance(bike->position, player->position) < kResumeDistance) return false;
		float speed = VehicleSpeed(j.trip.vehicle);
		auto point = RoadSectionFollow::At(road, (std::min)(road.distance.back(), progress + kEdgeAhead + speed * speed * 70 / 6));
		return !Loaded(NiVector3(point.x, point.y, point.z), player, j.trip.world);
	}
	//no ground under the road ahead of a ride this far from the player is the end of what is loaded, whatever its cell says
	constexpr float kEdgeNear = 5000;
	static bool Groundless(const Journey& j, PlayerCharacter* player)
	{
		TESObjectREFR* bike = Bike(j);
		if (j.piloted) return bike && j.pilotEdge && InWorld(player, j.trip.world) && Distance(bike->position, player->position) >= kEdgeNear;
		const auto& lane = j.navigation.lanes[std::clamp(j.road.side + 1, 0, 2)];
		return bike && j.road.stalled >= 1 && lane.allowed && !lane.supported && lane.groundSample && !lane.groundRef
			&& InWorld(player, j.trip.world) && Distance(bike->position, player->position) >= kEdgeNear;
	}
	//where a rider on foot stands by its ride: to the right of the road's way there, within reach of the saddle
	static NiVector3 Beside(const RoadSectionFollow::Route& road, float progress, const NiVector3& at)
	{
		unsigned segment = RoadSectionFollow::Segment(road, progress);
		auto a = road.nodes[segment].point, b = road.nodes[segment + 1].point;
		float heading = std::atan2(b.x - a.x, b.y - a.y);
		return NiVector3(at.x + std::cos(heading) * 100, at.y - std::sin(heading) * 100, at.z);
	}
	//a living mount stands on its own legs, only a hull is adopted and configured before it can be ridden
	static bool RideStands(Journey& j, TESObjectREFR* bike, unsigned generation)
	{
		return bike->IsActor() || (OneBody::EnsureHull(bike) && Current(j, generation) && OneBody::ReadyForDrive(j.trip.vehicle));
	}
	static bool Materialize(Journey& j, const JourneyContent::Trip& content, PlayerCharacter* player)
	{
		unsigned generation = s_generation;
		unsigned world = j.trip.world;
		NiVector3 at = RoadPoint(j, content);
		const auto& road = content.roads[j.trip.direction];
		unsigned segment = RoadSectionFollow::Segment(road, j.trip.progress);
		auto a = road.nodes[segment].point, b = road.nodes[segment+1].point;
		float heading = std::atan2(b.x-a.x, b.y-a.y);
		NiVector3 beside = Beside(road, j.trip.progress, at);
		if (!j.trip.handoff) {
			//the pair moves together as soon as neither it nor its new place can be seen, while a loaded slot is free
			if (!Resumable(at, player, world) || LoadedCount() >= JourneyContent::Population().loaded
				|| SpawnSafety::PointInView(at) || !Unseen(Bike(j), player, world) || !Unseen(Rider(j), player, world)) return false;
			SpawnSafety::Begin(true);
			//a trip under way rides where its clock puts it, town anchors keep only new riders out
			if (!Current(j, generation) || !SpawnSafety::ClearOfDanger(at, nullptr) || !Current(j, generation)) return false;
			//a rider still in the saddle is stood down once the ride is at rest, the pair moves when its hull has settled
			if (RideStateForVehicle(j.trip.vehicle) != kState_None) {
				if (std::fabs(VehicleSpeed(j.trip.vehicle)) < .3f) Stop(j);
				return false;
			}
			if (OneBody::IsBumped(j.trip.vehicle)) return false;
			j.trip.handoff = 1; Store(j);
			if (!JourneyPair::Move(j.bike, content.stops[j.trip.direction].anchor ? content.stops[j.trip.direction].anchor : content.stops[j.trip.direction].parking, at) || !Current(j, generation)) return false;
			JourneyPackages::End(j.trip.rider);
			if (!Current(j, generation)) return false;
			JourneyPair::Move(j.rider, j.trip.vehicle, beside);
			return false;
		}
		TESObjectREFR* bike = Bike(j);
		//a handoff the player has walked away from, or that another pair beat to the last loaded slot, is withdrawn so the clock carries the trip on
		if (!Resumable(at, player, world) || LoadedCount() >= JourneyContent::Population().loaded) { j.trip.handoff = 0; Store(j); return false; }
		//watched, a pair that already stands by its place is let go as it stands: nothing is moved under the player's eyes and nobody waits in the road to be looked away from
		if (bike && bike->GetRefNiNode() && Distance(bike->position, at) <= kStandsBy && (!Unseen(bike, player, world) || !Unseen(Rider(j), player, world))) {
			if (!RideStands(j, bike, generation) || !Current(j, generation)) return false;
			JourneyPackages::End(j.trip.rider);
			if (!Current(j, generation)) return false;
			j.trip.handoff = 0;
			j.trip.suspended = false;
			j.road = {};
			j.road.progress = j.road.progressAnchor = j.trip.progress;
			if (!PlaceStops(j, content) || !Current(j, generation)) {
				if (Current(j, generation)) Finish(j, "journey stop markers unavailable");
				return false;
			}
			StageTo(j, j.trip.stage == Stage::Riding || j.trip.stage == Stage::Boarding ? Stage::Boarding : Stage::WalkToActivity);
			Log("journey: same pair let go where it stands, bike %08X rider %08X, watched", j.trip.vehicle, j.trip.rider);
			return true;
		}
		//a save may interrupt between publishing the handoff and the engine move
		if (bike && Distance(bike->position, at) > 10) {
			if (!Unseen(bike, player, world) || !Unseen(Rider(j), player, world) || SpawnSafety::PointInView(at)) return false;
			unsigned anchor = content.stops[j.trip.direction].anchor ? content.stops[j.trip.direction].anchor : content.stops[j.trip.direction].parking;
			JourneyPair::Move(j.bike, anchor, at);
			if (Current(j, generation)) JourneyPair::Move(j.rider, j.trip.vehicle, beside);
			return false;
		}
		if (!bike || !bike->GetRefNiNode() || !RideStands(j, bike, generation) || !Current(j, generation)) return false;
		NiNode* root = Bike(j)->GetRefNiNode();
		if (!root || Distance(root->m_transformWorld.translate, at) > 150) return false;
		if (!Unseen(Bike(j), player, world) || !Unseen(Rider(j), player, world)) return false;
		const Config* config = ProfileForForm(j.trip.vehicleBase);
		float authoredZ = at.z;
		bool supported = config && JourneyNavigation::GroundedPosition(Bike(j), Rider(j), *config, heading, at);
		if (!Current(j, generation)) return false;
		if (!supported) {
			if (j.navigationLog <= 0) {
				Log("journey: bike %08X waiting for road support at %.0f/%.0f/%.0f", j.trip.vehicle, at.x, at.y, at.z);
				j.navigationLog = 5;
			}
			return false;
		}
		if (!Bike(j)->IsActor() && !OneBody::Relocate(Bike(j), at, heading)) return false;
		if (!Current(j, generation)) return false;
		beside.z = at.z;
		//moveto forces package reevaluation; finish our hold before handing the rider back
		JourneyPackages::End(j.trip.rider);
		if (!Current(j, generation)) return false;
		if (!JourneyPair::Move(j.rider, j.trip.vehicle, beside) || !Current(j, generation)) return false;
		j.trip.handoff = 0; j.trip.suspended = false;
		j.road = {}; j.road.progress = j.road.progressAnchor = j.trip.progress;
		//the clock may have carried the pair onto another trip, its stops stand where that one's are
		if (!PlaceStops(j, content) || !Current(j, generation)) {
			if (Current(j, generation)) Finish(j, "journey stop markers unavailable");
			return false;
		}
		StageTo(j, j.trip.stage == Stage::Riding || j.trip.stage == Stage::Boarding ? Stage::Boarding : Stage::WalkToActivity);
		Log("journey: same pair returned bike %08X rider %08X, road z %.1f -> grounded %.1f", j.trip.vehicle, j.trip.rider, authoredZ, at.z);
		char text[160];
		snprintf(text, sizeof text, "%s back on the road at %.0f", content.name.c_str(), j.trip.progress);
		Notice(j, text);
		return true;
	}
	static void UpdateOne(Journey& j, float dt, double elapsed, bool poll, PlayerCharacter* player, const JourneyContent::Catalogue& catalogue)
	{
		const auto& content = Content(j);
		if (!content.valid || !catalogue.enabled || !Traffic::Enabled() || content.revision != j.trip.revision || content.quest != j.trip.quest) {
			Finish(j, "trip disabled or content changed", Ending::Stays);
			return;
		}
		TESObjectREFR* bike = Bike(j); Actor* rider = Rider(j);
		if (!bike || !rider) { Finish(j, "pair missing"); return; }
		bool wrecked = VehicleWrecked(j.trip.vehicle);
		if (bike->GetDisabled() || rider->GetDisabled() || rider->GetDead() || wrecked) {
			Ending ending = wrecked ? Ending::Stays : rider->GetDead() ? Ending::RiderDead
																	   : Ending::Clears;
			Finish(j, "rider or bicycle unavailable", ending);
			return;
		}
		if (VehicleAccess::IsRetained(j.trip.vehicle) || RideClaims::PlayerClaims(j.trip.vehicle)) { Finish(j, "bicycle claimed"); return; }
		unsigned world = j.trip.world;
		if (j.interrupted) {
			//knocked off, pushed off or the ride ended under them: the trip resumes from the bike
			j.interrupted = false;
			if (!j.trip.suspended && (j.trip.stage == Stage::Riding || j.trip.stage == Stage::Parking)) {
				j.road = {}; j.road.progress = j.road.progressAnchor = j.trip.progress;
				StageTo(j, Stage::Boarding);
				Log("journey: ride ended under the rider, returning to the bicycle");
			}
		}
		bool fighting = RiderBrain::Fighting(rider) || rider->lifeState != Actor::kLifeState_Alive;
		RiderOnFootTrace::Update(j.onFootTrace, rider, j.trip.vehicle,
			RideStateForVehicle(j.trip.vehicle) != kState_None, fighting, dt);
		if (fighting && (j.trip.suspended || j.trip.stage == Stage::Riding) && RideStateForVehicle(j.trip.vehicle) != kState_None) {
			//a fight is fought on foot; the trip waits beside the bike and remounts afterwards
			unsigned held = s_generation;
			Stop(j);
			if (!Current(j, held) || j.trip.suspended) return;
			j.road = {}; j.road.progress = j.road.progressAnchor = j.trip.progress;
			StageTo(j, Stage::Boarding);
			Log("journey: rider interrupted, waiting beside the bicycle");
			return;
		}
		if (!InWorld(bike, world) || !InWorld(rider, world)) { Finish(j, "pair moved to another world"); return; }
		Provider provider{j.trip.quest, j.trip.vehicleBase};
		if (j.trip.suspended && !j.trip.handoff) {
			JourneySchedule::Advance(j.trip, provider, elapsed);
			if (j.trip.stage == Stage::Finished) {
				j.trip.stage = Stage::Riding;
				Finish(j, "journey complete", j.trip.legs == 0 ? Ending::Completed : Ending::Stays);
				return;
			}
		}
		//a new pair still to be put on its road has not begun its stage
		else if (j.trip.suspended || !j.trip.handoff)
			j.trip.seconds = std::fmin(86400.0f, j.trip.seconds + static_cast<float>(elapsed));
		bool observed = InWorld(player, world) && Distance(bike->position, player->position) < 4500;
		if (j.trip.stage == Stage::Activity && !j.trip.suspended && observed)
			j.trip.observedSeconds = std::fmin(86400.0f, j.trip.observedSeconds + dt);
		Store(j);
		j.retry -= dt; j.navigationLog -= dt;
		if (!poll) return;
		unsigned generation = s_generation;
		if (j.trip.suspended || j.trip.handoff) {
			//a suspended rider still in the saddle is the seat's, the hold is for one on foot
			bool seated = RideStateForVehicle(j.trip.vehicle) != kState_None;
			if (!seated) Order(j, JourneyPackages::Kind::Hold, 0, 0);
			if (!Current(j, generation) || !Active(j)) return;
			float standing = InWorld(player, world) ? Distance(Bike(j)->position, player->position) : kSuspendDistance;
			//a ride stopped at the end of loaded ground has nowhere to go on to, seen or not, until the player comes near enough to load it
			bool edge = seated && j.atEdge && standing >= kEdgeNear;
			//a ride stopped out of range has ridden off, the pair goes once nobody is looking
			if (seated && !j.trip.handoff && standing >= kResumeDistance && std::fabs(VehicleSpeed(j.trip.vehicle)) < .3f
				&& Unseen(Bike(j), player, world) && Unseen(Rider(j), player, world)) {
				unsigned vehicle = j.trip.vehicle, rider = j.trip.rider;
				Finish(j, "rode out of range", Ending::Clears);
				if (generation != s_generation) return;
				TrafficLeftovers::NoteBlocking(vehicle);
				TrafficLeftovers::NoteBlocking(rider);
				return;
			}
			if (j.trip.suspended && !edge && (standing < kObservedDistance || (standing < kSuspendDistance && SpawnSafety::InView(Bike(j))))) {
				//seen before the physics handoff finished: the pair carries on from wherever it stands now
				bool moved = j.trip.handoff && Distance(Bike(j)->position, RoadPoint(j, Content(j))) <= 150;
				if (!moved) {
					j.trip.direction = j.trip.physicalDirection;
					j.trip.progress = j.trip.physicalProgress;
					j.trip.trip = j.trip.physicalTrip;
					j.trip.legs = j.trip.physicalLegs;
				}
				Stage stage = moved ? j.trip.stage : j.trip.physicalStage;
				j.trip.suspended = false; j.trip.handoff = 0;
				j.road = {}; j.road.progress = j.road.progressAnchor = j.trip.progress;
				StageTo(j, stage == Stage::Riding || stage == Stage::Boarding ? seated ? Stage::Riding : Stage::Boarding : stage);
				Log("journey: return observed, continuing %s from %s position at %.0f", seated ? "seated" : "on foot", moved ? "the moved" : "the actual", j.trip.progress);
				Notice(j, moved ? "seen again, carrying on from the moved spot" : "seen again, carrying on where they stood");
				if (!PlaceStops(j, Content(j))) Finish(j, "journey stop markers unavailable");
			} else Materialize(j, Content(j), player);
			return;
		}
		bool away = Unseen(bike, player, world) && Unseen(rider, player, world)
			&& (!InWorld(player, world) || Distance(bike->position, player->position) > kSuspendDistance);
		j.unwatched = away ? j.unwatched + s_polled : 0;
		//a ride reaching the end of loaded ground is stopped in the saddle whoever watches
		bool edge = j.trip.stage == Stage::Riding && RideStateForVehicle(j.trip.vehicle) != kState_None
			&& (LeavesLoaded(j, content.roads[j.trip.direction], j.trip.progress, player) || Groundless(j, player));
		if (j.unwatched >= kUnwatched || edge) {
			j.unwatched = 0;
			j.atEdge = edge;
			j.trip.physicalDirection = j.trip.direction; j.trip.physicalProgress = j.trip.progress;
			j.trip.physicalStage = j.trip.stage;
			j.trip.physicalTrip = j.trip.trip;
			j.trip.physicalLegs = j.trip.legs;
			Store(j);
			//a ride under way brakes where it is with its rider in the saddle, the two part only when they are moved unseen
			bool seated = RideStateForVehicle(j.trip.vehicle) != kState_None;
			if (!seated) Order(j, JourneyPackages::Kind::Hold, 0, 0);
			if (!Current(j, generation) || !Active(j)) return;
			DropWay(j, "suspended");
			j.trip.suspended = true; Store(j);
			Log("journey: suspended same pair %08X/%08X %s%s", j.trip.vehicle, j.trip.rider, seated ? "seated" : "on foot", edge ? " at the end of loaded ground" : "");
			Notice(j, "out of range, riding on the clock");
			return;
		}
		if (j.trip.stage == Stage::Riding) {
			//the seat owns the rider; a created package on a seated actor keeps the engine turning the torso
			//toward the package location, so the base package stays in charge while riding
			if (JourneyPackages::ScriptOrdered(j.trip.rider)) {
				Finish(j, "rider given a scripted order", Ending::Stays);
				return;
			}
			if (Actor* seated = Rider(j)) {
				TESPackage* stable = seated->baseProcess ? seated->baseProcess->GetStablePackage() : nullptr;
				TESPackage* current = seated->baseProcess ? seated->baseProcess->GetCurrentPackage() : nullptr;
				TESPackage* interrupt = seated->baseProcess ? seated->baseProcess->GetInterruptPackage() : nullptr;
				unsigned signature = (stable ? stable->refID : 0) ^ (current ? current->refID * 3 : 0)
					^ (interrupt ? interrupt->refID * 7 : 0) ^ (unsigned(seated->sitSleepState) << 28)
					^ (JourneyPackages::Owns(j.trip.rider) ? 0x40000000u : 0);
				if (signature != j.riderSignature) {
					j.riderSignature = signature;
					Log("journey rider: stable %08X type %u current %08X type %u interrupt %08X type %u sit %u hold %u",
						stable ? stable->refID : 0, stable ? unsigned(stable->type) : 255,
						current ? current->refID : 0, current ? unsigned(current->type) : 255,
						interrupt ? interrupt->refID : 0, interrupt ? unsigned(interrupt->type) : 255,
						unsigned(seated->sitSleepState), unsigned(JourneyPackages::Owns(j.trip.rider)));
				}
			}
			if (!j.piloted && (!j.loggedReason || std::strcmp(j.loggedReason, j.command.reason) || j.navigationLog <= 0)) {
				const char* asked = JourneyDetour::Asked(Index(j), j.trip.vehicle);
				if (const JourneyDetour::Detour* detour = JourneyDetour::Route(Index(j), j.trip.vehicle)) {
					const auto& way = detour->state;
					Log("journey: bike %08X %s on its way round, at %.0f of %.0f round (%.0f on its road) speed %.2f throttle %.2f brake %.2f steer %.2f stalled %.1f held %.1f side %d phase %s%s%s%s%s",
						j.trip.vehicle, *j.command.reason ? j.command.reason : "following its way round", way.progress, detour->joinAt, j.trip.progress,
						VehicleSpeed(j.trip.vehicle), j.command.throttle, j.command.brake, j.command.steer, way.stalled, way.held, way.side,
						PhaseName(way.phase), detour->backing ? ", backing to its start" : "", *asked ? ", way asked for (" : "", asked, *asked ? ")" : "");
				} else
					Log("journey: bike %08X %s, at %.0f speed %.2f throttle %.2f brake %.2f steer %.2f stalled %.1f%s%s%s",
						j.trip.vehicle, *j.command.reason ? j.command.reason : "following road", j.trip.progress,
						VehicleSpeed(j.trip.vehicle), j.command.throttle, j.command.brake, j.command.steer, j.road.stalled,
						*asked ? ", way asked for (" : "", asked, *asked ? ")" : "");
				Log("journey pose: %.1f/%.1f/%.1f heading %.3f side %d target %.1f/%.1f/%.1f gap %.1f height %.1f plan %s",
					j.navigation.at.x, j.navigation.at.y, j.navigation.at.z, j.navigation.heading, j.road.side,
					j.navigation.target.x, j.navigation.target.y, j.navigation.target.z,
					j.navigation.nearestGap, j.navigation.heightError, j.navigation.rejection);
				for (unsigned i = 0; i < 3; ++i) {
					const auto& lane = j.navigation.lanes[i];
					if (!lane.allowed) continue;
					Log("journey cast: lane %u at %.0f/%.0f/%.0f valid %u support %u overlap %u hit %08X normal-z %.3f room %.1f person %.1f broad %08X refined %u contact %.1f/%.1f/%.1f reject %02X lift %.1f grade %.2f rough %u",
						i, j.navigation.at.x, j.navigation.at.y, j.navigation.at.z, unsigned(lane.complete), unsigned(lane.supported),
						unsigned(lane.overlap), lane.hit, lane.normalZ, lane.room, lane.person, lane.broadHit, unsigned(lane.refined),
						lane.contact.x, lane.contact.y, lane.contact.z, lane.rejectMask, lane.lift, lane.grade, unsigned(lane.rough));
					if (lane.groundSample) Log("journey ground: lane %u sample %u retries %u owner %08X z %.1f expected %.1f normal %.3f",
						i, lane.groundSample, lane.groundRetries, lane.groundRef,
						lane.groundHeight, lane.groundExpected, lane.groundNormal);
				}
				j.loggedReason = j.command.reason; j.navigationLog = 1;
			}
			if (j.road.phase == RoadSectionFollow::Phase::Blocked) {
				if (!BlockerClearing(j)) {
					if (TurnBack(j)) return;
					//blocked both ways the pair has nowhere to ride, it goes once nobody is looking
					unsigned vehicle = j.trip.vehicle, rider = j.trip.rider;
					Finish(j, "road remains blocked", Ending::Clears);
					if (generation != s_generation) return;
					TrafficLeftovers::NoteBlocking(vehicle);
					TrafficLeftovers::NoteBlocking(rider);
					return;
				}
				j.road.phase = RoadSectionFollow::Phase::Driving;
				j.road.stalled = 0;
			}
			if (j.road.phase == RoadSectionFollow::Phase::Arrived) {
				j.turnedBack = false;
				StageTo(j, Stage::Parking);
				return;
			}
			if (RideStateForVehicle(j.trip.vehicle) == kState_None) StageTo(j, Stage::Boarding);
			return;
		}
		if (j.trip.stage == Stage::Parking) {
			if (std::fabs(VehicleSpeed(j.trip.vehicle)) > .3f) return;
			if (RideStateForVehicle(j.trip.vehicle) != kState_None) {
				const Config* config = ProfileForForm(j.trip.vehicleBase);
				JourneyNavigation::Refusal refusal;
				bool verge = config && JourneyNavigation::VergeOther(j.trip.vehicle, *config);
				bool clear = config && JourneyNavigation::DismountClear(Bike(j), Rider(j), *config, &refusal, verge);
				if (!Current(j, generation)) return;
				//the verge side has no level ground: the road side, then the ride rolls on a little and both are tried again
				bool other = config && !clear && JourneyNavigation::DismountClear(Bike(j), Rider(j), *config, nullptr, !verge);
				if (!Current(j, generation)) return;
				if (!clear && !other && j.nudges < kNudges) {
					if (j.retry > 0) return;
					++j.nudges;
					j.nudge = kNudgeSeconds;
					j.retry = kNudgeSeconds + 1;
					Log("journey: bike %08X rider stays in the saddle at its stop, %s %08X, rolling on (%u of %u)", j.trip.vehicle,
						config ? refusal.why : "no ride profile", refusal.ref, j.nudges, kNudges);
					return;
				}
				if (!clear && !other) {
					if (j.retry > 0) return;
					Log("journey: bike %08X rider gets down where he is, %s %08X", j.trip.vehicle, config ? refusal.why : "no ride profile", refusal.ref);
				}
				StopOn(j, other ? !verge : verge);
			} else Stop(j);
			if (!Current(j, generation)) return;
			RiderBrain::ForgetParked(j.trip.rider);
			StageTo(j, Stage::WalkToActivity);
		}
		const auto& stop = content.stops[j.trip.direction ^ 1];
		unsigned activityMarker = j.trip.markers[j.trip.direction ^ 1];
		if (j.trip.stage == Stage::WalkToActivity) {
			TESObjectREFR* activity = Marker(activityMarker);
			if (!activity && PlaceStops(j, content)) activity = Marker(j.trip.markers[j.trip.direction ^ 1]);
			if (!Current(j, generation)) return;
			if (!activity) { Finish(j, "activity marker unavailable"); return; }
			bool arrived = Distance(Rider(j)->position, activity->position) < 150;
			if (arrived) { StageTo(j, Stage::Activity); return; }
			if (j.trip.seconds > 180) { StageTo(j, Stage::WalkToBike); return; }
			Order(j, JourneyPackages::Kind::Travel, activity->refID, 90);
		}
		else if (j.trip.stage == Stage::Activity) {
			if (j.trip.seconds >= stop.seconds && (!observed || j.trip.observedSeconds >= 20)) {
				StageTo(j, Stage::WalkToBike); return;
			}
			if (TESObjectREFR* activity = Marker(activityMarker)) Order(j, JourneyPackages::Kind::Activity, activity->refID, 150);
		}
		else if (j.trip.stage == Stage::WalkToBike) {
			if (j.trip.seconds > 300) { Finish(j, "bicycle cannot be reached"); return; }
			if (!BoardingClear(j)) {
				RiderWhistle::Call(j.trip.rider, j.trip.vehicle);
				if (!Current(j, generation)) return;
				Order(j, JourneyPackages::Kind::Travel, j.trip.vehicle, 60, true);
				return;
			}
			JourneyPackages::End(j.trip.rider);
			if (!Current(j, generation)) return;
			//the next leg is any trip that starts where the bicycle stands, the way back included
			float standing[3] = { Bike(j)->position.x, Bike(j)->position.y, Bike(j)->position.z };
			unsigned cameBy = j.trip.trip, cameBack = j.trip.direction ^ 1;
			if (!JourneySchedule::NextLeg(j.trip, provider, standing)) {
				j.trip.stage = Stage::WalkToBike;
				Finish(j, "journey complete", j.trip.legs == 0 ? Ending::Completed : Ending::Stays);
				return;
			}
			if (!Current(j, generation)) return;
			if (!Content(j).valid) {
				Finish(j, "next trip unavailable");
				return;
			}
			//a bike parked short of its stop may stand on no other road, the one it came by passes where it stands
			if (!Locate(j, Content(j).roads[j.trip.direction])) {
				j.trip.trip = cameBy;
				j.trip.direction = cameBack;
				if (!Content(j).valid || (!Locate(j, Content(j).roads[j.trip.direction]) && !Locate(j, Content(j).roads[j.trip.direction], 0, true))) {
					Finish(j, "bicycle moved off the journey road");
					return;
				}
			}
			const auto& next = Content(j);
			if (!PlaceStops(j, next) || !Current(j, generation)) { Finish(j, "journey stop markers unavailable"); return; }
			j.road = {}; j.road.progress = j.road.progressAnchor = j.trip.progress; StageTo(j, Stage::Boarding);
			Log("journey: bike %08X next leg trip %u (%s) direction %u, %u legs left", j.trip.vehicle, j.trip.trip, next.name.c_str(), j.trip.direction, unsigned(j.trip.legs));
			char text[160];
			snprintf(text, sizeof text, "next leg %s %s, %u legs left", next.name.c_str(), j.trip.direction ? "back" : "out", unsigned(j.trip.legs));
			Notice(j, text);
		}
		else if (j.trip.stage == Stage::Boarding) {
			if (j.trip.seconds > 300) { Finish(j, "cannot board bicycle"); return; }
			if (RideStateForVehicle(j.trip.vehicle) != kState_None) { StageTo(j, Stage::Riding); return; }
			if (fighting) { j.trip.seconds = 0; return; }
			if (!AiVehicleReady(Bike(j)) || !AiDriverReady(j.trip.rider) || j.retry > 0) return;
			//a horse comes to its rider's whistle, so a rider away from his road walks back to it before he calls
			const Config* ride = ProfileForForm(j.trip.vehicleBase);
			if (ride && ride->livingMount && Content(j).valid) {
				if (RiderStepsAside::Walking(j.trip.rider)) return;
				auto point = RoadSectionFollow::At(Content(j).roads[j.trip.direction], j.trip.progress);
				NiVector3 road(point.x, point.y, point.z);
				float away = std::hypot(Rider(j)->position.x - road.x, Rider(j)->position.y - road.y);
				if (away > kRoadside) {
					JourneyPackages::End(j.trip.rider);
					if (!Current(j, generation)) return;
					if (RiderStepsAside::Ask(j.trip.rider, road, kReturnReach, away / kReturnPace + kReturnSlack)) {
						Log("journey: bike %08X rider walks %.0f back to his road before he mounts", j.trip.vehicle, away);
						return;
					}
				}
			}
			if (!BoardingClear(j)) {
				RiderWhistle::Call(j.trip.rider, j.trip.vehicle);
				if (!Current(j, generation)) return;
				Order(j, JourneyPackages::Kind::Travel, j.trip.vehicle, 60, true);
				return;
			}
			//a bike that rolled on after the ride ended under its rider is ridden from where it lies
			constexpr float kRolledReach = 1000;
			float stood = j.trip.progress;
			if (Content(j).valid && Locate(j, Content(j).roads[j.trip.direction], kRolledReach) && j.trip.progress != stood) {
				Log("journey: bike %08X lies at %.0f, not %.0f", j.trip.vehicle, j.trip.progress, stood);
				DropWay(j, "ride moved");
				j.road = {};
				j.road.progress = j.road.progressAnchor = j.trip.progress;
			}
			FaceRoad(j, player);
			if (!Current(j, generation)) return;
			//the ride seats the rider first, the hold follows on the next poll
			JourneyPackages::End(j.trip.rider);
			if (!Current(j, generation)) return;
			RideRequest request;
			request.vehicle = Bike(j); request.driver = Rider(j); request.navMode = kNav_Journey;
			request.source = kRide_Journey;
			request.cruise = Content(j).cruise;
			j.retry = 2;
			const char* error = nullptr;
			bool started = StartRide(request, &error);
			if (!Current(j, generation)) return;
			if (started) StageTo(j, Stage::Riding);
			else if (error) Log("journey: boarding waits (%s)", error);
		}
	}
	void Update(float dt)
	{
		if (s_depth || !std::isfinite(dt) || dt <= 0) return;
		struct Guard { Guard(){++s_depth;} ~Guard(){--s_depth;} } guard;
		RiderWhistle::Update(dt);
		RiderStepsAside::Update(dt);
		if (!s_loaded) Restore();
		if (!ActiveCount()) {
			MineHazards::Release(MineHazards::kJourneys);
			return;
		}
		MineHazards::Gather(dt, MineHazards::kJourneys);
		JourneyDetour::Update(dt);
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player) return;
		//the legacy catalogue reports the Mojave even when selected from another world
		unsigned world = player->parentCell && player->parentCell->worldSpace ? player->parentCell->worldSpace->refID : 0;
		GameTimeGlobals* time = GameTimeGlobals::Get();
		double elapsed = time && time->daysPassed && time->timeScale
			? s_clock.Step(dt, time->daysPassed->data, time->timeScale->data) : dt;
		s_poll -= dt;
		s_polled += dt;
		bool poll = s_poll <= 0;
		if (poll) s_poll = .25f;
		for (Journey& j : s_journeys) {
			if (!Active(j) || j.trip.world != world) continue;
			JourneyContent::Catalogue line = JourneyContent::Load(world, j.trip.quest);
			unsigned generation = s_generation;
			if (j.restoreStops) {
				j.restoreStops = false;
				const auto& content = Content(j);
				if (!content.valid || content.quest != j.trip.quest || content.world != world) {
					Log("journey: saved trip %u is not in the installed content", j.trip.trip);
					j.trip.stage = Stage::Finished;
					Store(j);
					continue;
				}
				if (!Bike(j) || !Rider(j)) Finish(j, "saved pair unavailable");
				else if (!PlaceStops(j, content) && generation == s_generation) Finish(j, "saved trip stops unavailable");
				if (generation != s_generation) return;
				if (!Active(j)) continue;
				Log("journey: restored trip %u stage %u", j.trip.trip, unsigned(j.trip.stage));
			}
			UpdateOne(j, dt, elapsed, poll, player, line);
			if (generation != s_generation) return;
		}
		if (poll) s_polled = 0;
	}
	bool Room(const char** why)
	{
		const auto& population = JourneyContent::Population();
		const char* full = ActiveCount() >= population.journeys || !FreeSlot() ? "Every journey slot is taken."
			: LoadedCount() >= population.loaded                               ? "Enough riders are already loaded nearby."
			: !Traffic::SpawnBudget()                                          ? "The traffic limit is already full."
																			   : nullptr;
		if (full && why) *why = full;
		return !full;
	}
	bool ResidentsRefused() { return s_residentsRefused; }
	constexpr float kOwnPeopleReach = 6000;

	//one of the faction's people the census holds placed within reach of either end of its trip, else one of its standing riders
	static unsigned OwnRider(const JourneyContent::Trip& content)
	{
		int kind = CensusKinds::kUnrecognised;
		for (int row = 0; row < CensusKinds::Count(); ++row)
			if (content.faction == CensusKinds::Name(row)) kind = row;
		if (kind == CensusKinds::kUnrecognised) return 0;
		unsigned first = unsigned(rand()) % 2;
		for (unsigned step = 0; step < 2; ++step) {
			const float* at = content.stops[(first + step) % 2].parkingAt;
			PlacementCensus::Pick pick;
			if (PlacementCensus::Draw(NiVector3(at[0], at[1], at[2]), kOwnPeopleReach, kind, rand() / (RAND_MAX + 1.0), &pick)) return pick.base;
		}
		return CensusRiders::RiderFor(kind);
	}

	bool Takes(TESForm* vehicleBase)
	{
		const Config* config = vehicleBase ? ProfileForForm(vehicleBase->refID) : nullptr;
		return config && !config->hoverBike && ((config->bicycle && config->oneBody) || config->livingMount);
	}

	bool Spawn(unsigned quest, TESForm* vehicleBase, TESForm* riderBase, bool development, unsigned& outRider, const char** error,
		EncounterRefusals::Kind* kind, const Start* start)
	{
		using namespace EncounterRefusals;
		outRider = 0;
		s_residentsRefused = false;
		if (error) *error = nullptr;
		if (kind) *kind = kNone;
		auto refuse = [&](Kind refusalKind, const char* why) {
			if (error) *error = why;
			if (kind) *kind = refusalKind;
			Log("journey: start refused: %s", why);
			return false;
		};
		if (s_depth) return refuse(kTransient, "A journey operation is already running.");
		if (!vehicleBase || !riderBase) return refuse(kSession, "The journey bicycle or rider pool is missing.");
		struct Guard { Guard(){++s_depth;} ~Guard(){--s_depth;} } guard;
		if (!s_loaded) Restore();
		PlayerCharacter* player = PlayerCharacter::GetSingleton();
		if (!player || !player->parentCell || !player->parentCell->worldSpace) return refuse(kPlace, "The player is not in a worldspace.");
		unsigned world = player->parentCell->worldSpace->refID;
		const auto catalogue = JourneyContent::Load(world, quest);
		const auto& population = JourneyContent::Population();
		if (catalogue.quest != quest) return refuse(kPlace, "This encounter has no matching journey.");
		if (!catalogue.valid) return refuse(kPlace, JourneyContent::Failure());
		if (!catalogue.enabled) return refuse(kSession, "Journeys are switched off in F10 or DrivablesTraffic.ini.");
		if (!catalogue.approved && !development) return refuse(kSession, "This road is available for manual testing only.");
		//a development spawn answers only to the journey slots themselves, the population caps are the director's
		const char* full = nullptr;
		if (!development && !Room(&full)) return refuse(kCapacity, full);
		if (!FreeSlot()) return refuse(kCapacity, "Every journey slot is taken.");
		if (!Takes(vehicleBase)) return refuse(kTransient, "The selected vehicle is not a supported bicycle, motorcycle or mount.");
		if (!RideShares::RideAllowed(vehicleBase->refID)) return refuse(kSession, "Its ride is turned off in the F10 ride mix.");
		if (riderBase->typeID != kFormType_TESNPC && riderBase->typeID != kFormType_TESLevCharacter)
			return refuse(kTransient, "The rider pool must supply an NPC or a leveled NPC list.");
		if (catalogue.world != world) return refuse(kPlace, "The player is outside this journey's world.");
		Entry entry;
		entry.quest = quest; entry.world = catalogue.world; entry.revision = catalogue.revision;
		entry.vehicleBase = vehicleBase->refID; entry.riderBase = riderBase->refID; entry.handoff = 1;
		entry.legs = static_cast<std::uint8_t>(population.legsMin + unsigned(rand()) % (population.legsMax - population.legsMin + 1));
		unsigned generation = ++s_generation;
		SpawnSafety::Begin(!development);
		if (generation != s_generation) return refuse(kTransient, "The world changed while starting the journey.");
		struct Candidate { unsigned trip, direction; float progress; NiVector3 at; bool departure; };
		Candidate candidates[32];
		unsigned count = 0, nearby = 0, seen = 0, unsafe = 0, considered = 0, departures = 0, narrow = 0;
		const char* unsafeReason = nullptr;
		//trips are tried from a random one onward; only those whose course passes near the player are read
		unsigned first = catalogue.count ? unsigned(rand()) % catalogue.count : 0;
		for (unsigned step = 0; step < catalogue.count && count < 32; ++step) {
			unsigned index = catalogue.first + (first + step) % catalogue.count;
			const auto& outline = JourneyContent::At(index);
			if (!outline.valid || (start && index != start->trip)) continue;
			if (!Carries(outline, entry.vehicleBase)) {
				++narrow;
				continue;
			}
			const float* a = outline.stops[0].parkingAt;
			const float* b = outline.stops[1].parkingAt;
			float dx = b[0]-a[0], dy = b[1]-a[1], length = dx*dx+dy*dy;
			float t = length > 1 ? std::clamp(((player->position.x-a[0])*dx+(player->position.y-a[1])*dy)/length, 0.0f, 1.0f) : 0;
			float reach = std::hypot(player->position.x - (a[0] + dx * t), player->position.y - (a[1] + dy * t));
			//a road winds away from the line between its stops, the box it lies in says where it passes
			if (outline.bounded)
				reach = std::hypot((std::max)({outline.low[0] - player->position.x, 0.0f, player->position.x - outline.high[0]}),
					(std::max)({outline.low[1] - player->position.y, 0.0f, player->position.y - outline.high[1]}));
			if (reach > 12000) continue;
			const auto& content = JourneyContent::Roads(index);
			if (!content.valid || generation != s_generation) continue;
			//a faction's own places are ridden between by its own, a trip with none of them about is not offered
			if (!content.faction.empty() && !OwnRider(content)) {
				Log("journey: trip %u (%s) has none of the %s placed near its ends and no standing rider, not offered", index, content.name.c_str(), content.faction.c_str());
				continue;
			}
			++considered;
			for (unsigned direction = 0; direction < 2 && count < 32; ++direction) {
				const auto& road = content.roads[direction];
				//a departure: the settlement's parking place, out of sight but near enough to load
				const float* parking = content.stops[direction].parkingAt;
				NiVector3 place(parking[0], parking[1], parking[2]);
				if (start) {
					//a start asked for by name is that end's stop or the place that far along, seen or not, while no other pair stands there
					if (direction == start->direction) {
						float along = std::clamp(start->along < 0 ? road.distance.back() + start->along : start->along, 0.0f, road.distance.back());
						auto p = RoadSectionFollow::At(road, along);
						NiVector3 at = along > 0 ? NiVector3(p.x, p.y, p.z) : place;
						if (Occupied(at, world, &unsafeReason)) ++unsafe;
						else {
							candidates[count++] = {index, direction, along, at, along <= 0};
							++departures;
						}
					}
					continue;
				}
				float startDistance = Distance(place, player->position);
				if (startDistance >= kObservedDistance && startDistance <= kResumeDistance) {
					++nearby;
					//the trip's own stop sits in its settlement by design, a mid-route start keeps out of towns
					if (SpawnSafety::PointInView(place)) ++seen;
					else if (!SpawnSafety::ClearOfDanger(place, &unsafeReason)) ++unsafe;
					else if (Occupied(place, world, &unsafeReason)) ++unsafe;
					else {
						candidates[count++] = {index, direction, 0, place, true};
						++departures;
					}
					if (generation != s_generation) return refuse(kTransient, "The world changed while starting the journey.");
				}
				for (unsigned i = 1; i+1 < road.nodes.size() && count < 32; ++i) {
					const auto p = road.nodes[i].point;
					NiVector3 at(p.x, p.y, p.z);
					float distance = Distance(at, player->position);
					if (distance < 2500 || distance > 5000) continue;
					++nearby;
					if (SpawnSafety::PointInView(at)) { ++seen; continue; }
					if (!SpawnSafety::Clear(at, &unsafeReason)) { ++unsafe; continue; }
					if (Occupied(at, world, &unsafeReason)) {
						++unsafe;
						continue;
					}
					if (generation != s_generation) return refuse(kTransient, "The world changed while starting the journey.");
					candidates[count++] = { index, direction, road.distance[i], at, false };
					//one mid-route point per direction keeps the choice between places, not between nodes
					break;
				}
			}
		}
		if (!count && start && unsafe) return refuse(kTransient, "Another journey pair stands at that start. Wait for it to ride on or pick another place.");
		if (!count && start) return refuse(kPlace, narrow ? "That trip does not carry this ride." : "That trip is out of reach of here, or its roads did not load.");
		if (!count) {
			Log("journey: start search at %.0f/%.0f/%.0f trips %u too narrow %u nearby %u in-view %u unsafe %u (%s)",
				player->position.x, player->position.y, player->position.z, considered, narrow, nearby, seen, unsafe,
				unsafeReason ? unsafeReason : "none");
			if (!nearby) return refuse(kPlace, "No journey road or settlement is within reach of the player.");
			if (nearby == seen) return refuse(kTransient, "All nearby starting points are in view. Look away from the road and retry.");
			return refuse(kTransient, "Nearby starting points are unsafe; the log records the reason.");
		}
		const Candidate& chosen = candidates[unsigned(rand()) % count];
		const auto& content = JourneyContent::Roads(chosen.trip);
		if (!content.valid || generation != s_generation) return refuse(kTransient, "The chosen trip is unavailable.");
		Journey* slot = FreeSlot();
		if (!slot) return refuse(kCapacity, "Every journey slot is taken.");
		entry.direction = static_cast<std::uint8_t>(chosen.direction); entry.progress = chosen.progress; entry.trip = chosen.trip;
		if (!content.faction.empty()) {
			unsigned own = OwnRider(content);
			if (!own) return refuse(kTransient, "None of that trip's own people are placed near its ends.");
			entry.riderBase = own;
		}
		unsigned anchor = content.stops[chosen.direction].anchor ? content.stops[chosen.direction].anchor : content.stops[chosen.direction].parking;
		if (!JourneyPair::Create(entry, anchor, chosen.at, Beside(content.roads[chosen.direction], chosen.progress, chosen.at)))
			return refuse(kTransient, "The bicycle or rider could not be created; the log records which failed.");
		if (generation != s_generation) return refuse(kTransient, "The world changed while creating the journey.");
		//a journey still filed under either new id belonged to refs that are gone
		for (Journey& old : s_journeys) {
			if (&old == slot || !JourneyLedger::Valid(old.trip)) continue;
			if (old.trip.vehicle != entry.vehicle && old.trip.vehicle != entry.rider && old.trip.rider != entry.vehicle && old.trip.rider != entry.rider) continue;
			Log("journey: ids %08X/%08X made again, the journey once filed under them is dropped", entry.vehicle, entry.rider);
			JourneyLedger::Erase(Index(old));
			DropWay(old, "ids made again");
			old = {};
		}
		Journey& j = *slot;
		DropWay(j, "slot taken by a new journey");
		j = {};
		j.trip = entry; j.road = {}; j.road.progress = j.road.progressAnchor = entry.progress;
		j.bike = JourneyPair::Capture(entry.vehicle, entry.vehicleBase);
		j.rider = JourneyPair::Capture(entry.rider, entry.riderBase);
		TrafficOwnership::Assign(Bike(j), Rider(j));
		if (!Current(j, generation)) return refuse(kTransient, "The journey references changed during ownership setup.");
		Store(j);
		unsigned resident = 0;
		//the rider and the people where a start lies or at either stop of its trip would fight
		auto fights = [&](const Candidate& c) {
			const auto& stops = JourneyContent::At(c.trip).stops;
			bool unwelcome = SpawnSafety::Unwelcome(entry.rider, c.at, &resident);
			for (unsigned stop = 0; stop < 2 && !unwelcome; ++stop)
				unwelcome = SpawnSafety::Unwelcome(entry.rider, NiVector3(stops[stop].parkingAt[0], stops[stop].parkingAt[1], stops[stop].parkingAt[2]), &resident);
			return unwelcome;
		};
		bool unwelcome = fights(chosen);
		if (!content.faction.empty()) {
			//a faction's own places are ridden between by its own
			int kind = CensusKinds::Of(Rider(j), entry.world);
			const char* rides = kind == CensusKinds::kUnrecognised ? "" : CensusKinds::Name(kind);
			if (!rides || content.faction != rides) {
				Log("journey: trip %u (%s) is the %s's own, rider %08X is %s", chosen.trip, content.name.c_str(), content.faction.c_str(), entry.rider, rides && *rides ? rides : "none of the census kinds");
				unwelcome = true;
			}
		}
		//unwelcome on the trip it drew, it rides any other start in reach that anyone rides and where nobody would fight it. it stands where it was made until it is moved there unseen, as a pair handed over is
		const Candidate* ride = &chosen;
		if (unwelcome && content.faction.empty() && !start) {
			const unsigned from = unsigned(rand()) % count, refused = resident;
			for (unsigned step = 0; step < count && unwelcome; ++step) {
				const Candidate& other = candidates[(from + step) % count];
				if (other.trip == chosen.trip || !JourneyContent::At(other.trip).faction.empty() || fights(other)) continue;
				Log("journey: %08X and rider %08X would fight on trip %u (%s), it rides trip %u (%s) in its place", refused, entry.rider, chosen.trip, content.name.c_str(),
					other.trip, JourneyContent::At(other.trip).name.c_str());
				ride = &other;
				unwelcome = false;
			}
			if (ride != &chosen) {
				j.trip.trip = entry.trip = ride->trip;
				j.trip.direction = entry.direction = static_cast<std::uint8_t>(ride->direction);
				j.trip.progress = entry.progress = ride->progress;
				j.road = {};
				j.road.progress = j.road.progressAnchor = entry.progress;
				Store(j);
			}
		}
		const auto& ridden = JourneyContent::Roads(ride->trip);
		if (!unwelcome && (!ridden.valid || !PlaceStops(j, ridden) || !Current(j, generation))) {
			Finish(j, "journey stop markers unavailable");
			return refuse(kTransient, "The journey stop markers could not be placed.");
		}
		if (unwelcome) {
			Log("journey: %08X and rider %08X would fight on trip %u (%s), journey not started", resident, entry.rider,
				chosen.trip, content.name.c_str());
			Finish(j, "the rider and the people on its trip would fight", Ending::Clears);
			//made out of sight a moment ago and never started, the pair goes before it meets whoever it would fight
			if (generation == s_generation) {
				TrafficLeftovers::NoteBlocking(entry.vehicle);
				TrafficLeftovers::NoteBlocking(entry.rider);
			}
			s_residentsRefused = true;
			return refuse(kTransient, "The rider and the people on that trip would fight.");
		}
		TrafficLeftovers::Forget(entry.vehicle);
		TrafficLeftovers::Forget(entry.rider);
		outRider = entry.rider;
		Log("journey: created bike %08X rider %08X on trip %u (%s) road %u at %.0f, %s, %u legs, %u of %u journeys, %u loaded",
			entry.vehicle, entry.rider, ride->trip, ridden.name.c_str(), ride->direction, entry.progress,
			ride->departure ? "departure" : "mid-route", unsigned(entry.legs), ActiveCount(), population.journeys, LoadedCount());
		char text[200];
		snprintf(text, sizeof text, "%s %s on %s %s, %u legs, %u of %u journeys", ride->departure ? "departure" : "rider",
			ride->departure ? "from" : "on", ridden.name.c_str(), ride->direction ? "back" : "out", unsigned(entry.legs), ActiveCount(), population.journeys);
		TrafficNotices::Journey(ride->at, text);
		return true;
	}
}
