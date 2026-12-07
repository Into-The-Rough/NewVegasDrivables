#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/PatrolRoads.h"
#include "drivables/AiUnstick.h"
#include "drivables/ArcPilot.h"
#include "drivables/LaneBlockers.h"
#include "dynamics/RoadCorridor.h"
#include "drivables/LaneRuntime.h"
#include "drivables/PatrolDetour.h"
#include "drivables/Log.h"
#include "drivables/Racing.h"
#include "drivables/RoadObstacles.h"
#include "drivables/SceneApi.h"
#include "drivables/SpawnSafety.h"
#include "drivables/Traffic.h"
#include "drivables/TrafficLeftovers.h"
#include "drivables/VehicleProfiles.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <string>
#include <vector>

namespace Drivables::PatrolRoads {
	constexpr const char* kIndex = ".\\Data\\config\\drivables\\patrols\\patrols.ini";
	constexpr const char* kFolder = ".\\Data\\config\\drivables\\patrols\\";
	constexpr UInt32 kMaxBound = 16;
	//a new column keeps this far from any ride already on the roads, along its whole length
	constexpr float kSpawnRoom = 1200.0f;
	constexpr float kReseatReach = 3000.0f, kReseatClear = 600.0f; //a ride put back along its road is put past the blockers on its half within reach, this clear of them
	constexpr UInt32 kMaxPool = 256;
	constexpr float kStationStep = 100.0f; //gcd of kRoadColumn (700) and kSampleStep (400) so precomputed stations hit every column phase
	constexpr UInt32 kSampleStride = 4;
	constexpr float kSampleStep = kStationStep * kSampleStride; //road distance between spawn candidates
	constexpr float kTripRoom = 4000.0f; //road left ahead of a spawn before its destination's arrival
	constexpr float kWallStep = 50.0f;
	constexpr float kSpawnLead = 600.0f; //road ahead of a column's leader it needs clear of statics in its lane to steer round them
	constexpr size_t kMaxFile = 1 << 20;

	//the half widths the road bake judges each class by, tools/build_patrol_roads.py kClassHalfWidth
	struct ClassWidth {
		const char* name;
		float halfWidth;
	};

	constexpr ClassWidth kClassWidths[] = {{"truck", 122.6f}, {"car", 87.4f}, {"horse", 62.5f}, {"motorcycle", 37.3f}};
	constexpr float kWidestClass = 122.6f;

	struct Road {
		std::string name;
		RouteAccess::Policy access;
		UInt32 start = 0, end = 0;
	};

	struct Binding {
		UInt32 vehID = 0, serial = 0, road = 0;
		UInt8 direction = 0;
		float along = 0, halfWidth = 0, cruise = -1;
		UInt32 obstruction = 0, reseats = 0, retarget = 0;
		bool obstructionPending = false, retargetPending = false, held = false, waiting = false, turnRound = false, away = false, piloted = false;
		//the lanes gave up on it now, it gave up again after being put back, its road ended it stuck
		bool givenUp = false, gaveUp = false, endedStuck = false;
	};

	struct Station {
		NiVector3 at;
		float heading = 0, own = 0;
	};

	struct Network {
		UInt32 world = 0;
		std::vector<Road> roads;
		std::vector<Lanes::Road> lanes;
		std::vector<Lanes::Link> links;
		std::vector<std::vector<Station>> stations[2];
		std::vector<RoadObstacles::Index> obstacles;
	};

	//road files never change while the game runs, so each world's network is built once a session
	static std::deque<Network> s_networks;
	static const Network* s_network = nullptr;
	static std::vector<Road> s_roads;
	static std::vector<Lanes::Road> s_lanes;
	static std::vector<Lanes::Link> s_links;
	static UInt32 s_world = 0;
	static UInt32 s_generation = 0;
	static UInt32 s_bindingSerial = 0;
	static bool s_loaded = false;
	static Binding s_bound[kMaxBound];

	static UInt32 FormOf(const char* value)
	{
		char copy[260] = {};
		strncpy_s(copy, value, _TRUNCATE);
		char* colon = strrchr(copy, ':');
		if (!colon) return 0;
		*colon++ = 0;
		char* end = nullptr;
		unsigned long low = strtoul(colon, &end, 16);
		return end && !*end && low && low <= 0xFFFFFF ? Racing::ResolveForm(copy, low) : 0;
	}

	static UInt32 Form(const char* section, const char* key)
	{
		char value[260] = {};
		GetPrivateProfileStringA(section, key, "", value, sizeof value, kIndex);
		return FormOf(value);
	}

	//the widest class the road's access admits
	static float TrafficHalfWidth(const RouteAccess::Policy& access)
	{
		float widest = 0;
		for (const auto& c : kClassWidths)
			if (access.Allows(RouteAccess::ClassOf(c.name))) widest = (std::max)(widest, c.halfWidth);
		return widest > 0 ? widest : kWidestClass;
	}

	static bool Read(const char* path, float halfWidth, Lanes::Road& road)
	{
		FILE* file = nullptr;
		fopen_s(&file, path, "rb");
		if (!file) return false;
		std::string text;
		char chunk[4096];
		size_t read = 0;
		while (text.size() < kMaxFile && (read = fread(chunk, 1, sizeof chunk, file)) > 0) text.append(chunk, read);
		bool failed = ferror(file) != 0;
		fclose(file);
		if (failed || text.size() >= kMaxFile || !Lanes::Parse(text.c_str(), road)) return false;
		road.trafficHalfWidth = halfWidth;
		return !Lanes::Prepare(road);
	}

	//the point on a way's lane at its own along and the way's heading there
	static bool SpotOn(const Lanes::Road& lanes, UInt8 direction, float own, float halfWidth, NiVector3& at, float& heading)
	{
		if (direction > 1 || !lanes.ready || !(own >= 0) || own > lanes.length) return false;
		float along = Lanes::Forward(lanes, direction, own);
		Lanes::Station s = Lanes::At(lanes, along);
		float across = Lanes::OwnAcross(direction, Lanes::KeepRight(lanes, along, direction, halfWidth > 0 ? halfWidth : lanes.trafficHalfWidth, Lanes::Kind::Car));
		at = NiVector3(s.centre.x + std::cos(s.heading) * across, s.centre.y - std::sin(s.heading) * across, s.centre.z);
		heading = direction ? std::remainder(s.heading + 3.14159265f, 6.28318531f) : s.heading;
		return true;
	}

	static const Network& Built(UInt32 world)
	{
		for (const Network& built : s_networks)
			if (built.world == world) return built;
		Network network;
		network.world = world;
		UInt32 count = GetPrivateProfileIntA("Patrols", "iRoads", 0, kIndex);
		for (UInt32 i = 0; i < count && i < 64; i++) {
			char section[32];
			snprintf(section, sizeof section, "Road%u", i);
			if (Form(section, "sWorld") != world) continue;
			Road road;
			Lanes::Road lanes;
			char name[128] = {}, file[260] = {}, path[400];
			GetPrivateProfileStringA(section, "sName", "", name, sizeof name, kIndex);
			GetPrivateProfileStringA(section, "sFile", "", file, sizeof file, kIndex);
			road.access = RouteAccess::Read(file);
			road.name = name;
			road.start = Form(section, "sStart");
			road.end = Form(section, "sEnd");
			snprintf(path, sizeof path, "%s%s", kFolder, file);
			if (!road.start || !road.end || !Read(path, TrafficHalfWidth(road.access), lanes)) {
				Log("patrol roads: %s refused, its markers or road file %s are unusable", name, file);
				continue;
			}
			Log("patrol roads: %s, %u nodes %.0f units, %u one wide stretches judged at half width %.1f", name,
				(UInt32)lanes.nodes.size(), lanes.length, (UInt32)lanes.narrow.size(), lanes.trafficHalfWidth);
			network.roads.push_back(std::move(road));
			network.lanes.push_back(std::move(lanes));
		}
		Log("patrol roads: %u in world %08X", (UInt32)network.roads.size(), world);
		Lanes::Links(network.lanes.data(), (UInt32)network.lanes.size(), network.links);
		for (const auto& link : network.links)
			Log("patrol roads: %s %.0f to %.0f shares its tarmac with %s%s", network.roads[link.secondary].name.c_str(), link.begin,
				link.end, network.roads[link.primary].name.c_str(), link.reversed ? ", running the other way" : "");
		const auto tStations = std::chrono::steady_clock::now();
		size_t stationCount = 0;
		for (UInt8 d = 0; d < 2; ++d) {
			network.stations[d].assign(network.lanes.size(), {});
			for (size_t r = 0; r < network.lanes.size(); ++r) {
				const Lanes::Road& lanes = network.lanes[r];
				if (!lanes.ready) continue;
				auto& list = network.stations[d][r];
				list.reserve((size_t)(lanes.length / kStationStep) + 1);
				for (float p = 0; p <= lanes.length; p += kStationStep) {
					Station st;
					if (!SpotOn(lanes, d, p, 0, st.at, st.heading)) break;
					st.own = p;
					list.push_back(st);
				}
				stationCount += list.size();
			}
		}
		const double stationsMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tStations).count();
		Log("patrol roads: %u stations in %.1f ms", (UInt32)stationCount, stationsMs);
		const auto tObstacles = std::chrono::steady_clock::now();
		network.obstacles.resize(network.lanes.size());
		for (size_t r = 0; r < network.lanes.size(); ++r)
			RoadObstacles::Build(network.lanes[r], network.obstacles[r]);
		const double obstaclesMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tObstacles).count();
		Log("lanes: bucket index for %u roads in %.1f ms", (UInt32)network.obstacles.size(), obstaclesMs);
		s_networks.push_back(std::move(network));
		return s_networks.back();
	}

	static void Load(UInt32 world)
	{
		if (s_loaded && s_world == world) return;
		++s_generation;
		s_loaded = true;
		s_world = world;
		for (Binding& b : s_bound) b = Binding();
		PatrolDetour::Reset();
		ArcPilot::Reset();
		const Network& network = Built(world);
		s_network = &network;
		s_roads = network.roads;
		s_lanes = network.lanes;
		s_links = network.links;
	}

	void Prebuild()
	{
		UInt32 count = GetPrivateProfileIntA("Patrols", "iRoads", 0, kIndex);
		for (UInt32 i = 0; i < count && i < 64; i++) {
			char section[32];
			snprintf(section, sizeof section, "Road%u", i);
			if (UInt32 world = Form(section, "sWorld")) Built(world);
		}
	}

	static UInt32 CurrentWorld()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESWorldSpace* world = pc && pc->parentCell ? pc->parentCell->worldSpace : nullptr;
		return world ? world->refID : 0;
	}

	static bool Spot(UInt32 road, UInt8 direction, float own, float halfWidth, NiVector3& at, float& heading)
	{
		return road < s_lanes.size() && SpotOn(s_lanes[road], direction, own, halfWidth, at, heading);
	}

	static bool Listed(BGSListForm* list, UInt32 refID)
	{
		for (auto node = list->list.Head(); node; node = node->next)
			if (node->data && node->data->refID == refID) return true;
		return false;
	}

	//a static the lanes know of stands across the way's lane somewhere in the own along range
	static bool Walled(UInt32 r, UInt8 d, float from, float to)
	{
		const std::vector<Lanes::Blocker>* blockers = LaneBlockers::BlockersOf(r);
		if (!blockers || blockers->empty()) return false;
		const Lanes::Road& lanes = s_lanes[r];
		const float p0 = (std::max)(0.0f, from), p1 = (std::min)(to, lanes.length);
		if (p0 > p1) return false;
		const float a = Lanes::Forward(lanes, d, p0), b = Lanes::Forward(lanes, d, p1);
		const float lo = (std::min)(a, b), hi = (std::max)(a, b);
		if (!std::any_of(blockers->begin(), blockers->end(), [&](const Lanes::Blocker& k) { return k.begin <= hi && k.end >= lo; }))
			return false;
		const float half = lanes.trafficHalfWidth;
		for (float p = p0; p <= p1; p += kWallStep) {
			float along = Lanes::Forward(lanes, d, p), lane = Lanes::OwnAcross(d, Lanes::KeepRight(lanes, along, d, half, Lanes::Kind::Car));
			for (const Lanes::Blocker& k : *blockers)
				if (k.begin <= along && k.end >= along && k.low < lane + half && k.high > lane - half) return true;
		}
		return false;
	}

	UInt32 Points(const NiVector3& origin, float minReach, float maxReach, NiVector3* out, UInt32 max, bool* known)
	{
		UInt32 world = CurrentWorld();
		*known = false;
		if (!world || !out) return 0;
		Load(world);
		*known = !s_lanes.empty();
		UInt32 count = 0;
		for (UInt32 r = 0; r < s_lanes.size(); r++) {
			const Lanes::Road& lanes = s_lanes[r];
			if (!lanes.ready) continue;
			float last = -kSampleStep;
			for (size_t i = 0; i < lanes.nodes.size() && i < lanes.along.size() && count < max; i++) {
				if (lanes.along[i] - last < kSampleStep) continue;
				float dx = lanes.nodes[i].point.x - origin.x, dy = lanes.nodes[i].point.y - origin.y;
				float reach = sqrtf(dx * dx + dy * dy);
				if (reach < minReach || reach > maxReach) continue;
				NiVector3 at;
				float heading = 0;
				if (!Spot(r, 0, lanes.along[i], 0, at, heading)) continue;
				last = lanes.along[i];
				out[count++] = at;
			}
		}
		return count;
	}

	UInt32 Candidates(UInt32 listID, float minReach, float maxReach, float column, Placement* out, UInt32 max,
		UInt32 leaderClasses, UInt32 escortClasses, const char** why, EncounterRefusals::Kind* kind)
	{
		if (why) *why = "No patrol road within reach.";
		if (kind) *kind = EncounterRefusals::kPlace;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESForm* form = listID ? LookupForm(listID) : nullptr;
		UInt32 world = CurrentWorld();
		//a population with no list rides to either end of any road, a list that is not one rides nowhere
		if (!pc || !world || (listID && (!form || form->typeID != kFormType_BGSListForm)) || !out || !max) return 0;
		Load(world);
		static Placement pool[kMaxPool];
		UInt32 count = 0, inReach = 0, unsafe = 0, arriving = 0, seen = 0, crowded = 0, narrow = 0, held = 0, walled = 0;
		//a new column is placed clear of every ride already on the roads, either way along them
		NiVector3 riding[kMaxBound];
		UInt32 riders = 0;
		//and which way each rides, with its route class, for the roads whose classes wait for the other way to clear
		struct Running {
			UInt32 road = 0, routeClass = 0;
			UInt8 direction = 0;
		} running[kMaxBound];
		UInt32 runningCount = 0;
		for (const Binding& b : s_bound) {
			TESForm* ride = b.vehID ? LookupForm(b.vehID) : nullptr;
			if (!ride || !ride->GetIsReference()) continue;
			riding[riders++] = ((TESObjectREFR*)ride)->position;
			const Config* config = ProfileForVehicle(static_cast<TESObjectREFR*>(ride));
			running[runningCount++] = {b.road, config && config->routeClass ? config->routeClass : RouteAccess::kUnclassified, b.direction};
		}
		const char* unsafeWhy = "unsafe";
		const float minReject2 = minReach > 1.0f ? (minReach - 1.0f) * (minReach - 1.0f) : 0.0f;
		const float maxReject2 = (maxReach + 1.0f) * (maxReach + 1.0f);
		const float scaled = column / kStationStep;
		const bool onGrid = column >= 0 && scaled == std::floor(scaled) && scaled <= (float)UINT32_MAX;
		for (UInt32 r = 0; r < s_lanes.size(); r++) {
			const Lanes::Road& lanes = s_lanes[r];
			if (!lanes.ready || !RouteAccess::Compatible(s_roads[r].access, leaderClasses, escortClasses)) continue;
			for (UInt8 d = 0; d < 2; d++) {
				UInt32 end = d ? s_roads[r].start : s_roads[r].end;
				if (form && !Listed((BGSListForm*)form, end)) continue;
				if (!RouteAccess::CompatibleWay(s_roads[r].access, leaderClasses, escortClasses, d)) continue;
				//a column of a class that waits for the road to clear of its kind the other way
				bool opposing = false;
				if ((leaderClasses | escortClasses) & s_roads[r].access.opposingClear)
					for (UInt32 i = 0; i < runningCount && !opposing; ++i)
						opposing = running[i].road == r && running[i].direction != d && (running[i].routeClass & s_roads[r].access.opposingClear);
				if (opposing) {
					held++;
					continue;
				}
				RideDestinations::Destination arrival = SpawnSafety::DestinationAt(end);
				float arriveAt = arrival.radius + kTripRoom;
				auto consider = [&](float p, const NiVector3& at, float heading) {
					float dx = at.x - pc->position.x, dy = at.y - pc->position.y;
					float r2 = dx * dx + dy * dy;
					if (r2 < minReject2 || r2 > maxReject2) return;
					float reach = sqrtf(r2);
					if (reach < minReach || reach > maxReach || Traffic::NearGridEdge(at)) return;
					inReach++;
					//the column's forward along range, from its last rider to its leader
					float a = Lanes::Forward(lanes, d, p - column), b = Lanes::Forward(lanes, d, p);
					float lo = (std::min)(a, b), hi = (std::max)(a, b);
					if (std::any_of(lanes.narrow.begin(), lanes.narrow.end(), [&](const Lanes::Span& s) { return s.begin < hi && s.end > lo; })) {
						narrow++;
						return;
					}
					if (LaneRuntime::HeldAgainst(r, lo, hi, d)) {
						held++;
						return;
					}
					float ax = at.x - arrival.x, ay = at.y - arrival.y;
					if (ax * ax + ay * ay < arriveAt * arriveAt) {
						arriving++;
						return;
					}
					if (SpawnSafety::PointInView(at)) {
						seen++;
						return;
					}
					if (!SpawnSafety::Clear(at, &unsafeWhy)) {
						unsafe++;
						return;
					}
					if (Walled(r, d, p - column - lanes.trafficHalfWidth * 2, p + kSpawnLead)) {
						walled++;
						return;
					}
					bool beside = LaneRuntime::Occupied(r, lo - kSpawnRoom, hi + kSpawnRoom);
					for (float back = 0; back <= column && !beside; back += (std::max)(column * .5f, 1.0f)) {
						NiVector3 span;
						float spanHeading = 0;
						if (!Spot(r, d, p - back, 0, span, spanHeading)) continue;
						for (UInt32 i = 0; i < riders && !beside; ++i) {
							float rx = riding[i].x - span.x, ry = riding[i].y - span.y;
							beside = rx * rx + ry * ry < kSpawnRoom * kSpawnRoom;
						}
					}
					if (beside) {
						crowded++;
						return;
					}
					Placement c;
					c.at = at;
					c.heading = heading;
					c.road = r;
					c.generation = s_generation;
					c.direction = d;
					c.progress = p;
					c.destinationID = end;
					pool[count++] = c;
				};
				if (onGrid && s_network && r < s_network->stations[d].size()) {
					const auto& stations = s_network->stations[d][r];
					for (size_t i = (size_t)scaled; i < stations.size() && count < kMaxPool; i += kSampleStride) {
						const Station& st = stations[i];
						if (st.own + kTripRoom >= lanes.length) break;
						consider(st.own, st.at, st.heading);
					}
				} else {
					for (float p = column; p + kTripRoom < lanes.length && count < kMaxPool; p += kSampleStep) {
						NiVector3 at;
						float heading = 0;
						if (!Spot(r, d, p, 0, at, heading)) break;
						consider(p, at, heading);
					}
				}
			}
		}
		if (!count && inReach && kind) *kind = EncounterRefusals::kTransient;
		if (!count && inReach && why) {
			static char text[320];
			snprintf(text, sizeof(text), "No patrol road point within reach is free: of %u in reach, %u single file, %u held the other way, "
										 "%u with a static in the lane, %u %s, %u too near their destination, %u in view, %u beside other riders.",
				inReach, narrow, held, walled, unsafe, unsafeWhy, arriving, seen, crowded);
			*why = text;
		}
		UInt32 written = 0;
		while (count && written < max) {
			UInt32 pick = (UInt32)rand() % count;
			out[written++] = pool[pick];
			pool[pick] = pool[--count];
		}
		return written;
	}

	RouteAccess::Policy Access(const Placement& placement)
	{
		if (placement.generation == s_generation && placement.direction < 2 && placement.road < s_roads.size())
			return s_roads[placement.road].access;
		RouteAccess::Policy invalid;
		invalid.valid = false;
		return invalid;
	}

	//whether a ride of this class may turn round on the road and ride the other way: not one the road admits one way only, nor one
	//that waits for the other way to clear, those give up and are moved on unseen instead
	bool MayTurn(UInt32 road, UInt8 direction, UInt32 routeClass)
	{
		if (road >= s_roads.size() || direction > 1) return true;
		const RouteAccess::Policy& access = s_roads[road].access;
		return access.AllowsWay(routeClass, UInt8(1 - direction)) && !(access.opposingClear & routeClass);
	}

	bool Behind(const Placement& lead, float back, Placement* out)
	{
		if (!out || !Access(lead).valid) return false;
		*out = lead;
		out->progress = lead.progress - back;
		return Spot(lead.road, lead.direction, out->progress, 0, out->at, out->heading);
	}

	UInt32 Count()
	{
		UInt32 world = CurrentWorld();
		if (!world) return 0;
		Load(world);
		return (UInt32)s_lanes.size();
	}

	bool Nearest(UInt32 road, const NiVector3& at, float* along, float* reach)
	{
		if (road >= Count() || !s_lanes[road].ready) return false;
		const Lanes::Road& lanes = s_lanes[road];
		float best = -1;
		for (size_t i = 0; i < lanes.nodes.size() && i < lanes.along.size(); ++i) {
			float d = std::hypot(lanes.nodes[i].point.x - at.x, lanes.nodes[i].point.y - at.y);
			if (best >= 0 && d >= best) continue;
			best = d;
			*along = lanes.along[i];
		}
		*reach = best;
		return best >= 0;
	}

	bool PlaceAt(UInt32 road, UInt8 direction, float along, Placement* out)
	{
		if (!out || road >= Count() || direction > 1 || !s_lanes[road].ready) return false;
		Placement p;
		p.road = road;
		p.generation = s_generation;
		p.direction = direction;
		p.progress = Lanes::Own(s_lanes[road], direction, along);
		p.destinationID = End(road, direction);
		if (!Spot(road, direction, p.progress, 0, p.at, p.heading)) return false;
		*out = p;
		return true;
	}

	static Binding* Find(UInt32 vehID)
	{
		for (Binding& b : s_bound)
			if (vehID && b.vehID == vehID) return &b;
		return nullptr;
	}

	bool Bind(UInt32 vehID, const Placement& placement)
	{
		TESForm* form = vehID ? LookupForm(vehID) : nullptr;
		if (!form || !form->GetIsReference()) return false;
		const Config* config = ProfileForVehicle(static_cast<TESObjectREFR*>(form));
		UInt32 routeClass = config && config->routeClass ? config->routeClass : RouteAccess::kUnclassified;
		if (!Access(placement).AllowsWay(routeClass, placement.direction) || !s_lanes[placement.road].ready) return false;
		Binding* slot = Find(vehID);
		for (Binding& b : s_bound)
			if (!slot && !b.vehID) slot = &b;
		if (!slot) return false;
		*slot = Binding();
		slot->vehID = vehID;
		slot->serial = ++s_bindingSerial;
		slot->road = placement.road;
		slot->direction = placement.direction;
		slot->along = Lanes::Forward(s_lanes[placement.road], placement.direction, placement.progress);
		LaneRuntime::Forget(vehID);
		PatrolDetour::Forget(vehID, "bound afresh");
		Log("patrol roads: %08X rides %s way %u from %.0f", vehID, s_roads[placement.road].name.c_str(), placement.direction, placement.progress);
		return true;
	}

	void Unbind(UInt32 vehID)
	{
		if (Binding* b = Find(vehID)) {
			*b = Binding();
			LaneRuntime::Forget(vehID);
			PatrolDetour::Forget(vehID, "unbound");
			ArcPilot::Forget(vehID);
		}
	}

	UInt32 Generation() { return s_generation; }

	UInt32 Serial(UInt32 vehicle)
	{
		const Binding* b = Find(vehicle);
		return b ? b->serial : 0;
	}

	bool Waiting(UInt32 vehicle)
	{
		const Binding* b = Find(vehicle);
		return b && b->waiting;
	}

	bool Piloted(UInt32 vehID)
	{
		const Binding* b = Find(vehID);
		return b && b->piloted;
	}

	bool GaveUp(UInt32 vehID)
	{
		const Binding* b = Find(vehID);
		return b && b->gaveUp;
	}

	bool Column(UInt32 vehID, UInt32 leaderID)
	{
		const Binding* follower = Find(vehID);
		const Binding* leader = Find(leaderID);
		return follower && leader && leader->road == follower->road && (leader->direction == follower->direction || follower->turnRound);
	}

	UInt32 End(UInt32 road, UInt8 direction) { return road < s_roads.size() ? (direction ? s_roads[road].start : s_roads[road].end) : 0; }

	void TurnRound(UInt32 vehID)
	{
		if (Binding* b = Find(vehID)) b->turnRound = true;
	}

	bool Gap(UInt32 vehID, UInt32 leaderID, float* gap)
	{
		const Binding* follower = Find(vehID);
		const Binding* leader = Find(leaderID);
		if (!gap || !follower || !leader || leader->road != follower->road || leader->direction != follower->direction
			|| follower->road >= s_lanes.size()) return false;
		const Lanes::Road& lanes = s_lanes[follower->road];
		*gap = Lanes::Own(lanes, leader->direction, leader->along) - Lanes::Own(lanes, follower->direction, follower->along);
		return std::isfinite(*gap);
	}

	bool Controls(TESObjectREFR* veh, const Config& config, float heading, float speed, float cruise, float dt, bool held,
		DriveActions& out, UInt32 leader, bool actionActive, RoadControlFilter filter)
	{
		Binding* b = veh ? Find(veh->refID) : nullptr;
		if (!b || b->road >= s_lanes.size()) return false;
		const UInt32 vehicleID = b->vehID, serial = b->serial, generation = s_generation;
		b->cruise = std::isfinite(cruise) ? (std::max)(0.0f, (std::min)(cruise, 50.0f)) : -1;
		b->held = held;
		const LaneRuntime::Lane lane{b->road, serial, b->direction};
		const RoadBinding on{&s_lanes[b->road], s_roads[b->road].name.c_str(), b->direction, serial, Serial};
		const float pace = b->cruise >= 0 ? b->cruise : 4.0f;
		auto gone = [&] {
			b = Find(vehicleID);
			if (generation == s_generation && b && b->serial == serial) return false;
			out = {};
			out.brake = 1;
			out.analogueSteer = true;
			return true;
		};
		RideDetour::Leg leg = RideDetour::Leg::Riding;
		float own = -1;
		const bool away = PatrolDetour::Ride(veh, config, on, heading, speed, pace, dt, held, out, leg, own);
		if (gone()) return true;
		if (away) {
			//off its lane the lanes leave it be and its place on its road moves on in step with its way, back on it its lane state starts afresh there
			const bool riding = leg == RideDetour::Leg::Riding;
			if (riding != b->away) LaneRuntime::Forget(vehicleID);
			b->away = riding;
			if (own >= 0) b->along = Lanes::Forward(s_lanes[b->road], b->direction, own);
			b->waiting = true;
			b->obstruction = 0;
			b->obstructionPending = true;
			return true;
		}
		if (b->away) {
			b->away = false;
			LaneRuntime::Forget(vehicleID);
		}
		if (ArcPilot::Enabled()) {
			ArcPilot::Report report;
			const bool mayAsk = PatrolDetour::MayAsk(vehicleID, serial, Lanes::Own(s_lanes[b->road], b->direction, b->along));
			const bool piloted = ArcPilot::Controls(veh, config, on, b->along, heading, speed, pace, dt, held, mayAsk, out, report);
			if (gone()) return true;
			if (piloted) {
				if (!b->piloted) {
					LaneRuntime::Forget(vehicleID);
					PatrolDetour::Forget(vehicleID, "piloted");
				}
				b->piloted = true;
				b->along = report.along;
				b->waiting = held || !report.stuck;
				b->obstruction = actionActive ? 0 : held ? leader
														 : report.blocker;
				b->obstructionPending = true;
				//a static on its lane ahead, or one it pulled up short of, is asked a way round from where the pilot says it starts back onto its lane past it
				if (report.ask && LookupForm(vehicleID) == veh) {
					if (report.askOn && report.askOn != vehicleID) TrafficLeftovers::NoteBlocking(report.askOn);
					LaneRuntime::Outcome asked;
					asked.ask = true;
					asked.along = report.along;
					asked.askOn = report.askOn;
					asked.askGap = report.askGap;
					asked.askTo = report.askTo;
					PatrolDetour::Ask(veh, config, on, asked, report.askHeading, pace, ArcPilot::kLane, true, &report.askFrom);
					if (gone()) return true;
				}
				if (!held && report.stuck && report.blocker && report.blocker != vehicleID)
					TrafficLeftovers::NoteBlocking(report.blocker);
				if (report.clear) PatrolDetour::Drop(vehicleID, "its lane ahead runs clear");
				//its pilot keeps it rolling while its way is sought, the unstick leaves it be
				if (PatrolDetour::Seeking(vehicleID)) b->waiting = true;
				return true;
			}
		}
		if (b->piloted) {
			b->piloted = false;
			ArcPilot::Forget(vehicleID);
			LaneRuntime::Forget(vehicleID);
		}
		LaneRuntime::Outcome outcome;
		LaneRuntime::Controls(veh, config, lane, heading, speed, dt, held, out, filter, outcome);
		if (gone()) return true;
		if (outcome.ask && LookupForm(vehicleID) == veh) {
			PatrolDetour::Ask(veh, config, on, outcome, heading, pace);
			if (gone()) return true;
		}
		//its way round is sought from where it stands, it waits there for it
		const bool seeking = PatrolDetour::Seeking(vehicleID);
		if (seeking) {
			out.throttle = out.steer = out.reverse = out.pace = 0;
			out.brake = 1;
		}
		bool givenUp = outcome.recovery == Lanes::Recovery::GiveUp;
		if (givenUp && !b->givenUp) {
			Log("patrol roads: %08X given up at %.0f/%.0f on %s, %s", vehicleID, veh->position.x, veh->position.y, s_roads[b->road].name.c_str(),
				AiUnstick::GiveUpAnswer(veh, config, b->reseats != 0));
		}
		b->givenUp = givenUp;
		if (givenUp && b->reseats) b->gaveUp = true;
		if (outcome.turned) {
			b->direction = UInt8(1 - b->direction);
			b->retarget = b->direction ? s_roads[b->road].start : s_roads[b->road].end;
			b->retargetPending = true;
			b->turnRound = false;
			PatrolDetour::Forget(vehicleID, "turned back");
			Log("patrol roads: %08X turned back on %s, way %u toward %08X", vehicleID, s_roads[b->road].name.c_str(), b->direction, b->retarget);
		}
		b->waiting = held || seeking || outcome.waiting || (outcome.located && !givenUp);
		b->obstruction = actionActive ? 0 : held ? leader
												 : outcome.blocker;
		b->obstructionPending = true;
		return true;
	}

	bool TakeObstruction(UInt32 vehID, UInt32& blocker)
	{
		Binding* b = Find(vehID);
		blocker = 0;
		if (!b || !b->obstructionPending) return false;
		blocker = b->obstruction;
		b->obstructionPending = false;
		return true;
	}

	bool TakeTurn(UInt32 vehID, UInt32& destinationID)
	{
		Binding* b = Find(vehID);
		destinationID = 0;
		if (!b || !b->retargetPending) return false;
		destinationID = b->retarget;
		b->retargetPending = false;
		return true;
	}

	bool Ahead(UInt32 vehID, float distance, NiVector3* at, float* heading, float* progress)
	{
		Binding* b = Find(vehID);
		if (!b || b->road >= s_lanes.size() || !at || !heading || !progress) return false;
		const Lanes::Road& lanes = s_lanes[b->road];
		*progress = (std::min)(Lanes::Own(lanes, b->direction, b->along) + distance, lanes.length);
		//past every blocker on its half within reach, so a ride put back is not put back beside what held it
		if (const auto* blockers = LaneBlockers::BlockersOf(b->road))
			*progress = Lanes::PastBlockers(lanes, b->direction, *blockers, *progress, kReseatReach, kReseatClear);
		return Spot(b->road, b->direction, *progress, b->halfWidth, *at, *heading);
	}

	bool Blocked(UInt32 vehID)
	{
		Binding* b = Find(vehID);
		bool blocked = b && b->givenUp && !b->gaveUp;
		//a blocked road ends the ride stuck, the mark outlives the plan until a repair reseats it
		if (blocked) b->endedStuck = true;
		return blocked;
	}

	bool EndedStuck(UInt32 vehID)
	{
		const Binding* b = Find(vehID);
		return b && (b->gaveUp || b->endedStuck);
	}

	void Reseat(UInt32 vehID, float progress)
	{
		Binding* b = Find(vehID);
		if (!b) return;
		if (progress >= 0 && b->road < s_lanes.size()) b->along = Lanes::Forward(s_lanes[b->road], b->direction, progress);
		++b->reseats;
		b->givenUp = false;
		b->obstructionPending = false;
		b->endedStuck = false;
		b->away = false;
		LaneRuntime::Forget(vehID);
		PatrolDetour::Forget(vehID, "put back");
		ArcPilot::Forget(vehID);
	}

	void Reset()
	{
		++s_generation;
		s_loaded = false;
		s_world = 0;
		s_network = nullptr;
		s_roads.clear();
		s_lanes.clear();
		s_links.clear();
		for (Binding& b : s_bound) b = Binding();
		PatrolDetour::Reset();
		ArcPilot::Reset();
	}

	const std::vector<Lanes::Road>& Roads()
	{
		static const std::vector<Lanes::Road> none;
		return s_loaded && s_world && s_world == CurrentWorld() ? s_lanes : none;
	}

	const std::vector<Lanes::Link>& Links()
	{
		static const std::vector<Lanes::Link> none;
		return s_loaded && s_world && s_world == CurrentWorld() ? s_links : none;
	}

	const std::vector<RoadObstacles::Index>* ObstacleIndices()
	{
		return s_loaded && s_network && s_world && s_world == CurrentWorld() ? &s_network->obstacles : nullptr;
	}

	const char* RoadName(UInt32 road) { return road < s_roads.size() ? s_roads[road].name.c_str() : "?"; }

	UInt32 Bindings(Bound* out, UInt32 max)
	{
		UInt32 count = 0;
		for (const Binding& b : s_bound)
			if (out && b.vehID && b.road < s_lanes.size() && count < max) out[count++] = {b.vehID, b.serial, b.road, b.direction, b.along, b.cruise, b.held, b.turnRound, b.piloted || (b.away && PatrolDetour::Away(b.vehID))};
		return count;
	}

	void Placed(UInt32 vehID, UInt32 serial, float along, float halfWidth)
	{
		Binding* b = Find(vehID);
		if (!b || b->serial != serial) return;
		b->along = along;
		b->halfWidth = halfWidth;
	}
}
