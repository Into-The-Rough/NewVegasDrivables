#pragma once
#include "Fleet.h"
#include "LaneTraffic.h"
#include "World.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

//the replay: road geometry once, then frames at kTraceHz for the viewer
namespace Sim {
	constexpr float kTraceHz = 10.0f;
	constexpr float kTraceStep = 50.0f; //road sampled every this many units

	class Trace {
	public:
		void Begin(const World& world)
		{
			char buf[96];
			head = "\"roads\":[";
			for (size_t r = 0; r < world.roads.size(); ++r) {
				const Lanes::Road& road = world.roads[r];
				std::string centre, left, right, lane0, lane1, along;
				const float w = road.trafficHalfWidth;
				for (float s = 0;; s += kTraceStep) {
					float a = std::min(s, road.length);
					Lanes::Station st = Lanes::At(road, a);
					auto add = [&](std::string& out, float across) {
						Lanes::Point p = Lanes::Place(road, a, across);
						std::snprintf(buf, sizeof buf, "%s%.0f,%.0f", out.empty() ? "" : ",", p.x, p.y);
						out += buf;
					};
					add(centre, 0);
					add(left, -st.left);
					add(right, st.right);
					add(lane0, Lanes::Lane(road, a, 0, w));
					add(lane1, Lanes::Lane(road, a, 1, w));
					std::snprintf(buf, sizeof buf, "%s%.0f", along.empty() ? "" : ",", a);
					along += buf;
					if (a >= road.length) break;
				}
				head += std::string(r ? "," : "") + "{\"name\":\"" + world.names[r] + "\",\"along\":[" + along + "],\"centre\":[" + centre + "],\"left\":[" + left
					+ "],\"right\":[" + right + "],\"lane0\":[" + lane0 + "],\"lane1\":[" + lane1 + "],\"narrow\":[";
				for (size_t k = 0; k < road.narrow.size(); ++k) {
					std::snprintf(buf, sizeof buf, "%s[%.0f,%.0f]", k ? "," : "", road.narrow[k].begin, road.narrow[k].end);
					head += buf;
				}
				head += "]}";
			}
			head += "],\"links\":[";
			for (size_t k = 0; k < world.links.size(); ++k) {
				const Lanes::Link& l = world.links[k];
				std::snprintf(buf, sizeof buf, "%s[%u,%u,%.0f,%.0f,%d]", k ? "," : "", l.secondary, l.primary, l.begin, l.end, l.reversed ? 1 : 0);
				head += buf;
			}
			head += "],\"statics\":[";
			bool first = true;
			for (const Static& s : world.statics) {
				float xs[4], ys[4];
				s.box.Corners(xs, ys);
				std::snprintf(buf, sizeof buf, "%s{\"c\":[%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f,%.0f],", first ? "" : ",", xs[0], ys[0], xs[1], ys[1], xs[2], ys[2], xs[3],
					ys[3]);
				head += buf;
				std::snprintf(buf, sizeof buf, "\"h\":%d,\"s\":%d,\"r\":\"%06X\",\"e\":\"", s.hidden ? 1 : 0, s.synthetic ? 1 : 0, s.print.ref);
				head += buf;
				head += s.edid;
				head += "\"}";
				first = false;
			}
			head += "]";
		}

		void Blockers(float t, const World& world)
		{
			char buf[96];
			std::string list;
			for (size_t r = 0; r < world.blockers.size(); ++r) {
				const Lanes::Road& road = world.roads[r];
				for (const Lanes::Blocker& b : world.blockers[r]) {
					std::string poly;
					auto add = [&](float a, float across) {
						Lanes::Point p = Lanes::Place(road, a, across);
						std::snprintf(buf, sizeof buf, "%s%.0f,%.0f", poly.empty() ? "" : ",", p.x, p.y);
						poly += buf;
					};
					float stepLen = std::max(10.0f, (b.end - b.begin) / 8);
					for (float a = b.begin; a < b.end + stepLen * .5f; a += stepLen) add(std::min(a, b.end), b.low);
					for (float a = b.end; a > b.begin - stepLen * .5f; a -= stepLen) add(std::max(a, b.begin), b.high);
					std::snprintf(buf, sizeof buf, "%s{\"r\":%u,\"k\":%d,\"b\":[%.0f,%.0f,%.0f,%.0f],\"p\":[", list.empty() ? "" : ",", unsigned(r), int(b.kind), b.begin,
						b.end, b.low, b.high);
					list += buf;
					list += poly + "]}";
				}
			}
			std::snprintf(buf, sizeof buf, "%s{\"t\":%.2f,\"list\":[", blockers.empty() ? "" : ",", t);
			blockers += buf;
			blockers += list + "]}";
		}

		void Event(float t, const char* type, uint32_t a, uint32_t b, const char* note)
		{
			char buf[128];
			std::snprintf(buf, sizeof buf, "%s{\"t\":%.2f,\"type\":\"%s\",\"a\":%u,\"b\":%u,\"note\":\"", events.empty() ? "" : ",", t, type, a, b);
			events += buf;
			for (const char* c = note; *c; ++c)
				if (*c != '"' && *c != '\\') events += *c;
			events += "\"}";
		}

		void Frame(float t, const std::vector<Car>& cars, const Lanes::State& state, float px, float py)
		{
			char buf[320];
			std::snprintf(buf, sizeof buf, "%s{\"t\":%.2f,\"p\":[%.0f,%.0f],\"r\":[", frames.empty() ? "" : ",", t, px, py);
			frames += buf;
			bool first = true;
			for (const Car& c : cars) {
				if (!c.active) continue;
				const Lanes::Plan& p = c.plan;
				uint32_t flags = (p.reverse ? 1 : 0) | (p.borrowing ? 2 : 0) | (c.suspended ? 4 : 0) | (c.ride.onRoad ? 8 : 0) | (c.ride.controlled ? 16 : 0)
					| (c.ride.located ? 32 : 0);
				std::snprintf(buf, sizeof buf, "%s[%u,%.0f,%.0f,%.3f,%.2f,%d,%u,%u,%d,%u,%.2f,%.0f,%.0f,%.1f,%d,%.0f,%u,%.0f,%d]", first ? "" : ",", c.id, c.body.x,
					c.body.y, c.body.heading, c.body.v, c.hasPlan ? int(p.wait) : -1, p.blocker, p.section, int(p.recovery), flags, p.speed, c.ride.along, c.ride.across,
					p.stuck, Reason(c.command.reason), std::min(p.stop, 99999.0f), c.road, std::min(c.swept, 99999.0f), c.heldBy);
				frames += buf;
				first = false;
			}
			frames += "],\"s\":[";
			first = true;
			for (const Lanes::Section& s : state.sections) {
				std::snprintf(buf, sizeof buf, "%s[%u,%.0f,%.0f,%d,%u,%d,%d,%d,%u]", first ? "" : ",", s.id, s.begin, s.end, int(s.held), s.grantee, s.conflict ? 1 : 0,
					s.baked ? 1 : 0, int(s.priority), s.road);
				frames += buf;
				first = false;
			}
			frames += "]}";
		}

		bool Write(const std::string& path, const std::string& meta, const std::vector<Car>& cars)
		{
			FILE* f = std::fopen(path.c_str(), "wb");
			if (!f) return false;
			std::string classes;
			char buf[160];
			for (const Car& c : cars) {
				std::snprintf(buf, sizeof buf, "%s\"%u\":[\"%s\",%.0f,%.0f,%.0f,%d,%u]", classes.empty() ? "" : ",", c.id, c.cls->name, c.cls->front, c.cls->rear,
					c.cls->halfWidth, int(c.direction), c.road);
				classes += buf;
			}
			std::string reasonList;
			for (size_t k = 0; k < reasons.size(); ++k) reasonList += std::string(k ? "," : "") + "\"" + reasons[k] + "\"";
			std::fprintf(f, "{\"meta\":%s,%s,\"classes\":{%s},\"reasons\":[%s],\"blockers\":[%s],\"events\":[%s],\"frames\":[", meta.c_str(), head.c_str(),
				classes.c_str(), reasonList.c_str(), blockers.c_str(), events.c_str());
			std::fwrite(frames.data(), 1, frames.size(), f);
			std::fputs("]}\n", f);
			std::fclose(f);
			return true;
		}

	private:
		std::string head, blockers, events, frames;
		std::vector<std::string> reasons;

		int Reason(const char* reason)
		{
			if (!reason) reason = "";
			for (size_t k = 0; k < reasons.size(); ++k)
				if (reasons[k] == reason) return int(k);
			reasons.push_back(reason);
			return int(reasons.size() - 1);
		}
	};
}
