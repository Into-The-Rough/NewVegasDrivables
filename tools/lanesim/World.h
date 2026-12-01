#pragma once
#include "Geometry.h"
#include "Json.h"
#include "LaneRoad.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

//the roads of one world, the statics near them, and which of them the streamed cells have shown the lanes so far
namespace Sim {
	constexpr float kCell = 4096.0f;
	constexpr int kGridReach = 2; //cells either side of the player's, a 5x5 grid
	constexpr float kStaticReach = 2500.0f; //statics further than this from every centre line are left out of the world

	enum class StaticsModel : uint8_t {
		Slice, //the collision's plan hulls between road +25 and +250, the engine's view
		Obnd //the bounds box, for comparison
	};

	struct Static {
		Lanes::Footprint print;
		Box box;
		std::string edid, key;
		bool hidden = false, synthetic = false, seen = false;
		//the plan hull in the static's frame the footprint's outline points into, so a slanted or shaped hull projects as itself
		std::vector<Lanes::Point> hull;
		//the same shape placed in the world, what the sweep and contacts test against, the box's corners when no hull is known
		Hull shape;
	};

	inline Hull ShapeOf(const Lanes::Footprint& f, const std::vector<Lanes::Point>& hull, const Box& box)
	{
		if (hull.size() < 3) return HullOf(box);
		Hull h;
		float c = std::cos(f.yaw), s = std::sin(f.yaw);
		for (const Lanes::Point& p : hull) {
			h.xs.push_back(f.x + p.x * c + p.y * s);
			h.ys.push_back(f.y - p.x * s + p.y * c);
			h.cx += (f.x + p.x * c + p.y * s) / hull.size();
			h.cy += (f.y - p.x * s + p.y * c) / hull.size();
		}
		for (size_t i = 0; i < h.xs.size(); ++i) h.radius = std::max(h.radius, std::hypot(h.xs[i] - h.cx, h.ys[i] - h.cy));
		return h;
	}

	struct World {
		std::vector<Lanes::Road> roads;
		std::vector<std::string> names;
		std::vector<Lanes::Link> links;
		std::vector<Static> statics;
		std::vector<std::vector<Lanes::Blocker>> projected, learned, blockers;
		std::vector<std::pair<uint32_t, uint32_t>> learnedRefs; //road, static index
		bool streaming = false;
		float playerX = 0, playerY = 0;
		uint32_t projections = 0;
	};

	inline bool ReadFile(const std::string& path, std::string& out)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file.good()) return false;
		std::stringstream text;
		text << file.rdbuf();
		out = text.str();
		return true;
	}

	//trafficHalfWidth is set before Prepare and left alone
	inline const char* LoadRoad(const std::string& path, float trafficHalfWidth, Lanes::Road& road)
	{
		std::string text;
		if (!ReadFile(path, text)) return "road file missing";
		if (!Lanes::Parse(text.c_str(), road)) return "road file does not parse";
		road.trafficHalfWidth = trafficHalfWidth;
		return Lanes::Prepare(road);
	}

	inline uint32_t ParseRef(const std::string& ref)
	{
		size_t colon = ref.rfind(':');
		std::string hex = colon == std::string::npos ? ref : ref.substr(colon + 1);
		return uint32_t(std::strtoul(hex.c_str(), nullptr, 16));
	}

	inline Box BoxOf(const Lanes::Footprint& f)
	{
		return StaticBox(f.x, f.y, f.z, f.yaw, f.minX, f.maxX, f.minY, f.maxY, f.minZ, f.maxZ);
	}

	inline float CentreDistance(const World& world, float x, float y)
	{
		float best = 1.0e9f;
		for (const Lanes::Road& road : world.roads)
			for (size_t i = 0; i + 1 < road.nodes.size(); ++i) {
				const Lanes::Point& a = road.nodes[i].point;
				const Lanes::Point& b = road.nodes[i + 1].point;
				best = std::min(best, PointSegment(x, y, a.x, a.y, b.x, b.y));
			}
		return best;
	}

	//the fixed statics of one file, one footprint per collision slice hull or the bounds box, already loaded ones skipped
	inline int LoadStatics(const std::string& path, World& world, StaticsModel model)
	{
		std::string text;
		if (!ReadFile(path, text)) return -1;
		Json root;
		if (!JsonReader(text).Read(root)) return -2;
		const Json* list = root.Get("statics");
		if (!list) return -2;
		std::set<std::string> have;
		for (const Static& s : world.statics) have.insert(s.key);
		int count = 0;
		for (const Json& s : list->items) {
			if (!s.Bool("fixed", false)) continue;
			const Json* obnd = s.Get("obnd");
			const Json* slice = s.Get("slice");
			float scale = float(s.Num("scale", 1));
			Lanes::Footprint base;
			base.x = float(s.Num("x", 0));
			base.y = float(s.Num("y", 0));
			base.z = float(s.Num("z", 0));
			base.yaw = float(s.Num("rz", 0));
			base.ref = ParseRef(s.Str("ref", "0"));
			std::vector<Lanes::Footprint> prints;
			std::vector<std::vector<Lanes::Point>> hulls;
			if (model == StaticsModel::Slice && slice && slice->type == Json::Type::Array) {
				float low = float(s.Num("sliceLow", base.z)), high = float(s.Num("sliceHigh", base.z));
				for (const Json& hull : slice->items) {
					if (hull.items.empty()) continue;
					Lanes::Footprint f = base;
					f.minX = f.minY = 1.0e9f;
					f.maxX = f.maxY = -1.0e9f;
					std::vector<Lanes::Point> outline;
					for (const Json& p : hull.items) {
						if (p.items.size() < 2) continue;
						f.minX = std::min(f.minX, float(p.items[0].number) * scale);
						f.maxX = std::max(f.maxX, float(p.items[0].number) * scale);
						f.minY = std::min(f.minY, float(p.items[1].number) * scale);
						f.maxY = std::max(f.maxY, float(p.items[1].number) * scale);
						outline.push_back({float(p.items[0].number) * scale, float(p.items[1].number) * scale, 0});
					}
					if (f.minX > f.maxX) continue;
					f.z = low;
					f.minZ = 0;
					f.maxZ = high - low;
					prints.push_back(f);
					hulls.push_back(std::move(outline));
				}
			} else if (obnd && obnd->items.size() == 6) {
				Lanes::Footprint f = base;
				f.minX = float(obnd->items[0].number) * scale;
				f.minY = float(obnd->items[1].number) * scale;
				f.minZ = float(obnd->items[2].number) * scale;
				f.maxX = float(obnd->items[3].number) * scale;
				f.maxY = float(obnd->items[4].number) * scale;
				f.maxZ = float(obnd->items[5].number) * scale;
				prints.push_back(f);
			}
			for (size_t k = 0; k < prints.size(); ++k) {
				Static st;
				st.print = prints[k];
				if (k < hulls.size() && hulls[k].size() >= 3) st.hull = hulls[k];
				st.key = s.Str("ref", "0") + "#" + std::to_string(k);
				if (have.count(st.key)) continue;
				st.box = BoxOf(st.print);
				if (CentreDistance(world, st.box.cx, st.box.cy) > kStaticReach + st.box.radius) continue;
				st.edid = s.Str("edid", "");
				have.insert(st.key);
				st.shape = ShapeOf(st.print, st.hull, st.box);
				world.statics.push_back(st);
				if (!world.statics.back().hull.empty()) {
					world.statics.back().print.outline = world.statics.back().hull.data();
					world.statics.back().print.outlineCount = uint32_t(world.statics.back().hull.size());
				}
				++count;
			}
		}
		return count;
	}

	inline bool CellLoaded(const World& world, float x, float y)
	{
		if (!world.streaming) return true;
		int cx = int(std::floor(x / kCell)), cy = int(std::floor(y / kCell));
		int px = int(std::floor(world.playerX / kCell)), py = int(std::floor(world.playerY / kCell));
		return std::abs(cx - px) <= kGridReach && std::abs(cy - py) <= kGridReach;
	}

	inline void Combine(World& world)
	{
		world.blockers.resize(world.roads.size());
		for (size_t r = 0; r < world.roads.size(); ++r) {
			world.blockers[r] = world.projected[r];
			world.blockers[r].insert(world.blockers[r].end(), world.learned[r].begin(), world.learned[r].end());
		}
	}

	//statics whose cells have loaded become known, blockers once seen are kept, true when the blockers changed
	inline bool Reveal(World& world, bool force = false)
	{
		world.projected.resize(world.roads.size());
		world.learned.resize(world.roads.size());
		bool grew = force;
		for (Static& s : world.statics) {
			if (s.seen || s.hidden) continue;
			if (!CellLoaded(world, s.print.x, s.print.y)) continue;
			s.seen = true;
			grew = true;
		}
		if (!grew) return false;
		std::vector<Lanes::Footprint> prints;
		for (const Static& s : world.statics)
			if (s.seen) prints.push_back(s.print);
		for (size_t r = 0; r < world.roads.size(); ++r) Lanes::Project(world.roads[r], prints.data(), uint32_t(prints.size()), world.projected[r]);
		Combine(world);
		++world.projections;
		return true;
	}

	//the true place on a road by plain nearest distance in three dimensions, for judging Locate's answer
	inline float TrueAlong(const Lanes::Road& road, float x, float y, float z, float& gap)
	{
		float best = 1.0e9f, along = 0;
		for (size_t i = 0; i + 1 < road.nodes.size(); ++i) {
			const Lanes::Point& a = road.nodes[i].point;
			const Lanes::Point& b = road.nodes[i + 1].point;
			float dx = b.x - a.x, dy = b.y - a.y, l = dx * dx + dy * dy;
			float t = l > 0 ? std::clamp(((x - a.x) * dx + (y - a.y) * dy) / l, 0.0f, 1.0f) : 0.0f;
			float d = std::hypot(std::hypot(x - a.x - dx * t, y - a.y - dy * t), z - (a.z + (b.z - a.z) * t));
			if (d < best) {
				best = d;
				along = road.along[i] + t * (road.along[i + 1] - road.along[i]);
			}
		}
		gap = best;
		return along;
	}

	//a place on one road carried over a link to another, false when no link joins them there
	inline bool CarryAlong(const World& world, uint32_t from, uint32_t to, float along, float& out)
	{
		if (from == to) {
			out = along;
			return true;
		}
		float across;
		for (const Lanes::Link& link : world.links) {
			if (link.secondary == from && link.primary == to && Lanes::ToPrimary(link, along, 0, out, across)) return true;
			if (link.primary == from && link.secondary == to && Lanes::ToSecondary(link, along, 0, out, across)) return true;
		}
		return false;
	}
}
