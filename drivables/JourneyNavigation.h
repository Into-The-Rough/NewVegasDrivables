#pragma once
#include "dynamics/RoadSectionFollow.h"
#include "src/NavigationQueryMetrics.h"

class TESObjectREFR;
class Actor;
struct NiVector3;
namespace Drivables { struct Config; }

namespace Drivables::JourneyNavigation
{
	struct LaneTrace
	{
		unsigned broadHit = 0, hit = 0;
		unsigned rejectMask = 0;
		RoadSectionFollow::Point contact;
		float room = 0, person = 0, normalZ = 0, lift = 0, grade = 0;
		float groundHeight = 0, groundNormal = 0, groundExpected = 0;
		unsigned groundRef = 0, groundSample = 0, groundRetries = 0;
		unsigned terrainRetries = 0;
		unsigned steps = 0; //obstructions whose top the wheels climb
		float floors[3] = {}, floorNormals[3] = {}, midExpected = 0, roll = 0, range = 0;
		unsigned floorRefs[3] = {}, hitPart = 0;
		RoadSectionFollow::Point probeTarget;
		struct Part {
			unsigned cast = 0; //0 not swept, 1 envelope only, 2 refined on the live hull
			unsigned hit = 0, traffic = 0, rejectMask = 0;
			float fraction = 1, hitZ = 0, normalZ = 0, pitch = 0, start = 0, end = 0;
			bool overlap = false, obstruction = false, veto = false, live = false;
			unsigned topFound = 0;
			float topZ = 0, topNormal = 0, topRoad = 0; //an obstruction's top and the road it is measured from
			bool climbed = false, rolling = false; //rolling: rising ground on both sides of the hit
			//a cast that did not complete, and the query stage it stopped at
			bool failed = false;
			unsigned stage = 0;
		} parts[2];
		bool allowed = false, swept = false, complete = false, supported = false, overlap = false, refined = false, rough = false;
	};
	struct Trace
	{
		RoadSectionFollow::Point at;
		RoadSectionFollow::Point target;
		float heading = 0, nearestGap = 0, heightError = 0;
		const char* rejection = "not sampled";
		LaneTrace lanes[3];
		unsigned selectedLane = 1, parkedBlocker = 0;
		bool parkedPass = false;
		//what the lanes told the follower this update
		RoadSectionFollow::Probes sensed;
		//a ridden mount standing in the centre lane, where it stands and the radius of its bounds, none at radius 0
		RoadSectionFollow::Point standing;
		float standingRadius = 0;
		//the world queries this update issued and their main-thread time
		unsigned sweeps = 0, probes = 0;
		float sweepMicros = 0, probeMicros = 0;
		NavigationQueryMetrics::Sample queries;
	};
	//height the wheels roll up on their own, the hull is swept above it
	float ClimbAllowance(const Config& config);
	bool GroundedPosition(TESObjectREFR* bicycle, Actor* rider, const Config& config, float heading, NiVector3& at);
	RoadSectionFollow::Command Controls(const RoadSectionFollow::Route& road, RoadSectionFollow::State& state,
		TESObjectREFR* vehicle, unsigned rider, const Config& config, float heading, float speed, float dt, bool held, Trace* trace = nullptr,
		float cruise = 4, unsigned leader = 0, float roadPace = 0);
	bool BoardingClear(TESObjectREFR* bicycle, Actor* rider, const Config& config);
	//what keeps a rider from stepping off, and the reference in the way when there is one
	struct Refusal {
		const char* why = "";
		unsigned ref = 0;
	};
	bool DismountClear(TESObjectREFR* bicycle, Actor* rider, const Config& config, Refusal* refusal = nullptr, bool otherSide = false);
	//whether the far side from the one its rider would step down on is the ride's right, the verge of a road ridden on its right
	bool VergeOther(unsigned vehicle, const Config& config);
	//how far a standing ride's nose is turned from this heading, in radians
	float TurnedFrom(TESObjectREFR* bicycle, float heading);
	//half the road a ride of this profile takes up, what a trip's width is held against
	float RideHalfWidth(const Config& config);
	//the tightest circle a ride turns at a crawl, 0 for a living mount that turns where it stands
	float TurnRadius(const Config& config);
	//the circle a living mount turns under way at this many units a second, its rein's rate less what its gait takes of it
	float MountCircle(const Config& config, float units);
	//what a lane sweep struck stands there: a ride nobody rides or one its own road has seen stand still, or a thing that is no actor
	bool Stands(unsigned ref);
	//rays run this far over what a ride climbs and under the top of its body
	constexpr float kOverClimb = 10, kUnderTop = 10;
	//a living mount's body top and what it steps up
	constexpr float kMountTop = 120, kMountClimb = 30;
	//the lowest and highest lines over where a ride stands that its rays run along, its body between what it climbs and its top
	struct Span {
		float low = 0, high = 0;
	};
	constexpr Span BodySpan(float climb, float top) { return {climb + kOverClimb, (std::max)(climb + 2 * kOverClimb, top - kUnderTop)}; }
	//a living mount's long rays run over where it stands and over the ground ahead, its low line at what it steps up and its top line under its top
	constexpr float kMountSweepLift = kMountClimb, kMountSweepTop = BodySpan(kMountClimb, kMountTop).high;
	//what a body's low line struck, judged by the obstruction's top read a little past the hit
	struct Strike {
		bool found = false, climbed = false, rolling = false; //rolling: rising ground on both sides of the hit
		float top = 0, topNormal = 0;
		unsigned probes = 0;
	};
	//ground rolled or walked up and a face whose top is climbed onto are no obstacle. point is where the low line struck, ground the level it runs over there. false when live fails after a probe
	bool Climbs(const NiVector3& point, float ux, float uy, float ground, float climb, unsigned filter, TESObjectREFR* vehicle,
		bool (*live)(void* context), void* context, Strike& out);
	//what a living mount's centre and flank rays met on the way from one point to another, along each line of its body
	struct MountSweep {
		unsigned rays = 0, owner = 0;
		//ground probes spent judging what the low line struck, and the strikes it steps over
		unsigned probes = 0, steps = 0;
		bool complete = true, hit = false;
		//share of the way before the nearest hit, the nose taken off
		float share = 1;
		RoadSectionFollow::Point point, normal;
	};
	//from and to lie on the body's low line, its top line runs kMountSweepTop - kMountSweepLift above them and a low strike nearer than every top one is judged by Climbs. false when live fails after a query, out is then not to be used. a hit disregard names counts as clear
	bool SweepMount(const NiVector3& from, const NiVector3& to, float halfWidth, float nose, unsigned filter, TESObjectREFR* vehicle, unsigned rider,
		bool (*disregard)(void* context, unsigned owner), bool (*live)(void* context), void* context, MountSweep& out, float climb = kMountClimb);
}
