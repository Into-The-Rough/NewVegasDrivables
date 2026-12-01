#pragma once
#include "LaneRoad.h"
#include <cstdint>
#include <vector>

//the shared types of the lane traffic model: what the engine tells it about every ride, what it tells the drive back,
//and the state it keeps between frames. the model itself lives in dynamics/DriverModel.h and the modules beside it
namespace Lanes {
	constexpr uint32_t kMaxRides = 32;
	constexpr uint32_t kProfile = 16; //lateral samples a plan carries ahead of its ride

	//what a ride is for widths, gaps and manoeuvres
	constexpr uint32_t kShiftSegments = 4; //shifts a laid line holds at once, the one under way and those queued behind it

	enum class Kind : uint8_t {
		Car,
		Truck,
		Bike, //bicycles and motorcycles, narrow, never make a stretch single file for cars
		Horse, //pivots and sidesteps, never reverses beyond a step
		Combination //a towed body behind, never reverses under the model
	};

	struct Ride {
		uint32_t id = 0, road = 0;
		uint8_t direction = 0;
		Kind kind = Kind::Car;
		//its body's centre, forward along and across
		float along = 0, across = 0;
		//m/s along its own way, negative backing
		float speed = 0;
		float halfWidth = 90, front = 150, rear = 150;
		//its body's heading less its own way's heading at its place, radians
		float yaw = 0;
		float accel = 1.5f, braking = 4, cruise = 10;
		//the tightest circle it steers round at a crawl, units, and the sideways m/s² it takes a bend at, 0 for the defaults
		float turnRadius = 0, lateralAccel = 0;
		//axle to axle, units, what its pursuit's reach and cut follow from, 0 for a share of its length
		float wheelbase = 0;
		uint32_t leader = 0;
		//controlled rides follow their plans, others only take up road
		bool controlled = true;
		//placed on its road this frame, a ride not placed keeps its last place
		bool located = true;
		//its body is inside the road's edges
		bool onRoad = true;
		bool livingMount = false;
		//may turn round and ride the other way, else when stuck it gives up and the engine moves it on unseen
		bool mayTurn = true;
		//asked to turn round where it stands and ride the other way, whatever its stuck clock says
		bool turnRound = false;
		//the engine's sweep met something close ahead last frame, and the static it was, when it knows one
		bool blockedAhead = false;
		uint32_t blockedOn = 0;
		//the ground beside a stretch the statics shut for it is still being read, the road is not given up on yet
		bool groundPending = false;
		//a way round over open ground may be asked for it where it stands, else the ladder alone answers the statics that hold it
		bool mayAsk = false;
		//the person the engine's people filter held it for last frame, a hold as a stretch's hold point is
		uint32_t givingWay = 0;
	};

	//what holds a ride, the category the drive and the log read
	enum class Wait : uint8_t {
		None,
		Leader, //a ride on its path ahead
		Oncoming, //a hold point short of a stretch another way has
		Exit, //unused
		Closed, //a blocker it cannot get round yet, it waits short of it
		Merge, //unused
		Arrived,
		Person //a person in its way it gives way to
	};

	//the lateral decision a ride holds, re-judged at kDecisionHz with hysteresis
	enum class Mode : uint8_t {
		Follow, //its lane, following whatever is ahead
		Nudge, //round a blocker inside its own half
		Borrow, //across the centre line to pass a blocker, inside a stretch it holds
		Yield, //stopped short of a blocker or a stretch, waiting for the way
		Hold, //stopped at a hold point waiting its turn into a stretch
		Recover //backing off, or turning back
	};

	enum class Recovery : uint8_t {
		None,
		Reverse, //backs off what it is wedged against, then tries again
		TurnBack, //turns round and drives the other way, the journey re-targets
		GiveUp //the engine moves it on unseen or ends its trip
	};

	struct Plan {
		uint32_t id = 0;
		float speed = 0; //m/s it should be doing now
		float accel = 0; //m/s² the following model asks for
		float stop = kFar; //own along distance to the point it must be stopped at, kStandoff past it
		Wait wait = Wait::None;
		Mode mode = Mode::Follow;
		uint32_t blocker = 0; //the ride or static it waits on
		uint32_t section = 0; //the stretch it waits for or holds
		//how far ahead, own along, the thing it waits on stands
		float gap = kFar;
		bool borrowing = false;
		bool reverse = false;
		bool horn = false;
		Recovery recovery = Recovery::None;
		float stuck = 0;
		//rise per unit along the ride's way where it stands, what backing uphill or holding on a climb must overcome
		float grade = 0;
		//0 calm to 1 at the end of its patience
		float frustration = 0;
		//own across of the line the body is held to where it stands, what its tracking is measured against
		float line = 0;
		//its path's across offset every profileStep of own along from its place
		float lateral[kProfile] = {};
		float profileStep = 100;
		//the statics alone leave its body no way past what is ahead, over this forward along range: ground beside the road
		//there may open it
		bool shut = false;
		float shutBegin = 0, shutEnd = 0;
		//asks a way round over open ground: the static, its gap ahead of the nose, the forward along the way comes back at
		bool ask = false;
		uint32_t askOn = 0;
		float askGap = kFar, askTo = 0;
	};

	//a stretch too narrow for the two ways to pass, baked or made by blockers, with where each way waits short of it
	struct Section {
		uint32_t id = 0, road = 0;
		float begin = 0, end = 0;
		uint8_t priority = 2;
		//which way holds it, 2 when free
		uint8_t held = 2;
		//the ride that took the lease, kept while it holds
		uint32_t grantee = 0;
		float granted = 0;
		//how long each way's first ride has waited at its hold point
		float waiting[2] = {};
		//rides let in on the holder's ticket this lease
		uint32_t admitted = 0;
		bool baked = true, conflict = false;
		//single file only for bodies whose lock cannot follow its bends, the peak turn of those bends, and 0 for a width narrow
		bool bendOnly = false;
		float bend = 0;
		//forward along where each way waits clear of the stretch
		float hold[2] = {};
		//bodies of each way inside it this frame, and those of them that swing across the centre in it
		uint8_t inside[2] = {};
		uint8_t swinging[2] = {};
		//seconds the holding way has made no progress inside it, and the furthest through it that way has reached this lease
		float idle = 0;
		float advanced = 0;
		//with both ways inside, the ride that backs out to its hold point
		uint32_t retreat = 0;
		//the ride whose lease lapsed idle, not granted it again until it closes on the stretch, others of its way may take it
		uint32_t lapsedRide = 0;
	};

	struct RideState {
		uint32_t id = 0;
		uint8_t direction = 0;
		bool seen = false;
		//progress clock: own along last counted as progress and how long since
		float anchor = 0, stuck = 0;
		//all the time spent wanting to go, waiting or backing, since the anchor last moved on: one patience per spot
		float spent = 0;
		//standing still, and how long
		float parked = 0;
		Mode mode = Mode::Follow;
		float modeSince = 0;
		//the across offset in its own frame the line ends at, and the line laid: where its across began and up to
		//kShiftSegments shifts along it, each from an along over a run to an across, tight when its gap is. between shifts
		//the line holds the last across, before the first it holds where it began
		float lTarget = 0;
		bool shiftLaid = false;
		float shiftStart = 0;
		//the first shift was laid ahead of the body, so the line follows the lane up to it and the shift begins from the lane there
		bool shiftFromLane = false;
		uint8_t segments = 0;
		float segFrom[kShiftSegments] = {}, segRun[kShiftSegments] = {}, segTo[kShiftSegments] = {};
		bool segTight[kShiftSegments] = {};
		//the gap the shift under the body passes is tight, so it creeps through it
		bool tight = false;
		//the along a yield keeps short of the obstacle so the shift can be laid from rest
		float yieldRoom = 0;
		//the static the last decision found no line or way past even at full relief, the road shut to this body there
		uint32_t shutOn = 0;
		//the last decision on a static ahead found no line it can start at its relief, none plotted, none an oncoming ride alone keeps it from
		bool noLine = false;
		float decisionIn = 0;
		//consecutive clear checks toward a borrow, and clear checks past the blocker toward returning
		uint32_t safe = 0, clear = 0;
		uint32_t blockerRef = 0; //the blocker or ride the mode is about
		uint32_t section = 0; //the stretch it waits for or holds
		Recovery recovery = Recovery::None;
		float waited = 0, reverseFrom = 0;
		uint32_t reverses = 0, reverseTries = 0;
		//own along where this stuck episode's first reverse began, the reverses spent until the ride is well past it
		float reverseEpisode = 0;
		//why it backs: off a static, for the room to lay its shift, for the ride ahead that needs the room, or off the ride it
		//is wedged on, that ride's id in backingFrom
		enum class Backing : uint8_t {
			Static,
			Room,
			Leader,
			Ride
		} backing = Backing::Static;
		uint32_t backingFrom = 0;
		float roomShort = 0;
		//the hold point it retreats to when both ways are inside a stretch, how long it has been backing to it and from where,
		//and whether that retreat stalled so the other body backs instead
		float retreatTo = kFar;
		float retreatFor = 0, retreatFrom = 0;
		bool retreatFailed = false;
		uint32_t surrenders = 0;
		//what the ladder read the frame it last turned back or gave up
		struct Surrender {
			uint32_t reverses = 0, reverseTries = 0;
			bool mayTurn = true, againstStatic = false, roadShut = false, pinned = false;
		} surrendered;
		//it stands needing the room behind it to back, so a ride behind within that room backs for it
		bool needsRoom = false;
		//the ride it stands wedged nose to nose with this frame, so a pair wedged on each other can settle who backs
		uint32_t wedgedOn = 0;
		//nothing stands within the room a reverse needs behind it
		bool roomBehind = true;
		//kept from statics beyond their margin since the sweep held it on a blocker the lanes knew, and that blocker
		float clearance = 0;
		uint32_t clearanceOn = 0;
		float heldFor = 0; //s held by the sweep on that blocker since the clearance last grew
		//stood at a hold point for its turn into a stretch, giving way to a person, or queued behind a ride that is, which is
		//waiting and not stuck
		bool holding = false;
		//the ride it backed off a wedge for: it waits for that one to pass before it goes on, for yieldFor seconds at most
		uint32_t yieldTo = 0;
		float yieldFor = 0;
		//seconds left in which it says the road behind it is closed, having turned back from it, so those it meets turn too
		float roadClosed = 0;
		uint8_t closedWay = 0; //the way the road is closed for, the one it was driving when it turned
		float frustration = 0;
		float horn = 0;
	};

	struct State {
		std::vector<Section> sections;
		RideState rides[kMaxRides];
		uint32_t nextSection = 1;
		float clock = 0;
		//plans this frame that stopped a ride with no physical cause named, which the model forbids
		uint32_t unexplained = 0;
	};

	struct Input {
		const Road* roads = nullptr;
		uint32_t roadCount = 0;
		//blockers per road, indexed as roads, may be null
		const std::vector<Blocker>* blockers = nullptr;
		const Ride* rides = nullptr;
		uint32_t rideCount = 0;
		float dt = 0;
		//shared stretches between the roads from Links, may be null. a ride on a linked stretch is on both roads
		const Link* links = nullptr;
		uint32_t linkCount = 0;
	};

	void Reset(State& state);
	//one frame for every ride, plans for the controlled ones in out
	void Step(State& state, const Input& input, std::vector<Plan>& out);
	const Plan* Find(const std::vector<Plan>& plans, uint32_t id);
	const char* Name(Wait wait);
	const char* Name(Mode mode);
	//the kind a ride's measurements make it, the engine overrides for combinations
	Kind KindOf(float halfWidth, bool livingMount, bool towing = false);
}
