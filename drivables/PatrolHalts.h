#pragma once
#include <cmath>
#include <cstdint>
#include "drivables/RideDestinations.h"

//road patrols whose quest sets fHaltSeconds halt at each end of their road: the column stops where its head reaches the
//end's arrival, the crews stand watch beside their rides for a drawn time, then the head turns round and rides back first
//and each follower turns once the rider before it in column order has gone by. the rules are pure over what the caller reads

namespace Drivables::PatrolHalts {
	constexpr uint32_t kMaxMembers = 4;
	//along a rider riding back must be past a follower before the follower turns round into the way behind it
	constexpr float kPassedBy = 600.0f;
	//s a follower waits after the rider before it set off before it goes anyway
	constexpr float kSetOffPatience = 60.0f;
	//s a halt overstays for the road to clear of rides of its kind coming the other way
	constexpr float kOpposingPatience = 300.0f;
	//s the group waits for a rider that set off to turn round before it rides on without it
	constexpr float kLeavePatience = 120.0f;

	enum class Stage : uint8_t {
		Riding,
		Halted, //stands watch where its ride stopped
		Leaving //set off back, until its ride has turned round
	};

	struct Member {
		uint32_t vehicle = 0, rider = 0;
		//the caller's reading this update: tracked with its rider and bound to the group's road, its forward along and way
		bool present = false;
		float along = 0;
		uint8_t direction = 0;
		//its class may ride the road the other way
		bool mayReturn = true;
		Stage stage = Stage::Riding;
		uint8_t from = 0; //the way it set off from
		float since = 0; //s since it set off
	};

	enum class Phase : uint8_t {
		Riding,
		Halted,
		Leaving
	};

	struct Group {
		uint32_t road = 0;
		uint8_t way = 0; //the way it rides, its halt is at that way's end
		float seconds = 0; //fHaltSeconds
		Phase phase = Phase::Riding;
		float length = 0, clock = 0, waited = 0;
		uint32_t count = 0;
		Member members[kMaxMembers]; //the leader first
		//the halted members in the order they set off, the leader first, then nearest the end of the way first
		uint8_t order[kMaxMembers] = {};
		uint32_t ordered = 0;
	};

	struct Seen {
		bool headArrived = false; //the head stands inside the arrival round its way's end
		bool opposing = false; //a ride of a kind that waits for the road to clear rides it toward the halt
	};

	struct Events {
		bool halted = false;
		bool dropped = false; //a halting member may not ride the road back, the group stops halting
		uint32_t departed = 0; //bit per member set off this step
		uint32_t late = 0; //of those, the ones that went on patience rather than the rider before going by
		bool rideOn = false; //every rider has set off, the group rides the other way
	};

	inline bool Halts(float seconds) { return std::isfinite(seconds) && seconds > 0; }

	//the halt lasts between its quest's seconds and twice that for a roll in [0, 1]
	inline float Length(float seconds, double roll)
	{
		if (!Halts(seconds)) return 0;
		double r = std::isfinite(roll) ? (roll < 0 ? 0 : roll > 1 ? 1
																  : roll)
									   : 0;
		return seconds * float(1 + r);
	}

	//how far toward the end of the way a forward along lies
	inline float Toward(uint8_t way, float along) { return way ? -along : along; }

	//a rider riding back from the end of the way has gone by one still halted there
	inline bool Passed(uint8_t way, float halted, float riding) { return Toward(way, halted) - Toward(way, riding) >= kPassedBy; }

	//the first present member that is not set off and late, the leader while it is
	inline int32_t Head(const Group& g)
	{
		for (uint32_t i = 0; i < g.count; ++i)
			if (g.members[i].present && g.members[i].stage != Stage::Leaving) return int32_t(i);
		return -1;
	}

	inline void Order(Group& g)
	{
		auto rank = [&](uint8_t i) {
			return i == 0 ? INFINITY : Toward(g.way, g.members[i].along);
		};
		g.ordered = 0;
		for (uint32_t i = 0; i < g.count; ++i)
			if (g.members[i].present && g.members[i].stage == Stage::Halted) g.order[g.ordered++] = uint8_t(i);
		for (uint32_t i = 1; i < g.ordered; ++i)
			for (uint32_t j = i; j > 0 && rank(g.order[j]) > rank(g.order[j - 1]); --j) {
				uint8_t swap = g.order[j];
				g.order[j] = g.order[j - 1];
				g.order[j - 1] = swap;
			}
	}

	inline Events Step(Group& g, const Seen& seen, float dt, double roll)
	{
		Events ev;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		for (uint32_t i = 0; i < g.count; ++i) {
			Member& m = g.members[i];
			if (m.stage == Stage::Halted) continue;
			m.since += dt;
			if (m.stage == Stage::Leaving && m.present && m.direction != m.from) m.stage = Stage::Riding;
		}
		const int32_t head = Head(g);
		if (head < 0) return ev;
		switch (g.phase) {
			case Phase::Riding:
				g.way = g.members[head].direction;
				if (!seen.headArrived) break;
				for (uint32_t i = 0; i < g.count; ++i)
					if (g.members[i].present && g.members[i].direction == g.way && !g.members[i].mayReturn) {
						ev.dropped = true;
						return ev;
					}
				g.phase = Phase::Halted;
				g.clock = g.waited = 0;
				g.length = Length(g.seconds, roll);
				for (uint32_t i = 0; i < g.count; ++i)
					if (g.members[i].present && g.members[i].direction == g.way) g.members[i].stage = Stage::Halted;
				Order(g);
				ev.halted = true;
				break;
			case Phase::Halted:
				g.clock += dt;
				if (g.clock < g.length) break;
				if (seen.opposing && g.waited < kOpposingPatience) {
					g.waited += dt;
					break;
				}
				g.phase = Phase::Leaving;
				[[fallthrough]];
			case Phase::Leaving: {
				bool settled = true;
				for (uint32_t k = 0; k < g.ordered; ++k) {
					const uint8_t index = g.order[k];
					Member& m = g.members[index];
					if (!m.present || m.stage != Stage::Halted) continue;
					const Member* before = nullptr;
					for (uint32_t j = k; j-- > 0 && !before;)
						if (g.members[g.order[j]].present) before = &g.members[g.order[j]];
					bool gone = !before || (before->stage == Stage::Riding && Passed(g.way, m.along, before->along));
					bool late = !gone && before->stage != Stage::Halted && before->since >= kSetOffPatience;
					if (!gone && !late) {
						settled = false;
						continue;
					}
					m.stage = Stage::Leaving;
					m.from = g.way;
					m.since = 0;
					ev.departed |= 1u << index;
					if (late) ev.late |= 1u << index;
				}
				for (uint32_t i = 0; i < g.count; ++i) {
					const Member& m = g.members[i];
					if (m.present && (m.stage == Stage::Halted || (m.stage == Stage::Leaving && m.since < kLeavePatience))) settled = false;
				}
				if (settled) {
					g.phase = Phase::Riding;
					g.way = uint8_t(1 - g.way);
					ev.rideOn = true;
				}
				break;
			}
		}
		return ev;
	}

	//a road group's rider joins its leader's patrol, the leader first, nothing joins when the quest sets no halt
	void Join(uint32_t leaderVehicle, uint32_t vehicle, float seconds);
	void Update(float dt);
	//the destination a tracked ride's brain reads: its halt while it stands watch, the far end while it sets off, else its own
	RideDestinations::Destination Destination(uint32_t vehicle, const RideDestinations::Destination& own);
	//halted or setting off, a patrol between its legs that is still road traffic
	bool Halted(uint32_t vehicle);
	//halted riders off their rides, each will want an ai bank back when it sets off
	uint32_t Seats();
	void Reset();
}
