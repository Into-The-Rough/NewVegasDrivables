#pragma once
#include "RoadOverlay.h"

//one progress clock and one ladder of what a ride does about standing still, ordered by how it looks: wait and sound the
//horn, back off a little, turn back, and only then ask the engine to move it on unseen
namespace Lanes {
	constexpr float kProgress = 35.0f; //own along gained that counts as progress
	constexpr float kStuckAfter = 10.0f; //s wanting to go without progress before the ladder starts
	constexpr float kHornAfter = 3.0f;
	constexpr float kWedgedAfter = 6.0f; //s nose to nose with a stood ride before backing for the room to steer out
	constexpr float kTurnBackAfter = 60.0f; //s without progress before a ride turns round
	constexpr float kRoadClosedFor = 20.0f; //s a ride turned back tells the rides it meets that the road behind it is closed
	constexpr float kYieldToFor = 20.0f; //s a ride that backed off a wedge waits for the other to pass
	constexpr float kYieldToStart = 4.0f; //s of that given before the other must be moving to be waited for
	constexpr float kReverseShort = 300.0f, kReverseStep = 100.0f, kReverseTime = 5.0f, kReverseRoomTime = 15.0f;
	constexpr uint32_t kMaxReverses = 2;
	constexpr float kReverseRan = 50.0f; //a reverse that backed less than this is not counted as one spent
	constexpr float kReverseStall = 3.0f; //s a reverse asked for stands without backing that far before it is given up
	constexpr uint32_t kMaxReverseTries = 6; //reverses begun, run or not, before the ladder stops backing
	constexpr float kRoomBehind = kReverseShort + 140.0f; //along clear behind a ride for it to back, the short reverse and a standing gap
	constexpr float kStillSpeed = .3f, kMoveSpeed = .5f;
	constexpr float kAskAfter = 2.0f; //s stood with no line past a static it can start before a ride that may be planned a way round asks for one

	//what the ride is stood against this frame, the ladder's inputs
	struct Stood {
		bool wants = false; //it would move if it could
		bool stoodStill = false;
		bool leaderMoving = false; //what it follows is itself moving, a queue in motion is not stuck
		bool holding = false; //stood at a hold point for its turn, giving way to a person, or behind a ride that is, the lease or the person owns that wait
		bool mayTurn = true; //may turn round and ride the other way, else it gives up instead
		bool queued = false; //stood behind a stood ride going my way, closing up on it is not progress
		bool againstStatic = false; //its sweep or a blocker holds it close ahead
		uint32_t wedgedOn = 0; //a stood ride nose to nose with it that it cannot steer out past
		uint32_t leaderBacking = 0; //the ride ahead is backing for room and needs mine, so I back with it
		bool wantsRoom = false; //stood short of what it must shift round without the along to lay the shift
		float roomShort = 0; //the along it lacks for that shift
		bool roomBehind = false;
		bool intruding = false; //its body is across the centre line, so backing off a wedge puts it back where it belongs
		bool bothHalvesShut = false; //no line past what is ahead on either side over the horizon
		bool roadShut = false; //the statics alone leave it no line past what is ahead, the road is closed to it
		bool awaitingGround = false; //the ground beside that is still being read, which may open it
		bool mayAsk = false; //a way round over open ground may be asked for it
		bool lineless = false; //no line past the static ahead it can start from where it stands at its relief, nor one an oncoming ride alone keeps it from
		bool staticHeld = false; //its nose is held on a static the lanes know
		bool staticAhead = false; //what it would shift round is a static
		Kind kind = Kind::Car;
	};

	//the ride's clock and recovery after this frame, the plan's recovery fields set
	inline void StepRecovery(RideState& rs, const Stood& st, float own, float dt, Plan& plan)
	{
		//progress is road gained past the furthest the ride has been, so backing and coming up again counts for nothing
		if (own - rs.anchor >= kProgress && !st.queued) {
			rs.anchor = own;
			rs.stuck = 0;
			rs.spent = 0;
			rs.surrenders = 0;
			if (rs.recovery == Recovery::GiveUp) rs.recovery = Recovery::None;
		} else if (own < rs.anchor - 8 * kReverseShort) rs.anchor = own;
		//wanting to go and gaining no road is stuck at any speed, a ride creeping back and forth is as stuck as one stood
		else if (st.wants && !st.leaderMoving && !st.holding)
			rs.stuck += dt;
		//the patience for this spot is spent on waiting and on backing alike, a reverse buys the way forward a fresh look but not a
		//fresh budget, so backing and creeping up again for ever ends in a turn round like any other stand
		if (rs.recovery == Recovery::Reverse || (st.wants && !st.leaderMoving && !st.holding)) rs.spent += dt;
		rs.horn = st.wants && st.stoodStill && !st.leaderMoving && !st.holding ? rs.horn + dt : 0.0f;
		plan.horn = rs.horn >= kHornAfter && rs.recovery == Recovery::None;

		//reverses are spent until the ride is a short reverse past where its last one began, creeping and backing again is not progress
		if ((rs.reverses || rs.reverseTries) && rs.recovery != Recovery::Reverse && own >= rs.reverseEpisode + kReverseShort) rs.reverses = rs.reverseTries = 0;
		const bool mayReverse = st.kind != Kind::Combination;
		//one that may ask a way round never backs for a static, turns back or gives up on it. what a ride or a hold point keeps never asks
		const bool atStatic = st.mayAsk && st.wants && !st.leaderMoving && !st.holding && (st.lineless || st.staticHeld);
		plan.ask = atStatic && rs.recovery == Recovery::None && ((st.lineless && rs.stuck >= kAskAfter) || (st.staticHeld && rs.stuck >= kStuckAfter));
		const bool backsForStatic = !(st.mayAsk && st.staticHeld), backsForRoom = !(st.mayAsk && st.staticAhead);
		if (rs.recovery == Recovery::Reverse) {
			rs.waited += dt;
			using Backing = RideState::Backing;
			//off a static or a ride the short reverse, or what the shift it lacks the room for needs and a brush, with a leader as far as it goes
			float back = st.kind == Kind::Horse ? kReverseStep : kReverseShort;
			if (rs.roomShort > 0) back = (std::max)(back, rs.roomShort + kBrush);
			bool done = rs.backing == Backing::Leader ? !st.leaderBacking : own <= rs.reverseFrom - back;
			//a reverse asked for that has not moved the body in its time is not running, something unseen holds it
			const bool stalled = st.stoodStill && rs.waited >= kReverseStall && rs.reverseFrom - own < kReverseRan;
			if (done || stalled || rs.waited >= (rs.roomShort > 0 ? kReverseRoomTime : kReverseTime) || !st.roomBehind) {
				//a reverse that never ran is not one spent, and the way forward gets half the patience again before the next
				if (rs.reverseFrom - own >= kReverseRan) ++rs.reverses;
				rs.stuck = (std::min)(rs.stuck, kStuckAfter * .5f);
				//backed off a ride: that one goes first
				if (rs.backing == Backing::Ride) {
					rs.yieldTo = rs.backingFrom;
					rs.yieldFor = kYieldToFor;
				}
				rs.recovery = Recovery::None;
				rs.backing = Backing::Static;
				rs.backingFrom = 0;
			}
		} else if (rs.recovery == Recovery::None && mayReverse && st.stoodStill && st.roomBehind
			&& ((rs.reverses < kMaxReverses && rs.reverseTries < kMaxReverseTries
					&& ((rs.stuck >= kStuckAfter && st.againstStatic && backsForStatic) || (rs.stuck >= kWedgedAfter && (st.wedgedOn || (st.wantsRoom && backsForRoom)))))
				//backing for the ride ahead is bounded by that ride's own budget, not mine, or a chain stands on one spent follower
				|| (rs.stuck >= kWedgedAfter && (st.leaderBacking || (st.wedgedOn && st.intruding))))) {
			rs.recovery = Recovery::Reverse;
			using Backing = RideState::Backing;
			rs.backing = st.wedgedOn ? Backing::Ride : st.wantsRoom ? Backing::Room
				: st.leaderBacking                                  ? Backing::Leader
																	: Backing::Static;
			rs.backingFrom = st.wedgedOn;
			rs.roomShort = st.roomShort;
			if (!rs.reverses && !rs.reverseTries) rs.reverseEpisode = own;
			rs.reverseFrom = own;
			rs.waited = 0;
			++rs.reverseTries;
		}
		//pinned: every reverse tried stalled against something behind while a static holds the front, a turn has no room either
		const bool pinned = st.againstStatic && rs.reverseTries >= kMaxReverseTries && rs.reverses == 0;
		//a road the statics shut is turned back from as soon as the ride is stuck on it, stood against what shuts it, nothing there
		//will move. one still riding up to it over road it backed off is not yet stuck on it
		if (rs.recovery == Recovery::None && !atStatic
			&& ((std::max)(rs.stuck, rs.spent) >= kTurnBackAfter || (((st.roadShut && !st.awaitingGround && st.againstStatic) || pinned) && rs.stuck >= kStuckAfter))) {
			//turning back reads as a closed road, a towed body cannot turn and asks to be moved on
			rs.recovery = st.kind == Kind::Combination || rs.surrenders || pinned || !st.mayTurn ? Recovery::GiveUp : Recovery::TurnBack;
			if (rs.recovery == Recovery::TurnBack) {
				rs.roadClosed = kRoadClosedFor;
				rs.closedWay = rs.direction;
			}
			rs.surrendered = {rs.reverses, rs.reverseTries, st.mayTurn, st.againstStatic, st.roadShut, pinned};
			++rs.surrenders;
			rs.stuck = 0;
			rs.spent = 0;
			rs.reverses = 0;
		}
		rs.roadClosed = (std::max)(0.0f, rs.roadClosed - dt);
		rs.yieldFor = (std::max)(0.0f, rs.yieldFor - dt);
		plan.recovery = rs.recovery;
		plan.reverse = rs.recovery == Recovery::Reverse;
		plan.stuck = rs.stuck;
	}
}
