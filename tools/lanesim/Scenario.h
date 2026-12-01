#pragma once
#include "Anchors.h"
#include "Classes.h"
#include "Json.h"
#include <map>
#include <string>
#include <vector>

//a scenario file: which road, the rides and props placed by road features, streaming, and how long to run
namespace Sim {
	struct VehicleSpec {
		uint32_t id = 0;
		const VehicleClass* cls = nullptr;
		std::string direction = "0", anchor, from = "entry", road;
		float at = 0, goal = 0, across = 0, delay = 0;
		float cruise = -1, accel = -1, climb = -1, speed = 0;
		bool hasGoal = false, hasAcross = false, controlled = true, parked = false, stalled = false;
	};

	struct PropSpec {
		std::string anchor, kind = "car", road;
		float at = 0, across = 0, yaw = 0, halfX = 100, halfY = 100;
		int lane = -1;
		bool hidden = false;
	};

	struct Scenario {
		std::string name, title;
		bool statics = true, straightSweep = false, routed = false, obnd = false;
		std::vector<std::string> roads;
		float duration = 60, trafficHalfWidth = -1;
		uint32_t seed = 1;
		std::map<std::string, Json> anchors;
		std::vector<VehicleSpec> vehicles;
		std::vector<PropSpec> props;
		bool streaming = false;
		uint32_t follow = 0;
		std::string playerAnchor;
		float playerAt = 0;
		uint32_t awayRide = 0;
		float awaySeconds = 0, awayShift = 60000;
		int soakMin = 0, soakMax = 0;
	};

	inline bool LoadScenario(const std::string& text, Scenario& sc, std::string& error)
	{
		Json root;
		if (!JsonReader(text).Read(root)) {
			error = "scenario json does not parse";
			return false;
		}
		sc.name = root.Str("name", "scenario");
		sc.title = root.Str("title", "");
		sc.statics = root.Bool("statics", true);
		sc.straightSweep = root.Str("sweep", "lane") == "straight";
		sc.routed = root.Str("sweep", "lane") == "routed";
		sc.obnd = root.Str("staticsModel", "slice") == "obnd";
		if (const Json* r = root.Get("roads"))
			for (const Json& name : r->items) sc.roads.push_back(name.text);
		sc.duration = float(root.Num("duration", 60));
		sc.trafficHalfWidth = float(root.Num("trafficHalfWidth", -1));
		sc.seed = uint32_t(root.Num("seed", 1));
		if (const Json* a = root.Get("anchors"))
			for (const auto& f : a->fields) sc.anchors[f.first] = f.second;
		if (const Json* list = root.Get("vehicles"))
			for (const Json& v : list->items) {
				VehicleSpec s;
				s.id = uint32_t(v.Num("id", double(sc.vehicles.size() + 1)));
				s.cls = ClassNamed(v.Str("class", "car").c_str());
				if (!s.cls) {
					error = "unknown class " + v.Str("class", "");
					return false;
				}
				const Json* d = v.Get("direction");
				if (d && d->type == Json::Type::Number) s.direction = d->number ? "1" : "0";
				else if (d && d->type == Json::Type::String) s.direction = d->text;
				s.anchor = v.Str("anchor", "");
				s.from = v.Str("from", "entry");
				s.road = v.Str("road", "");
				s.at = float(v.Num("at", 0));
				s.hasGoal = v.Has("goal");
				s.goal = float(v.Num("goal", 0));
				s.hasAcross = v.Has("across");
				s.across = float(v.Num("across", 0));
				s.delay = float(v.Num("delay", 0));
				s.cruise = float(v.Num("cruise", -1));
				s.accel = float(v.Num("accel", -1));
				s.climb = float(v.Num("climb", -1));
				s.speed = float(v.Num("speed", 0));
				s.controlled = v.Bool("controlled", true);
				s.parked = v.Bool("parked", false);
				s.stalled = v.Bool("stalled", false);
				if (s.parked) s.controlled = false;
				sc.vehicles.push_back(s);
			}
		if (const Json* list = root.Get("props"))
			for (const Json& p : list->items) {
				PropSpec s;
				s.anchor = p.Str("anchor", "");
				s.kind = p.Str("kind", "car");
				s.road = p.Str("road", "");
				s.at = float(p.Num("at", 0));
				s.lane = int(p.Num("lane", -1));
				s.across = float(p.Num("across", 0));
				s.yaw = float(p.Num("yaw", 0));
				s.halfX = float(p.Num("halfX", 100));
				s.halfY = float(p.Num("halfY", 100));
				s.hidden = p.Bool("hidden", false);
				sc.props.push_back(s);
			}
		if (const Json* p = root.Get("player")) {
			sc.streaming = true;
			sc.follow = uint32_t(p->Num("follow", 0));
			sc.playerAnchor = p->Str("anchor", "");
			sc.playerAt = float(p->Num("at", 0));
		}
		if (const Json* a = root.Get("away")) {
			sc.awayRide = uint32_t(a->Num("ride", 0));
			sc.awaySeconds = float(a->Num("seconds", 10));
			sc.awayShift = float(a->Num("shift", 60000));
		}
		if (const Json* s = root.Get("soak")) {
			sc.soakMin = int(s->Num("min", 8));
			sc.soakMax = int(s->Num("max", 16));
		}
		return true;
	}

	inline Anchor ResolveAnchor(const Lanes::Road& road, const Json& spec, const std::vector<Lanes::Blocker>& blockers)
	{
		std::string kind = spec.Str("kind", "along");
		float scratch;
		if (kind == "narrow") return Narrow(road, spec.Str("pick", "longest"), &blockers);
		if (kind == "wide") return Wide(road, scratch, &blockers);
		if (kind == "legs") return Legs(road, scratch);
		if (kind == "climb") return Climb(road, scratch);
		Anchor a;
		a.begin = a.end = kind == "end" ? road.length : kind == "start" ? 0.0f
																		: float(spec.Num("along", 0));
		a.ok = true;
		return a;
	}
}
