#include "Blockers.h"
#include "Simulation.h"
#include <cstdio>
#include <cstring>
#include <string>

//lanesim --scenario s.json --roads-dir D --statics-dir S [--road name ...] [--hz 60] [--halfwidth w] [--seed n] [--set name] [--trace t.json]
//        [--metrics m.json] [--debug id]
//lanesim --info r.txt [--halfwidth w] [--statics r.json]
//lanesim --blockers r.txt --statics r.json [--halfwidth w]
int main(int argc, char** argv)
{
	Sim::Setup setup;
	std::string scenarioPath, infoPath, staticsPath;
	bool listBlockers = false;
	for (int i = 1; i + 1 < argc; i += 2) {
		std::string key = argv[i], value = argv[i + 1];
		if (key == "--scenario") scenarioPath = value;
		else if (key == "--roads-dir") setup.roadsDir = value;
		else if (key == "--statics-dir") setup.staticsDir = value;
		else if (key == "--road") setup.roads.push_back(value);
		else if (key == "--statics") staticsPath = value;
		else if (key == "--hz") setup.hz = float(std::atof(value.c_str()));
		else if (key == "--halfwidth") setup.trafficHalfWidth = float(std::atof(value.c_str()));
		else if (key == "--seed") setup.seed = uint32_t(std::atoi(value.c_str()));
		else if (key == "--debug") setup.debug = uint32_t(std::atoi(value.c_str()));
		else if (key == "--set") setup.set = value;
		else if (key == "--trace") setup.tracePath = value;
		else if (key == "--metrics") setup.metricsPath = value;
		else if (key == "--info") infoPath = value;
		else if (key == "--blockers") {
			infoPath = value;
			listBlockers = true;
		} else {
			std::fprintf(stderr, "unknown option %s\n", key.c_str());
			return 2;
		}
	}
	if (!infoPath.empty()) {
		Sim::World world;
		world.roads.resize(1);
		float w = setup.trafficHalfWidth > 0 ? setup.trafficHalfWidth : Sim::kDefaultTrafficHalfWidth;
		if (const char* why = Sim::LoadRoad(infoPath, w, world.roads[0])) {
			std::fprintf(stderr, "%s: %s\n", infoPath.c_str(), why);
			return 1;
		}
		std::string stem = infoPath.substr(infoPath.find_last_of('/') + 1);
		world.names.push_back(stem.substr(0, stem.rfind('.')));
		world.blockers.resize(1);
		if (!staticsPath.empty() && Sim::LoadStatics(staticsPath, world, Sim::StaticsModel::Slice) >= 0) {
			std::vector<Lanes::Footprint> prints;
			for (const Sim::Static& s : world.statics) prints.push_back(s.print);
			Lanes::Project(world.roads[0], prints.data(), uint32_t(prints.size()), world.blockers[0]);
		}
		if (listBlockers) Sim::PrintBlockers(world);
		else Sim::PrintInfo(world.roads[0], world.names[0].c_str(), world.blockers[0]);
		return 0;
	}
	std::string text;
	if (!Sim::ReadFile(scenarioPath, text)) {
		std::fprintf(stderr, "cannot read %s\n", scenarioPath.c_str());
		return 1;
	}
	Sim::Simulation sim;
	sim.setup = setup;
	std::string error;
	if (!Sim::LoadScenario(text, sim.sc, error)) {
		std::fprintf(stderr, "%s: %s\n", scenarioPath.c_str(), error.c_str());
		return 1;
	}
	if (!sim.Init()) {
		std::fprintf(stderr, "%s: %s\n", scenarioPath.c_str(), sim.error.c_str());
		return 1;
	}
	sim.Run();
	if (!sim.Write()) {
		std::fprintf(stderr, "cannot write outputs\n");
		return 1;
	}
	return 0;
}
