#include "../dynamics/DetourPlan.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace DetourPlan;

static unsigned failures = 0;

static void Check(bool result, const char* name)
{
	std::printf("%s %s\n", result ? "PASS" : "FAIL", name);
	if (!result) ++failures;
}

struct Box {
	float x0, y0, x1, y1;
	//a thin thing the rays miss, only the hull's sweep finds it
	bool seen = true;
};

static bool Crosses(const Box& box, Point a, Point b)
{
	float t0 = 0, t1 = 1, dx = b.x - a.x, dy = b.y - a.y;
	const float p[4] = {-dx, dx, -dy, dy}, q[4] = {a.x - box.x0, box.x1 - a.x, a.y - box.y0, box.y1 - a.y};
	for (unsigned i = 0; i < 4; ++i) {
		if (p[i] == 0) {
			if (q[i] < 0) return false;
			continue;
		}
		float t = q[i] / p[i];
		if (p[i] < 0) t0 = std::fmax(t0, t);
		else t1 = std::fmin(t1, t);
		if (t0 > t1) return false;
	}
	return true;
}

//a road running north along x = 0, a strip of this half width, things standing on it and ground under it
struct World {
	std::vector<Box> boxes;
	std::function<float(float, float)> height = [](float, float) {
		return 0.0f;
	};
	std::function<bool(float, float)> ground = [](float, float) {
		return true;
	};
	float strip = 150, body = 35;
	unsigned floors = 0, opens = 0, rooms = 0;

	bool Blocked(Point a, Point b, bool all) const
	{
		for (const Box& box : boxes)
			if ((all || box.seen) && Crosses(box, a, b)) return true;
		return false;
	}

	Ground Floor(Point at)
	{
		++floors;
		if (!ground(at.x, at.y)) return {};
		float h = height(at.x, at.y), gx = height(at.x + 1, at.y) - h, gy = height(at.x, at.y + 1) - h;
		return {true, h, 1 / std::sqrt(1 + gx * gx + gy * gy)};
	}

	bool Open(Point a, Point b)
	{
		++opens;
		return !Blocked(a, b, false);
	}

	Room Clearance(Point at, float heading, float reach)
	{
		++rooms;
		Room room{reach, reach};
		for (int side : {-1, 1}) {
			float rx = std::cos(heading) * side, ry = -std::sin(heading) * side;
			for (float d = 0; d <= reach; d += 2)
				if (Blocked({at.x, at.y, 0}, {at.x + rx * d, at.y + ry * d, 0}, false)) {
					(side > 0 ? room.right : room.left) = d;
					break;
				}
		}
		return room;
	}

	Strip Road(Point at) { return {std::fabs(at.x) <= strip - body, at.y}; }
};

static Request Ask(float goal, bool wheeled = true, float heading = 0)
{
	Request request;
	request.start = {0, 0, 0};
	request.aim = {0, goal, 0};
	request.heading = heading;
	request.goal = goal;
	request.slack = 150;
	request.params.wheeled = wheeled;
	return request;
}

static Status Run(Planner& planner, World& world, const Request& request, unsigned budget = 1000000)
{
	if (!planner.Begin(request)) return Status::None;
	Status status = Status::Running;
	for (unsigned guard = 0; status == Status::Running && guard < 1000000; ++guard) status = planner.Step(world, budget);
	return status;
}

static float Gap(Point p, Point a, Point b)
{
	float dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy;
	float t = l > 0 ? std::fmax(0.0f, std::fmin(1.0f, ((p.x - a.x) * dx + (p.y - a.y) * dy) / l)) : 0;
	return std::hypot(p.x - a.x - dx * t, p.y - a.y - dy * t);
}

//every point stands on ground in the open, every leg between them is a move the rays find open with the body's room either side
static bool Sound(const World& world, const std::vector<Waypoint>& path, float need)
{
	if (path.size() < 2) return false;
	for (unsigned i = 0; i < path.size(); ++i) {
		const Point p = path[i].at;
		if (!world.ground(p.x, p.y) || std::fabs(p.z - world.height(p.x, p.y)) > .01f) return false;
		if (i && (path[i].room.left < need || path[i].room.right < need)) return false;
		if (!i) continue;
		const Point a = path[i - 1].at;
		if (world.Blocked(a, p, false)) return false;
		for (const Box& box : world.boxes) {
			if (!box.seen) continue;
			for (float t = 0; t <= 1; t += .02f) {
				Point q{a.x + (p.x - a.x) * t, a.y + (p.y - a.y) * t, 0};
				float cx = std::fmax(box.x0, std::fmin(q.x, box.x1)), cy = std::fmax(box.y0, std::fmin(q.y, box.y1));
				if (std::hypot(q.x - cx, q.y - cy) < need - kCell * .71f) return false;
			}
		}
	}
	return true;
}

static float Widest(const std::vector<Waypoint>& path)
{
	float widest = 0;
	for (const auto& point : path) widest = std::fmax(widest, std::fabs(point.at.x));
	return widest;
}

int main()
{
	const float need = 35 + 15;
	{
		//a barrier across the whole road, a wall closing the verge to the left, open ground to the right
		World world;
		world.boxes = {{-160, 300, 160, 340}, {-1000, 200, -160, 340}};
		Planner planner;
		Request request = Ask(700);
		Status status = Run(planner, world, request);
		const auto& path = planner.Path();
		Check(status == Status::Found && Sound(world, path, need), "a barrier across the road with open verge on one side is gone round");
		Check(status == Status::Found && path.back().at.y >= 700 && std::fabs(path.back().at.x) <= 115 && planner.Join() >= 700,
			"the way round ends back in the road's strip at or past the goal");
		bool right = false, left = false;
		for (const auto& point : path) right = right || point.at.x > 160, left = left || point.at.x < -115;
		Check(right && !left && Widest(path) < 420, "it goes out over the open verge and no further than it must");
		Check(world.floors < 1550 / 2, "the world is read only where the search reaches");
		std::printf("barrier: %zu points, %u expanded, %u floors %u opens %u rooms, widest %.0f\n", path.size(), planner.Expansions(), world.floors, world.opens, world.rooms, Widest(path));
	}
	std::vector<Waypoint> once;
	{
		//a pocket opening toward the ride, which a line straight for the goal walks into
		World world;
		world.boxes = {{-240, 400, 240, 440}, {-240, 160, -200, 440}, {200, 160, 240, 440}};
		Planner planner;
		Status status = Run(planner, world, Ask(800, false));
		once = planner.Path();
		bool out = false;
		for (const auto& point : once) out = out || std::fabs(point.at.x) >= 240 + need - 20;
		Check(status == Status::Found && Sound(world, once, need) && out && once.back().at.y >= 800, "a pocket a greedy line walks into is found a way out of and round");
		std::printf("pocket: %zu points, %u expanded\n", once.size(), planner.Expansions());
		Planner stepped;
		Status budgeted = Run(stepped, world, Ask(800, false), 1);
		bool same = budgeted == status && stepped.Path().size() == once.size() && stepped.Expansions() == planner.Expansions();
		for (unsigned i = 0; same && i < once.size(); ++i)
			same = once[i].at.x == stepped.Path()[i].at.x && once[i].at.y == stepped.Path()[i].at.y && once[i].room.left == stepped.Path()[i].room.left;
		Check(same, "a search stepped one cell at a time finds the same way as one run through");
	}
	{
		World world;
		world.boxes = {{-140, 120, 140, 160}, {-140, -160, 140, -120}, {-160, -160, -120, 160}, {120, -160, 160, 160}};
		Planner planner;
		Request request = Ask(700);
		request.params.maxExpansions = 3000;
		Status status = Run(planner, world, request);
		Check(status == Status::None && planner.Expansions() <= 3000, "walled in on every side it reports no way within its bound");
	}
	{
		auto ledge = [&](float step, bool wheeled = true) {
			World world;
			world.height = [step](float, float y) {
				return y > 220 ? step : 0.0f;
			};
			Planner planner;
			Request request = Ask(600, wheeled);
			request.params.climb = 20;
			request.params.drop = 60;
			return Run(planner, world, request) == Status::Found && Sound(world, planner.Path(), need);
		};
		Check(!ledge(45) && ledge(15), "a ledge higher than the climb is not crossed, a lower one is");
		Check(!ledge(-80) && ledge(-40), "a drop deeper than allowed is not taken, a shallower one is");
		Check(!ledge(45, false), "a living mount keeps to the same climb");
	}
	{
		auto gap = [&](float width, std::vector<Waypoint>* out = nullptr) {
			World world;
			world.boxes = {{-1200, 300, -width / 2, 340}, {width / 2, 300, 1200, 340}};
			Planner planner;
			Status status = Run(planner, world, Ask(600));
			if (out) *out = planner.Path();
			return status == Status::Found && Sound(world, planner.Path(), need);
		};
		std::vector<Waypoint> through;
		Check(!gap(80) && gap(140, &through), "a gap narrower than the body and its margins is refused, a wider one taken");
		bool centred = through.size() >= 2;
		for (unsigned i = 1; i < through.size(); ++i)
			if (through[i - 1].at.y < 300 && through[i].at.y > 340) centred = centred && std::fabs(through[i - 1].at.x) < 20 && std::fabs(through[i].at.x) < 20;
		Check(centred, "the way through the gap runs down its middle");
	}
	{
		//a post the rays never see, the hull's sweep reports it
		World world;
		world.boxes = {{-5, 395, 5, 405, false}};
		Planner planner;
		Status status = Run(planner, world, Ask(700));
		bool struck = false;
		for (unsigned i = 1; i < planner.Path().size(); ++i) struck = struck || Gap({0, 400, 0}, planner.Path()[i - 1].at, planner.Path()[i].at) < 35;
		Check(status == Status::Found && struck, "a thin post the rays miss lies on the first way found");
		bool again = planner.Shut({0, 400, 0}, 5 + 35);
		status = Status::Running;
		while (status == Status::Running) status = planner.Step(world, 7);
		bool clear = status == Status::Found && planner.Shuts() == 1;
		for (unsigned i = 1; clear && i < planner.Path().size(); ++i) clear = Gap({0, 400, 0}, planner.Path()[i - 1].at, planner.Path()[i].at) >= 5 + 35;
		Check(again && clear && Sound(world, planner.Path(), need), "reported through Shut it is gone round on the re-plan");
		Request request = Ask(700);
		request.params.maxShuts = 1;
		Run(planner, world, request);
		planner.Shut({0, 400, 0}, 40);
		Check(!planner.Shut({0, 500, 0}, 40) && planner.State() == Status::None, "re-plans are bounded");
	}
	{
		World world;
		Planner wheel, horse;
		Run(wheel, world, Ask(700, true, 1.5707963f));
		Run(horse, world, Ask(700, false, 1.5707963f));
		auto first = [](const Planner& planner) {
			const auto& path = planner.Path();
			if (path.size() < 2) return 10.0f;
			return std::fabs(std::remainder(std::atan2(path[1].at.x - path[0].at.x, path[1].at.y - path[0].at.y) - 1.5707963f, kTwoPi));
		};
		Check(wheel.State() == Status::Found && first(wheel) <= .8f + 1e-4f, "a wheeled ride's first move keeps near its heading");
		Check(horse.State() == Status::Found && first(horse) > 1.2f && horse.Path().size() == 2, "a horse turns where it stands and goes straight for the road");
	}
	{
		//a clear road ahead is one straight leg, the room read either side of it
		World world;
		world.boxes = {{-400, -400, -120, 2000}, {130, -400, 400, 2000}};
		Planner planner;
		Status status = Run(planner, world, Ask(600));
		const auto& path = planner.Path();
		Check(status == Status::Found && path.size() == 2 && std::fabs(path[1].room.left - 120) < 3 && std::fabs(path[1].room.right - 130) < 3,
			"each point carries the clear room to either side of its leg");
	}
	{
		//a barrier with open verge to the right, 500 ahead of a ride that turns no tighter than a circle of 200
		World world;
		world.boxes = {{-160, 500, 160, 540}, {-1200, 400, -160, 540}};
		auto gentle = [&](const std::vector<Waypoint>& path, float radius) {
			if (path.size() < 3) return false;
			float last = 0;
			for (unsigned i = 1; i < path.size(); ++i) {
				const float dx = path[i].at.x - path[i - 1].at.x, dy = path[i].at.y - path[i - 1].at.y, heading = std::atan2(dx, dy);
				if (i > 1 && std::fabs(std::remainder(heading - last, kTwoPi)) > kTwoPi / 8 + .01f) return false;
				if (i + 1 < path.size() && std::hypot(dx, dy) < kTurnChord * radius - 1) return false;
				last = heading;
			}
			return std::fabs(std::remainder(last, kTwoPi)) <= kTwoPi / 8 + .01f;
		};
		Planner circle, plain;
		Request request = Ask(1100);
		Run(plain, world, request);
		request.params.turnRadius = 200;
		Status status = Run(circle, world, request);
		Check(status == Status::Found && Sound(world, circle.Path(), need) && gentle(circle.Path(), 200),
			"a ride with a turning circle rounds the barrier an eighth of a turn at a time, each a chord of its circle apart, and comes onto the road along it");
		Check(plain.State() == Status::Found && !gentle(plain.Path(), 200), "without a turning circle the same way round turns tighter than that");
		Planner stepped;
		Status budgeted = Run(stepped, world, request, 1);
		bool same = budgeted == status && stepped.Path().size() == circle.Path().size();
		for (unsigned i = 0; same && i < circle.Path().size(); ++i)
			same = stepped.Path()[i].at.x == circle.Path()[i].at.x && stepped.Path()[i].at.y == circle.Path()[i].at.y;
		Check(same, "a budgeted search with a turning circle finds the same way");
	}
	const float chord = kTurnChord * 200 - 1;
	auto leg = [](const std::vector<Waypoint>& path, unsigned i) {
		return std::atan2(path[i].at.x - path[i - 1].at.x, path[i].at.y - path[i - 1].at.y);
	};
	auto off = [](float a, float b) {
		return std::fabs(std::remainder(a - b, kTwoPi));
	};
	{
		//open ground, the road off to the left of a ride heading a little south of east, then due east with no ground a cell east of it
		World world;
		Planner straight, turned;
		Request request = Ask(700, true, 1.745f);
		request.params.turnRadius = 200;
		Status status = Run(straight, world, request);
		const auto& path = straight.Path();
		Check(status == Status::Found && Sound(world, path, need) && path.size() >= 3 && off(leg(path, 1), 1.5707963f) < .01f && std::hypot(path[1].at.x, path[1].at.y) < chord
				&& std::hypot(path[1].at.x, path[1].at.y) >= kTurnTangent * 200,
			"a ride with a turning circle whose first move runs straight on makes its first corner a tangent of its circle on, short of a chord");
		world.ground = [](float x, float y) {
			return std::fabs(x - 40) > 5 || std::fabs(y) > 5;
		};
		request.heading = 1.5707963f;
		status = Run(turned, world, request);
		const auto& bent = turned.Path();
		Check(status == Status::Found && Sound(world, bent, need) && bent.size() >= 3 && off(leg(bent, 1), .78539816f) < .01f && std::hypot(bent[1].at.x, bent[1].at.y) >= chord,
			"a first move an eighth off its heading is a turn, a chord of its circle runs before the next corner");
	}
	{
		//a bike stood nose-on to a wall with the road's goal behind it
		World world;
		world.boxes = {{-300, -45, 300, -25}};
		Request request = Ask(700, true, 3.14159265f);
		request.params.turnRadius = 200;
		Planner forward, backing, stepped, horse;
		Check(Run(forward, world, request) == Status::None && forward.ForwardFrom() == 0, "with no reverse gear a ride nose-on to a wall with its road behind finds no way");
		request.params.reverse = true;
		Status status = Run(backing, world, request);
		const auto& path = backing.Path();
		const unsigned shift = backing.ForwardFrom();
		bool flags = status == Status::Found && shift > 0 && shift + 1 < path.size() && !path[0].reverse, near = flags;
		for (unsigned i = 1; flags && i < path.size(); ++i) flags = path[i].reverse == (i <= shift);
		for (unsigned i = 1; near && i <= shift; ++i) near = std::hypot(path[i].at.x, path[i].at.y) <= request.params.reverseReach + .5f;
		Check(flags && Sound(world, path, need), "with reverse gear it opens its way backing up, those legs flagged, and rides on forwards");
		Check(near, "it backs no further than the reverse reach from where it stood");
		//the body faces opposite its travel on legs driven backing up, and turns an eighth at a time a chord of its circle apart whichever gear it is in
		bool circle = flags;
		float body = 0, run = 0, last = -1;
		for (unsigned i = 1; circle && i < path.size(); ++i) {
			const float heading = leg(path, i) + (path[i].reverse ? 3.14159265f : 0), length = std::hypot(path[i].at.x - path[i - 1].at.x, path[i].at.y - path[i - 1].at.y);
			if (i == 1) {
				circle = off(heading, request.heading) <= request.params.firstTurn;
				if (off(heading, 3.14159265f) > .01f) last = 0;
			} else if (off(heading, body) > .01f) {
				circle = off(heading, body) <= kTwoPi / 8 + .01f && (last < 0 || run - last >= chord);
				last = run;
			}
			body = heading;
			run += length;
		}
		Check(circle && off(body, 0) <= kTwoPi / 8 + .01f, "backing and forwards alike its body turns an eighth at a time a chord apart, and it comes onto the road forwards along it");
		std::printf("reverse: %zu points, forward from %u, %u expanded\n", path.size(), shift, backing.Expansions());
		Status budgeted = Run(stepped, world, request, 1);
		bool same = budgeted == status && stepped.Path().size() == path.size() && stepped.ForwardFrom() == shift;
		for (unsigned i = 0; same && i < path.size(); ++i)
			same = stepped.Path()[i].at.x == path[i].at.x && stepped.Path()[i].at.y == path[i].at.y && stepped.Path()[i].reverse == path[i].reverse;
		Check(same, "a budgeted search with reverse gear finds the same way");
		Request mount = request;
		mount.params.wheeled = false;
		bool ahead = Run(horse, world, mount) == Status::Found && horse.ForwardFrom() == 0;
		for (const auto& point : horse.Path()) ahead = ahead && !point.reverse;
		Check(ahead, "a mount never backs up, reverse gear or not");
		Request nearer = request;
		nearer.params.reverseReach = 100;
		Planner tight;
		bool within = Run(tight, world, nearer) != Status::Found || tight.ForwardFrom() > 0;
		for (unsigned i = 1; within && i <= tight.ForwardFrom(); ++i) within = std::hypot(tight.Path()[i].at.x, tight.Path()[i].at.y) <= 100.5f;
		Check(within && std::hypot(path[shift].at.x, path[shift].at.y) > 100.5f, "a shorter reverse reach keeps it closer");
		if (flags) {
			const Point shut = path[shift].at;
			bool again = backing.Shut(shut, 20);
			status = Status::Running;
			while (status == Status::Running) status = backing.Step(world, 7);
			bool clear = again && status == Status::Found && backing.Shuts() == 1 && Sound(world, backing.Path(), need);
			for (unsigned i = 1; clear && i < backing.Path().size(); ++i) clear = Gap(shut, backing.Path()[i - 1].at, backing.Path()[i].at) >= 20;
			Check(clear, "a cell its way backs through reported through Shut is left out of the re-plan");
			std::printf("reverse re-plan: %zu points, forward from %u\n", backing.Path().size(), backing.ForwardFrom());
		} else
			Check(false, "a cell its way backs through reported through Shut is left out of the re-plan");
	}
	{
		World world;
		Planner planner;
		Request request = Ask(700);
		request.params.turnRadius = 200;
		request.params.reverse = true;
		bool ahead = Run(planner, world, request) == Status::Found && planner.ForwardFrom() == 0;
		for (const auto& point : planner.Path()) ahead = ahead && !point.reverse;
		Check(ahead, "with the road ahead over open ground reverse gear goes unused");
		//the goal just astern on open road and room to back all the way to it
		Planner astern;
		request = Ask(300, true, 3.14159265f);
		request.params.turnRadius = 200;
		request.params.reverse = true;
		request.params.reverseReach = 1500;
		Status status = Run(astern, world, request);
		Check(status == Status::Found && astern.ForwardFrom() + 1 < astern.Path().size() && !astern.Path().back().reverse, "it reaches the road in forward gear, never backing onto it");
	}
	{
		//a wall just ahead and another just behind, no room to back
		World world;
		world.boxes = {{-300, -45, 300, -25}, {-300, 25, 300, 45}};
		Planner planner;
		Request request = Ask(700, true, 3.14159265f);
		request.params.turnRadius = 200;
		request.params.reverse = true;
		Status status = Run(planner, world, request);
		Check(status != Status::Found || (planner.ForwardFrom() == 0 && Sound(world, planner.Path(), need)), "with a wall close behind it does not back through it");
	}
	{
		Planner planner;
		auto bad = [&](auto mutate) {
			Request r = Ask(700);
			mutate(r);
			return !planner.Begin(r);
		};
		Check(bad([](Request& r) { r.params.turnRadius = INFINITY; })
				&& bad([](Request& r) { r.params.cell = INFINITY; })
				&& bad([](Request& r) { r.params.reach = INFINITY; })
				&& bad([](Request& r) { r.params.behind = INFINITY; })
				&& bad([](Request& r) { r.params.turnCost = INFINITY; })
				&& bad([](Request& r) { r.slack = INFINITY; }),
			"non-finite planner parameters are refused by Begin");
	}
	return failures ? 1 : 0;
}
