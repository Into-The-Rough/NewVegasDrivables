#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

//a local way round over open ground, searched on a grid laid along the line from a ride to the road ahead of it.
//the caller reads the world, only where the search reaches, and the search runs a few cells at a time.
//game units, fnv heading convention forward=(sin h, cos h), the right of a heading lies along (cos h, -sin h)
namespace DetourPlan {
	//grid spacing, half the width of the band searched, how far ahead and behind the ride it runs
	constexpr float kCell = 40, kHalfBand = 1000, kReach = 1800, kBehind = 200;
	//cells expanded in all before a search gives up, re-plans after a sweep finds what the rays missed
	constexpr unsigned kMaxExpansions = 20000, kMaxShuts = 4;
	//cost per unit run off the road's strip on top of the run, per eighth of a turn, at most per unit run where room to spare runs short of kNearRoom
	constexpr float kOffRoadCost = 1.5f, kTurnCost = 12, kNearCost = 2, kNearRoom = 60;
	//eighths of a turn a wheeled ride takes from one cell to the next
	constexpr unsigned kWheelTurnSteps = 2;
	//an eighth of a turn every this share of a turning circle's radius keeps to that circle, the most straight cells counted between turns
	constexpr float kTurnChord = .765f;
	//a corner of an eighth is rounded from this share of the radius short of it
	constexpr float kTurnTangent = .4142f;
	constexpr unsigned kMaxRuns = 24;
	//weight on the straight distance left, above 1 the search heads for the road sooner than it proves the cheapest way
	constexpr float kGreed = 3;
	//cost per unit run backing up on top of the run, once for changing from reverse to forward gear, the furthest from the start a ride backs
	constexpr float kReverseCost = 2, kGearCost = 80, kReverseReach = 600;
	constexpr float kTwoPi = 6.28318530718f;

	struct Point { float x = 0, y = 0, z = 0; };

	struct Ground {
		bool found = false;
		float height = 0, up = 0;
	};

	//clear room either side of a line of travel
	struct Room { float left = 0, right = 0; };

	struct Strip {
		bool inside = false;
		float along = 0;
		//the way the road runs there
		float heading = 0;
	};

	struct Params {
		float cell = kCell, halfBand = kHalfBand, reach = kReach, behind = kBehind;
		//height a step rises or falls by, ground steeper than rollingNormal or than grade per unit run is no rolling ground
		float climb = 20, drop = 60, rollingNormal = .85f, grade = .62f;
		//half the body's width, the margin kept beyond it either side, how far sideways room is read
		float halfWidth = 35, margin = 15, roomReach = 200;
		//how far either side of its line the body may stray, in full from strayRun on from the start, everywhere at 0
		float stray = 0, strayRun = 0;
		//the first move of a ride that keeps its heading, wheeled or a mount under way, lies this near it
		float firstTurn = .8f;
		//the tightest circle the ride turns, 0 where it turns on the spot
		float turnRadius = 0;
		float offRoadCost = kOffRoadCost, turnCost = kTurnCost, nearCost = kNearCost, nearRoom = kNearRoom, greed = kGreed;
		float reverseCost = kReverseCost, gearCost = kGearCost, reverseReach = kReverseReach;
		unsigned maxExpansions = kMaxExpansions, maxShuts = kMaxShuts;
		bool wheeled = true;
		//a ride with a turning circle may open its way backing up along its circle, then change to forward gear once
		bool reverse = false;
	};

	struct Request {
		Point start, aim;
		float heading = 0;
		//a goal is a cell in the strip at least this far along the road
		float goal = 0;
		//no goal cell lies further than this from the aim, the heuristic's allowance
		float slack = 0;
		Params params;
	};

	struct Waypoint {
		Point at;
		//room to the body's left and right
		Room room;
		//the leg arriving here is driven backing up
		bool reverse = false;
	};
	enum class Status : std::uint8_t {
		Idle,
		Running,
		Found,
		None
	};

	inline float Hypot(float x, float y) { return std::sqrt(x * x + y * y); }

	class Planner {
		static constexpr int kDu[8] = {1, 1, 0, -1, -1, -1, 0, 1};
		static constexpr int kDv[8] = {0, 1, 1, 1, 0, -1, -1, -1};
		static constexpr unsigned kStart = 8, kBacking = 9, kNone = 0xFFFFFFFFu;

		struct Cell {
			float height = 0, up = 0, along = 0, heading = 0;
			Room rooms[4];
			//0 unread, 1 found or inside, 2 none or outside
			std::uint8_t ground = 0, strip = 0;
			//a bit per axis or direction
			std::uint8_t roomRead = 0, edgeRead = 0, edgeOpen = 0;
			bool shut = false;
		};

		struct Entry {
			float f = 0, g = 0;
			std::uint32_t state = 0;
		};

		static bool After(const Entry& a, const Entry& b) { return a.f > b.f || (a.f == b.f && a.state > b.state); }

		Request m_request;
		Status m_status = Status::Idle;
		unsigned m_along = 0, m_across = 0, m_back = 0, m_side = 0, m_start = 0;
		unsigned m_expansions = 0, m_shuts = 0, m_anchor = 0, m_probe = 0, m_runs = 1, m_states = kBacking, m_ahead = 0;
		//the last index of m_path reached backing up, the waypoint forward gear starts from
		unsigned m_shift = 0, m_forward = 0;
		float m_ux = 0, m_uy = 1, m_rx = 1, m_ry = 0;
		bool m_pulling = false;
		std::vector<Cell> m_cells;
		std::vector<float> m_g;
		std::vector<std::uint32_t> m_parent;
		std::vector<std::uint8_t> m_closed;
		std::vector<Entry> m_heap;
		std::vector<unsigned> m_path, m_kept, m_line;
		unsigned m_lineAt = 0;
		std::vector<Waypoint> m_points;

		const Params& P() const { return m_request.params; }

		//a search state is a cell, how it was entered and the straight cells run since the last turn, entered 0-7 forwards, 8 at the start, 9-16 backing by the body's heading
		unsigned Pack(unsigned c, unsigned d, unsigned r) const { return (c * m_states + d) * m_runs + r; }
		unsigned CellOf(unsigned state) const { return state / m_runs / m_states; }
		unsigned DirOf(unsigned state) const { return state / m_runs % m_states; }
		unsigned RunOf(unsigned state) const { return state % m_runs; }

		//straight cells in a direction before the ride may turn an eighth again
		unsigned Need(unsigned d) const
		{
			if (m_runs == 1) return 0;
			const float run = P().cell * ((d & 1) ? 1.41421356f : 1.0f);
			return (std::min)(m_runs - 1, unsigned(std::ceil(kTurnChord * P().turnRadius / run)));
		}

		//the run a straight first move leaves a ride at, its first corner comes a tangent of its circle on
		unsigned Lead(unsigned d) const
		{
			if (m_runs == 1) return 0;
			const float run = P().cell * ((d & 1) ? 1.41421356f : 1.0f);
			const unsigned need = Need(d);
			return need - (std::min)(need, unsigned(std::ceil(kTurnTangent * P().turnRadius / run))) + 1;
		}

		Point Flat(unsigned c) const
		{
			float u = (float(c / m_across) - float(m_back)) * P().cell, v = (float(c % m_across) - float(m_side)) * P().cell;
			return {m_request.start.x + m_ux * u + m_rx * v, m_request.start.y + m_uy * u + m_ry * v, m_cells[c].height};
		}

		float DirHeading(unsigned d) const
		{
			return std::atan2(kDu[d] * m_ux + kDv[d] * m_rx, kDu[d] * m_uy + kDv[d] * m_ry);
		}

		int Neighbour(unsigned c, unsigned d) const
		{
			int u = int(c / m_across) + kDu[d], v = int(c % m_across) + kDv[d];
			if (u < 0 || v < 0 || u >= int(m_along) || v >= int(m_across)) return -1;
			return u * int(m_across) + v;
		}

		//the room either side a body needs at a cell: its half width, its margin and as far as it may have strayed by there
		float Width(unsigned c) const
		{
			const Point at = Flat(c);
			const float run = Hypot(at.x - m_request.start.x, at.y - m_request.start.y);
			return P().halfWidth + P().margin + P().stray * (P().strayRun > 0 ? (std::min)(1.0f, run / P().strayRun) : 1.0f);
		}

		template<class World>
		bool Grounded(World& world, unsigned c, float hint)
		{
			Cell& cell = m_cells[c];
			if (!cell.ground) {
				Point at = Flat(c);
				at.z = hint;
				Ground ground = world.Floor(at);
				cell.ground = ground.found && std::isfinite(ground.height) && std::isfinite(ground.up) ? 1 : 2;
				cell.height = ground.height;
				cell.up = ground.up;
			}
			return cell.ground == 1;
		}

		template<class World>
		bool Inside(World& world, unsigned c)
		{
			Cell& cell = m_cells[c];
			if (!cell.strip) {
				Strip strip = world.Road(Flat(c));
				cell.strip = strip.inside ? 1 : 2;
				cell.along = strip.along;
				cell.heading = strip.heading;
			}
			return cell.strip == 1;
		}

		template<class World>
		Room RoomAt(World& world, unsigned c, unsigned d)
		{
			Cell& cell = m_cells[c];
			const unsigned axis = d & 3;
			if (!(cell.roomRead & (1u << axis))) {
				cell.roomRead |= std::uint8_t(1u << axis);
				cell.rooms[axis] = world.Clearance(Flat(c), DirHeading(axis), P().roomReach);
			}
			Room room = cell.rooms[axis];
			if (d >= 4) std::swap(room.left, room.right);
			return room;
		}

		//the cost of a step from c in direction d, negative where the ride cannot take it
		template<class World>
		float Move(World& world, unsigned c, unsigned d)
		{
			const int n = Neighbour(c, d);
			if (n < 0 || m_cells[n].shut || !Grounded(world, c, m_request.start.z)) return -1;
			Cell& from = m_cells[c];
			if (!Grounded(world, unsigned(n), from.height) || !(m_cells[n].up >= P().rollingNormal)) return -1;
			const float run = P().cell * ((d & 1) ? 1.41421356f : 1.0f);
			const float rise = m_cells[n].height - from.height, slope = run * P().grade;
			if (rise > (std::max)(P().climb, slope) || -rise > (std::max)(P().drop, slope)) return -1;
			const std::uint8_t bit = std::uint8_t(1u << d);
			if (!(from.edgeRead & bit)) {
				from.edgeRead |= bit;
				if (world.Open(Flat(c), Flat(unsigned(n)))) from.edgeOpen |= bit;
			}
			if (!(from.edgeOpen & bit)) return -1;
			//the body needs its room where the step leaves and where it lands, the ride already stands where it starts
			const float need = Width(unsigned(n));
			if (c != m_start) {
				const Room leaving = RoomAt(world, c, d);
				if (!((std::min)(leaving.left, leaving.right) >= Width(c))) return -1;
			}
			const Room room = RoomAt(world, unsigned(n), d);
			const float least = (std::min)(room.left, room.right);
			if (!(least >= need)) return -1;
			const float crowd = P().nearRoom > 0 ? (std::min)(1.0f, (std::max)(0.0f, (need + P().nearRoom - least) / P().nearRoom)) : 0.0f;
			return run * (1 + (Inside(world, unsigned(n)) ? 0 : P().offRoadCost) + P().nearCost * crowd);
		}

		float Heuristic(unsigned c) const
		{
			Point at = Flat(c);
			return P().greed * (std::max)(0.0f, Hypot(at.x - m_request.aim.x, at.y - m_request.aim.y) - m_request.slack);
		}

		void Push(float g, unsigned c, unsigned state)
		{
			m_heap.push_back({g + Heuristic(c), g, std::uint32_t(state)});
			std::push_heap(m_heap.begin(), m_heap.end(), After);
		}

		void Restart()
		{
			std::fill(m_g.begin(), m_g.end(), INFINITY);
			std::fill(m_parent.begin(), m_parent.end(), kNone);
			std::fill(m_closed.begin(), m_closed.end(), std::uint8_t(0));
			m_heap.clear();
			m_path.clear();
			m_kept.clear();
			m_line.clear();
			m_points.clear();
			m_pulling = false;
			m_shift = m_forward = 0;
			const unsigned state = Pack(m_start, kStart, 0);
			m_g[state] = 0;
			Push(0, m_start, state);
			m_status = Status::Running;
		}

		//the cells a straight line from a to b crosses, one 8-connected step at a time
		template<class Visit>
		bool Walk(unsigned a, unsigned b, Visit&& visit) const
		{
			int x = int(a / m_across), y = int(a % m_across);
			const int dx = int(b / m_across) - x, dy = int(b % m_across) - y;
			const int sx = dx > 0 ? 1 : dx < 0 ? -1
											   : 0,
					  sy = dy > 0 ? 1 : dy < 0 ? -1
											   : 0;
			const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
			const int major = (std::max)(ax, ay), minor = (std::min)(ax, ay);
			int error = 2 * minor - major;
			for (int i = 0; i < major; ++i) {
				int nx = x, ny = y;
				if (ax >= ay) nx += sx;
				else ny += sy;
				if (error > 0) {
					if (ax >= ay) ny += sy;
					else nx += sx;
					error -= 2 * major;
				}
				error += 2 * minor;
				unsigned d = 0;
				while (kDu[d] != nx - x || kDv[d] != ny - y) ++d;
				if (!visit(unsigned(x) * m_across + unsigned(y), d)) return false;
				x = nx;
				y = ny;
			}
			return true;
		}

		//the shortcut from the anchor to the probe, its steps laid out to be tested one at a time
		void Shortcut()
		{
			m_line.clear();
			m_lineAt = 0;
			const unsigned a = m_path[m_anchor], b = m_path[m_probe];
			if (m_anchor == 0 && P().wheeled) {
				Point from = Flat(a), to = Flat(b);
				if (std::fabs(std::remainder(std::atan2(to.x - from.x, to.y - from.y) - m_request.heading, kTwoPi)) > P().firstTurn) {
					m_line.push_back(kNone);
					return;
				}
			}
			Walk(a, b, [&](unsigned c, unsigned d) {
				m_line.push_back(c * 8 + d);
				return true;
			});
		}

		void Refuse()
		{
			m_anchor = m_probe - 1;
			m_kept.push_back(m_anchor);
			m_probe = m_anchor + 2;
			m_line.clear();
		}

		template<class World>
		void Finish(World& world)
		{
			m_points.clear();
			Room previous{INFINITY, INFINITY};
			for (unsigned k = 0; k < m_kept.size(); ++k) {
				Room leg{INFINITY, INFINITY};
				if (k + 1 < m_kept.size()) {
					Walk(m_path[m_kept[k]], m_path[m_kept[k + 1]], [&](unsigned c, unsigned d) {
						Room room = RoomAt(world, unsigned(Neighbour(c, d)), d);
						leg.left = (std::min)(leg.left, room.left);
						leg.right = (std::min)(leg.right, room.right);
						return true;
					});
					if (m_kept[k + 1] <= m_shift) std::swap(leg.left, leg.right);
				}
				Waypoint point;
				point.at = Flat(m_path[m_kept[k]]);
				point.room = {(std::min)(previous.left, leg.left), (std::min)(previous.right, leg.right)};
				point.reverse = m_kept[k] && m_kept[k] <= m_shift;
				if (m_kept[k] == m_shift) m_forward = k;
				m_points.push_back(point);
				previous = leg;
			}
			m_status = Status::Found;
		}

		//one step of string pulling, a step of the shortcut tested or the way finished once none is left
		template<class World>
		void Pull(World& world)
		{
			if (m_probe >= m_path.size()) {
				m_kept.push_back(unsigned(m_path.size()) - 1);
				Finish(world);
				return;
			}
			if (m_line.empty()) Shortcut();
			if (m_lineAt < m_line.size()) {
				const unsigned step = m_line[m_lineAt++];
				if (step == kNone || Move(world, step / 8, step % 8) < 0) Refuse();
				return;
			}
			++m_probe;
			m_line.clear();
		}

		template<class World>
		void Try(World& world, unsigned state, unsigned t, unsigned nd, unsigned nr, float extra)
		{
			const unsigned c = CellOf(state);
			const int n = Neighbour(c, t);
			if (n < 0) return;
			const float run = P().cell * ((t & 1) ? 1.41421356f : 1.0f);
			if (nd >= kBacking) {
				const Point at = Flat(unsigned(n));
				if (!(Hypot(at.x - m_request.start.x, at.y - m_request.start.y) <= P().reverseReach)) return;
				extra += run * P().reverseCost;
			}
			const float cost = Move(world, c, t);
			if (cost < 0) return;
			const unsigned next = Pack(unsigned(n), nd, nr);
			const float g = m_g[state] + cost + extra;
			if (!(g < m_g[next])) return;
			m_g[next] = g;
			m_parent[next] = state;
			Push(g, unsigned(n), next);
		}

		template<class World>
		void Expand(World& world, unsigned state)
		{
			const unsigned c = CellOf(state), d = DirOf(state), r = RunOf(state);
			//a ride with a turning circle comes onto the road running forwards within an eighth of the road's way
			if (d < kStart && c != m_start && Inside(world, c) && m_cells[c].along >= m_request.goal
				&& (m_runs == 1 || std::fabs(std::remainder(DirHeading(d) - m_cells[c].heading, kTwoPi)) <= kTwoPi / 8 + .01f)) {
				for (unsigned s = state; s != kNone; s = m_parent[s]) {
					m_path.push_back(CellOf(s));
					if (DirOf(s) >= kBacking) ++m_shift;
				}
				std::reverse(m_path.begin(), m_path.end());
				m_kept.push_back(0);
				if (m_runs > 1) {
					//its corners are the turns it can make and its change of gear, a shortcut would cut one sharper
					for (unsigned k = 1; k + 1 < m_path.size(); ++k)
						if (k == m_shift || int(m_path[k + 1]) - int(m_path[k]) != int(m_path[k]) - int(m_path[k - 1])) m_kept.push_back(k);
					m_kept.push_back(unsigned(m_path.size()) - 1);
					Finish(world);
					return;
				}
				m_anchor = 0;
				m_probe = 2;
				m_pulling = true;
				return;
			}
			if (m_expansions >= P().maxExpansions || (c == m_start && !Grounded(world, c, m_request.start.z))) {
				m_status = Status::None;
				return;
			}
			if (d == kStart) {
				//the body's heading nearest the ride's own is straight on, an eighth either side is a turn
				for (unsigned gear = 0; gear < (m_states > kBacking ? 2u : 1u); ++gear)
					for (unsigned t = 0; t < 8; ++t) {
						const unsigned body = gear ? (t + 4) & 7 : t;
						if (P().wheeled && std::fabs(std::remainder(DirHeading(body) - m_request.heading, kTwoPi)) > P().firstTurn) continue;
						const bool turn = m_runs > 1 && body != m_ahead;
						Try(world, state, t, gear ? kBacking + body : body, turn ? 1 : Lead(body), turn ? P().turnCost : 0);
					}
				return;
			}
			const bool backing = d >= kBacking;
			const unsigned body = backing ? d - kBacking : d;
			const unsigned steps = m_runs > 1 ? 1 : P().wheeled ? kWheelTurnSteps
																: 4;
			for (unsigned nb = 0; nb < 8; ++nb) {
				const unsigned turn = (std::min)((nb - body) & 7u, (body - nb) & 7u);
				if (turn > steps || (turn && r < Need(body))) continue;
				//the turning circle holds whichever way the wheels roll, so the run carries across the change of gear
				const unsigned nr = m_runs == 1 ? 0 : turn ? 1
														   : (std::min)(r + 1, m_runs - 1);
				if (backing) Try(world, state, (nb + 4) & 7, kBacking + nb, nr, float(turn) * P().turnCost);
				Try(world, state, nb, nb, nr, float(turn) * P().turnCost + (backing ? P().gearCost : 0));
			}
		}

	public:
		bool Begin(const Request& request)
		{
			m_request = request;
			m_status = Status::None;
			m_expansions = m_shuts = 0;
			const Params& p = request.params;
			if (!std::isfinite(p.cell) || !(p.cell >= 5) || !std::isfinite(p.halfBand) || !(p.halfBand >= p.cell)
				|| !std::isfinite(p.reach) || !(p.reach >= p.cell) || !std::isfinite(p.behind) || !(p.behind >= 0)
				|| !(p.halfBand / p.cell <= 200) || !((p.reach + p.behind) / p.cell <= 400)
				|| !std::isfinite(p.halfWidth) || !(p.halfWidth > 0) || !std::isfinite(p.margin) || !(p.margin >= 0)
				|| !std::isfinite(p.stray) || !(p.stray >= 0) || !std::isfinite(p.strayRun) || !(p.strayRun >= 0)
				|| !std::isfinite(p.roomReach) || !(p.roomReach >= p.halfWidth + p.margin + p.stray)
				|| !std::isfinite(p.greed) || !(p.greed >= 1) || !p.maxExpansions
				|| !std::isfinite(request.heading) || !std::isfinite(request.goal)
				|| !std::isfinite(request.start.x) || !std::isfinite(request.start.y) || !std::isfinite(request.start.z)
				|| !std::isfinite(request.aim.x) || !std::isfinite(request.aim.y)
				|| !std::isfinite(request.slack) || !(request.slack >= 0)
				|| !std::isfinite(p.turnRadius) || !(p.turnRadius >= 0) || !std::isfinite(p.turnCost) || !(p.turnCost >= 0)
				|| !std::isfinite(p.reverseCost) || !(p.reverseCost >= 0) || !std::isfinite(p.gearCost) || !(p.gearCost >= 0)
				|| !std::isfinite(p.reverseReach) || !(p.reverseReach >= 0))
				return false;
			m_back = unsigned(std::lround(p.behind / p.cell));
			m_side = unsigned(std::lround(p.halfBand / p.cell));
			m_along = m_back + unsigned(std::lround(p.reach / p.cell)) + 1;
			m_across = 2 * m_side + 1;
			m_start = m_back * m_across + m_side;
			const float dx = request.aim.x - request.start.x, dy = request.aim.y - request.start.y, length = Hypot(dx, dy);
			m_ux = length >= p.cell ? dx / length : std::sin(request.heading);
			m_uy = length >= p.cell ? dy / length : std::cos(request.heading);
			m_rx = m_uy;
			m_ry = -m_ux;
			const unsigned cells = m_along * m_across;
			const float turns = kTurnChord * p.turnRadius / p.cell;
			m_runs = p.wheeled && p.turnRadius > 0
				? (turns >= float(kMaxRuns) ? kMaxRuns : std::clamp(unsigned(std::ceil(turns)) + 1, 2u, kMaxRuns))
				: 1;
			m_states = p.reverse && m_runs > 1 ? kBacking + 8 : kBacking;
			m_ahead = 0;
			for (unsigned d = 1; d < 8; ++d)
				if (std::fabs(std::remainder(DirHeading(d) - request.heading, kTwoPi)) < std::fabs(std::remainder(DirHeading(m_ahead) - request.heading, kTwoPi))) m_ahead = d;
			m_cells.assign(cells, Cell{});
			m_g.assign(cells * m_states * m_runs, INFINITY);
			m_parent.assign(cells * m_states * m_runs, kNone);
			m_closed.assign(cells * m_states * m_runs, 0);
			m_heap.clear();
			m_heap.reserve(std::size_t(p.maxExpansions) * 8 + 1);
			m_path.reserve(cells);
			m_kept.reserve(cells);
			m_line.reserve(m_along + m_across);
			m_points.reserve(cells);
			Restart();
			return true;
		}

		//expands at most budget cells, or tests that many steps of shortcuts once a way is found
		template<class World>
		Status Step(World& world, unsigned budget)
		{
			while (m_status == Status::Running && budget) {
				if (m_pulling) {
					--budget;
					Pull(world);
					continue;
				}
				if (m_heap.empty()) {
					m_status = Status::None;
					break;
				}
				std::pop_heap(m_heap.begin(), m_heap.end(), After);
				const Entry top = m_heap.back();
				m_heap.pop_back();
				if (m_closed[top.state] || top.g > m_g[top.state]) continue;
				m_closed[top.state] = 1;
				++m_expansions;
				--budget;
				Expand(world, top.state);
			}
			return m_status;
		}

		//cells within radius of a point are shut whatever the world said of them
		void Mark(Point at, float radius)
		{
			if (m_cells.empty()) return;
			const float reach = radius + P().cell * .5f;
			for (unsigned c = 0; c < m_cells.size(); ++c) {
				Point centre = Flat(c);
				if (c != m_start && Hypot(centre.x - at.x, centre.y - at.y) <= reach) m_cells[c].shut = true;
			}
		}

		//the hull's sweep struck what the world's answers missed, the search runs again from the ride without it
		bool Shut(Point at, float radius)
		{
			if (m_status == Status::Idle || m_cells.empty()) return false;
			Mark(at, radius);
			if (++m_shuts > P().maxShuts) {
				m_status = Status::None;
				return false;
			}
			Restart();
			return true;
		}

		Status State() const { return m_status; }

		const std::vector<Waypoint>& Path() const { return m_points; }

		//the waypoint forward riding starts from, 0 where the way does not open backing up
		unsigned ForwardFrom() const { return m_forward; }

		//where along the road the way found comes back into its strip
		float Join() const { return m_path.empty() ? 0 : m_cells[m_path.back()].along; }

		unsigned Expansions() const { return m_expansions; }

		unsigned Shuts() const { return m_shuts; }

		void Clear()
		{
			m_status = Status::Idle;
			m_points.clear();
			m_path.clear();
			m_shift = m_forward = 0;
		}
	};
}
