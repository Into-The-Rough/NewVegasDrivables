#include "../dynamics/FormationPeople.h"
#include "../dynamics/LeaderMotion.h"
#include "../drivables/AiMountReins.h"
#include <cassert>
#include <cstdio>
#include <vector>

namespace
{
	constexpr float dt = 1.0f / 60.0f;
	constexpr float nose = 130, tail = 110, halfWidth = 60;
	const LivingMount::Params horse = { 708.75f, 91.875f, 156.1875f, 75.0f, 216.7685f, 140.0f,
		708.75f, 620.0f, 336.0f, 260.0f, 84.375f, 0.8f, 0.5f, 0.65f, 507.2f, 420.0f };
	struct Body { float x, y, radius; };
	struct Ride
	{
		float x = 0, y = 0;
		LivingMount::State motion = {};
		FormationFollow::State follow = {};
		FormationPeople::Clearance clearance;
		float sampleTimer = 0;
		float minimumGap = 1.0e9f;

		void Step(const FormationFollow::Target& target, const std::vector<Body>& people)
		{
			float s = std::sin(motion.heading), c = std::cos(motion.heading);
			sampleTimer -= dt;
			if (sampleTimer <= 0) {
				sampleTimer = 0.1f;
				clearance = {};
				for (const Body& b : people) {
					float dx = b.x - x, dy = b.y - y;
					FormationPeople::Fold(clearance, dx * s + dy * c, dx * c - dy * s,
						b.radius, nose, tail, halfWidth);
				}
			}
			auto command = FormationFollow::Step(follow, x, y, motion.heading, std::fabs(motion.speed) / 70,
				4.8f, target, {}, {}, dt);
			FormationPeople::GiveWay(follow, command, clearance, motion.speed / 70, horse.acceleration / 70, dt);
			auto move = LivingMount::Step(motion, horse, AiMountReins::Reins({ command.throttle,
				command.reverse, command.brake, command.steer, 4.8f, false, command.pace }), 91.875f, dt);
			x += move.worldX * dt;
			y += move.worldY * dt;
			s = std::sin(motion.heading); c = std::cos(motion.heading);
			for (const Body& b : people) {
				float dx = b.x - x, dy = b.y - y;
				float along = dx * s + dy * c, across = dx * c - dy * s;
				float longitudinal = std::fmax(0, along > 0 ? along - nose : -along - tail);
				float lateral = std::fmax(0, std::fabs(across) - halfWidth);
				float gap = std::sqrt(longitudinal * longitudinal + lateral * lateral) - b.radius;
				minimumGap = std::fmin(minimumGap, gap);
			}
		}
	};
}

int main()
{
	//a brahmin's flank reaches the lane even when an npc-sized circle would miss it
	FormationPeople::Clearance small, large;
	FormationPeople::Fold(small, 400, 200, 25, nose, tail, halfWidth);
	FormationPeople::Fold(large, 400, 200, 150, nose, tail, halfWidth);
	assert(small.ahead == FormationPeople::kClear && large.ahead < 200);

	//a horse arriving at a row of people stops or goes around without touching anyone
	for (float radius : { 35.0f, 150.0f }) {
		Ride ride;
		ride.motion.speed = 336;
		std::vector<Body> row;
		for (int i = -4; i <= 4; ++i) row.push_back({ i * 140.0f, 1200, radius });
		for (int i = 0; i < 1800; ++i) ride.Step({ 0, 2500, 0, 120, true }, row);
		std::printf("row radius %.0f: minimum gap %.1f, recoveries %u\n", radius, ride.minimumGap, ride.follow.recoveries);
		assert(ride.minimumGap > 0 && ride.follow.recoveries == 0);
	}

	//same lane: the guard catches the caravan and then travels behind it without contact
	Ride following;
	for (int i = 0; i < 2400; ++i) {
		float leader = 1100 + i * dt * 120;
		following.Step({ 0, leader - 300, 0, 120, true }, { { 0, leader - 200, 150 } });
	}
	std::printf("moving brahmin: minimum gap %.1f, progress %.0f\n", following.minimumGap, following.y);
	assert(following.minimumGap > 0 && following.y > 3000 && following.y < 5900);

	//the wider escort slot keeps the horse clear of both guards and the pack animal
	Ride flank;
	flank.x = 450; flank.y = -300;
	LeaderMotion::State leaderMotion;
	for (int i = 0; i < 2400; ++i) {
		float y = i * dt * 120;
		auto target = LeaderMotion::Sample(leaderMotion, 1, 0, y, 0, 450, 300, dt);
		flank.Step(target, { { 0, y, 35 }, { 0, y - 180, 150 }, { 80, y - 280, 35 } });
	}
	std::printf("caravan flank: minimum gap %.1f, progress %.0f\n", flank.minimumGap, flank.y);
	assert(flank.minimumGap > 0 && flank.y > 3000 && flank.y < 4800);
	assert(std::fabs(flank.x - 450) < 10 && std::fabs(flank.motion.heading) < 0.1f);
	assert(std::fabs(flank.motion.speed - 120) < 5);

	//a caravan turning either way still leaves room for the brahmin and its walking guard
	for (float turn : { -1.0f, 1.0f }) {
		Ride bend;
		bend.x = 450; bend.y = -300;
		LeaderMotion::State turning;
		float x = 0, y = 0;
		for (int i = 0; i < 2400; ++i) {
			float heading = turn * std::fmin(1.5707963f, std::fmax(0.0f, (i * dt - 10) * 0.1f));
			float s = std::sin(heading), c = std::cos(heading);
			x += s * 120 * dt; y += c * 120 * dt;
			auto target = LeaderMotion::Sample(turning, 1, x, y, heading, 450, 300, dt);
			bend.Step(target, { { x, y, 35 }, { x - s * 180, y - c * 180, 150 },
				{ x + c * 80 - s * 280, y - s * 80 - c * 280, 35 } });
		}
		std::printf("turn %+.0f: minimum gap %.1f\n", turn, bend.minimumGap);
		assert(bend.minimumGap > 0);
	}

	//someone standing still in the way is waited on, then gone round without touching them
	for (float across : {-20.0f, 0.0f, 20.0f}) {
		Ride blocked;
		std::vector<Body> person = {{across, 230, 35}};
		for (int i = 0; i < 1800; ++i) blocked.Step({0, 700, 0, 0, true}, person);
		std::printf("person standing at %+.0f: minimum gap %.1f, progress %.0f\n", across, blocked.minimumGap, blocked.y);
		assert(blocked.minimumGap > 0 && blocked.y > 330);
	}

	//someone alongside a stood horse leaves it no pivot: it waits its patience, then walks straight on past them untouched
	for (float across : {-110.0f, 110.0f}) {
		Ride boxed;
		std::vector<Body> beside = {{across, 20, 35}};
		float stoodFor = 0;
		for (int i = 0; i < 60 * 60 && boxed.y < 600; ++i) {
			boxed.Step({0, 2000, 0, 0, true}, beside);
			if (boxed.y < 1) stoodFor += dt;
		}
		std::printf("person beside at %+.0f: stood %.1f s, minimum gap %.1f, progress %.0f\n", across, stoodFor, boxed.minimumGap, boxed.y);
		assert(boxed.minimumGap > 0 && boxed.y >= 600 && stoodFor > 10);
	}

	//boxed in with someone on its own track ahead as well it never moves into anyone
	{
		Ride boxed;
		std::vector<Body> people = {{110, 20, 35}, {0, 260, 35}};
		for (int i = 0; i < 60 * 60; ++i) boxed.Step({0, 2000, 0, 0, true}, people);
		std::printf("boxed in: minimum gap %.1f, moved %.0f\n", boxed.minimumGap, std::hypot(boxed.x, boxed.y));
		assert(boxed.minimumGap > 0 && std::hypot(boxed.x, boxed.y) < 20);
	}

	//a walker behind interrupts an existing recovery; persistent waiting never retriggers it
	FormationFollow::State state;
	state.phase = FormationFollow::kReversing;
	state.reverseTime = 1;
	FormationFollow::Command reversing;
	reversing.reverse = 0.8f;
	FormationPeople::Clearance behind;
	FormationPeople::Fold(behind, -190, 0, 35, nose, tail, halfWidth);
	FormationPeople::GiveWay(state, reversing, behind, -1, 2, dt);
	assert(reversing.reverse == 0 && reversing.brake == 1 && state.phase == FormationFollow::kFollowing);
	for (int i = 0; i < 600; ++i) {
		auto waiting = FormationFollow::Step(state, 0, 0, 0, 0, 4.8f, { 0, 1000, 0, 120, true }, {}, {}, dt);
		FormationPeople::Clearance blocked;
		blocked.ahead = 0;
		FormationPeople::GiveWay(state, waiting, blocked, 0, 2, dt);
		assert(waiting.throttle == 0 && waiting.reverse == 0 && waiting.brake == 1);
		assert(state.phase == FormationFollow::kFollowing && state.stuckTime == 0);
	}
	std::puts("PASS formation clearance, real horse reins, moving caravan and recovery safety");
}
