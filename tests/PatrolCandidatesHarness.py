"""Compare old and precomputed PatrolRoads::Candidates on all shipped patrol roads, and check spawn-cost wiring."""
import configparser
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

HARNESS_CPP = r'''
#include "dynamics/RoadCorridor.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <vector>

constexpr float kStationStep = 100.0f;
constexpr uint32_t kSampleStride = 4;
constexpr float kSampleStep = kStationStep * kSampleStride;
constexpr float kTripRoom = 4000.0f;
constexpr float kWallStep = 50.0f;
constexpr float kSpawnLead = 600.0f;
constexpr float kSpawnRoom = 1200.0f;
constexpr uint32_t kMaxPool = 256;

struct Vec3 {
	float x = 0, y = 0, z = 0;
};

struct Placement {
	Vec3 at;
	float heading = 0;
	uint32_t road = 0;
	uint8_t direction = 0;
	float progress = 0;
};

struct Station {
	Vec3 at;
	float heading = 0, own = 0;
};

static std::vector<Lanes::Road> s_lanes;
static std::vector<std::vector<Lanes::Blocker>> s_blockers;
static std::vector<std::vector<Station>> s_stations[2];
static uint32_t s_walledKeepRights = 0;

static bool SpotOn(const Lanes::Road& lanes, uint8_t d, float own, Vec3& at, float& heading)
{
	if (d > 1 || !lanes.ready || !(own >= 0) || own > lanes.length) return false;
	float along = Lanes::Forward(lanes, d, own);
	Lanes::Station s = Lanes::At(lanes, along);
	float across = Lanes::OwnAcross(d, Lanes::KeepRight(lanes, along, d, lanes.trafficHalfWidth, Lanes::Kind::Car));
	at = {s.centre.x + std::cos(s.heading) * across, s.centre.y - std::sin(s.heading) * across, s.centre.z};
	heading = d ? std::remainder(s.heading + 3.14159265f, 6.28318531f) : s.heading;
	return true;
}

static bool WalledOld(uint32_t r, uint8_t d, float from, float to)
{
	const auto& blockers = s_blockers[r];
	const Lanes::Road& lanes = s_lanes[r];
	const float half = lanes.trafficHalfWidth;
	for (float p = (std::max)(0.0f, from); p <= (std::min)(to, lanes.length); p += kWallStep) {
		float along = Lanes::Forward(lanes, d, p);
		float lane = Lanes::OwnAcross(d, Lanes::KeepRight(lanes, along, d, half, Lanes::Kind::Car));
		for (const Lanes::Blocker& k : blockers)
			if (k.begin <= along && k.end >= along && k.low < lane + half && k.high > lane - half) return true;
	}
	return false;
}

static bool WalledNew(uint32_t r, uint8_t d, float from, float to)
{
	const auto& blockers = s_blockers[r];
	if (blockers.empty()) return false;
	const Lanes::Road& lanes = s_lanes[r];
	const float p0 = (std::max)(0.0f, from), p1 = (std::min)(to, lanes.length);
	if (p0 > p1) return false;
	const float a = Lanes::Forward(lanes, d, p0), b = Lanes::Forward(lanes, d, p1);
	const float lo = (std::min)(a, b), hi = (std::max)(a, b);
	if (!std::any_of(blockers.begin(), blockers.end(), [&](const Lanes::Blocker& k) { return k.begin <= hi && k.end >= lo; }))
		return false;
	const float half = lanes.trafficHalfWidth;
	for (float p = p0; p <= p1; p += kWallStep) {
		float along = Lanes::Forward(lanes, d, p);
		float lane = Lanes::OwnAcross(d, Lanes::KeepRight(lanes, along, d, half, Lanes::Kind::Car));
		++s_walledKeepRights;
		for (const Lanes::Blocker& k : blockers)
			if (k.begin <= along && k.end >= along && k.low < lane + half && k.high > lane - half) return true;
	}
	return false;
}

static bool FakeInView(const Vec3& player, float fx, float fy, const Vec3& at)
{
	float dx = at.x - player.x, dy = at.y - player.y, len = std::sqrt(dx * dx + dy * dy);
	return !(len > 1e-3f) || (fx * dx + fy * dy) / len > 0.34202014f;
}

static bool FakeClear(const Vec3& at)
{
	uint32_t ix = (uint32_t)(int)std::floor(at.x / 500.0f), iy = (uint32_t)(int)std::floor(at.y / 500.0f);
	return ((ix * 73856093u) ^ (iy * 19349663u)) % 7u != 0;
}

static std::vector<Placement> CandidatesOld(const Vec3& player, float fx, float fy, float minReach, float maxReach, float column,
	const Vec3& arrival, float arriveAt, const std::vector<Vec3>& riding, uint32_t seed)
{
	std::vector<Placement> pool;
	for (uint32_t r = 0; r < s_lanes.size(); ++r) {
		const Lanes::Road& lanes = s_lanes[r];
		if (!lanes.ready) continue;
		for (uint8_t d = 0; d < 2; ++d) {
			for (float p = column; p + kTripRoom < lanes.length && pool.size() < kMaxPool; p += kSampleStep) {
				Placement c;
				if (!SpotOn(lanes, d, p, c.at, c.heading)) break;
				float dx = c.at.x - player.x, dy = c.at.y - player.y;
				float reach = sqrtf(dx * dx + dy * dy);
				float ax = c.at.x - arrival.x, ay = c.at.y - arrival.y;
				if (reach < minReach || reach > maxReach) continue;
				float a = Lanes::Forward(lanes, d, p - column), b = Lanes::Forward(lanes, d, p);
				float lo = (std::min)(a, b), hi = (std::max)(a, b);
				if (std::any_of(lanes.narrow.begin(), lanes.narrow.end(), [&](const Lanes::Span& s) { return s.begin < hi && s.end > lo; })) continue;
				if (WalledOld(r, d, p - column - lanes.trafficHalfWidth * 2, p + kSpawnLead)) continue;
				if (!FakeClear(c.at)) continue;
				if (ax * ax + ay * ay < arriveAt * arriveAt) continue;
				if (FakeInView(player, fx, fy, c.at)) continue;
				bool beside = false;
				for (float back = 0; back <= column && !beside; back += (std::max)(column * .5f, 1.0f)) {
					Vec3 span;
					float sh = 0;
					if (!SpotOn(lanes, d, p - back, span, sh)) continue;
					for (const Vec3& rr : riding) {
						float rx = rr.x - span.x, ry = rr.y - span.y;
						beside = beside || (rx * rx + ry * ry < kSpawnRoom * kSpawnRoom);
					}
				}
				if (beside) continue;
				c.road = r;
				c.direction = d;
				c.progress = p;
				pool.push_back(c);
			}
		}
	}
	std::srand(seed);
	std::vector<Placement> out;
	while (!pool.empty() && out.size() < 8) {
		size_t pick = (size_t)std::rand() % pool.size();
		out.push_back(pool[pick]);
		pool[pick] = pool.back();
		pool.pop_back();
	}
	return out;
}

static std::vector<Placement> CandidatesNew(const Vec3& player, float fx, float fy, float minReach, float maxReach, float column,
	const Vec3& arrival, float arriveAt, const std::vector<Vec3>& riding, uint32_t seed)
{
	std::vector<Placement> pool;
	const float minReject2 = minReach > 1.0f ? (minReach - 1.0f) * (minReach - 1.0f) : 0.0f;
	const float maxReject2 = (maxReach + 1.0f) * (maxReach + 1.0f);
	const float scaled = column / kStationStep;
	const bool onGrid = column >= 0 && scaled == std::floor(scaled) && scaled <= (float)UINT32_MAX;
	for (uint32_t r = 0; r < s_lanes.size(); ++r) {
		const Lanes::Road& lanes = s_lanes[r];
		if (!lanes.ready) continue;
		for (uint8_t d = 0; d < 2; ++d) {
			auto consider = [&](float p, const Vec3& at, float heading) {
				float dx = at.x - player.x, dy = at.y - player.y;
				float r2 = dx * dx + dy * dy;
				if (r2 < minReject2 || r2 > maxReject2) return;
				float reach = sqrtf(r2);
				if (reach < minReach || reach > maxReach) return;
				float a = Lanes::Forward(lanes, d, p - column), b = Lanes::Forward(lanes, d, p);
				float lo = (std::min)(a, b), hi = (std::max)(a, b);
				if (std::any_of(lanes.narrow.begin(), lanes.narrow.end(), [&](const Lanes::Span& s) { return s.begin < hi && s.end > lo; })) return;
				float ax = at.x - arrival.x, ay = at.y - arrival.y;
				if (ax * ax + ay * ay < arriveAt * arriveAt) return;
				if (FakeInView(player, fx, fy, at)) return;
				if (!FakeClear(at)) return;
				if (WalledNew(r, d, p - column - lanes.trafficHalfWidth * 2, p + kSpawnLead)) return;
				bool beside = false;
				for (float back = 0; back <= column && !beside; back += (std::max)(column * .5f, 1.0f)) {
					Vec3 span;
					float sh = 0;
					if (!SpotOn(lanes, d, p - back, span, sh)) continue;
					for (const Vec3& rr : riding) {
						float rx = rr.x - span.x, ry = rr.y - span.y;
						beside = beside || (rx * rx + ry * ry < kSpawnRoom * kSpawnRoom);
					}
				}
				if (beside) return;
				pool.push_back({at, heading, r, d, p});
			};
			if (onGrid && r < s_stations[d].size()) {
				const auto& stations = s_stations[d][r];
				for (size_t i = (size_t)scaled; i < stations.size() && pool.size() < kMaxPool; i += kSampleStride) {
					const Station& st = stations[i];
					if (st.own + kTripRoom >= lanes.length) break;
					consider(st.own, st.at, st.heading);
				}
			} else {
				for (float p = column; p + kTripRoom < lanes.length && pool.size() < kMaxPool; p += kSampleStep) {
					Vec3 at;
					float heading = 0;
					if (!SpotOn(lanes, d, p, at, heading)) break;
					consider(p, at, heading);
				}
			}
		}
	}
	std::srand(seed);
	std::vector<Placement> out;
	while (!pool.empty() && out.size() < 8) {
		size_t pick = (size_t)std::rand() % pool.size();
		out.push_back(pool[pick]);
		pool[pick] = pool.back();
		pool.pop_back();
	}
	return out;
}

static bool Same(const Placement& a, const Placement& b)
{
	return a.at.x == b.at.x && a.at.y == b.at.y && a.at.z == b.at.z
		&& a.heading == b.heading && a.road == b.road && a.direction == b.direction && a.progress == b.progress;
}

int main(int argc, char** argv)
{
	assert(argc > 1);
	for (int i = 1; i < argc; ++i) {
		std::ifstream f(argv[i], std::ios::binary);
		assert(f.good());
		std::stringstream ss;
		ss << f.rdbuf();
		Lanes::Road r;
		assert(Lanes::Parse(ss.str().c_str(), r));
		r.trafficHalfWidth = (i % 3 == 0) ? 122.6f : (i % 3 == 1) ? 87.4f : 62.5f;
		assert(!Lanes::Prepare(r));
		s_lanes.push_back(std::move(r));
	}
	for (uint8_t d = 0; d < 2; ++d) {
		s_stations[d].assign(s_lanes.size(), {});
		for (size_t r = 0; r < s_lanes.size(); ++r)
			for (float p = 0; p <= s_lanes[r].length; p += kStationStep) {
				Station st;
				if (!SpotOn(s_lanes[r], d, p, st.at, st.heading)) break;
				st.own = p;
				s_stations[d][r].push_back(st);
			}
	}
	std::vector<Vec3> players;
	for (const auto& r : s_lanes)
		for (size_t i = 0; i < r.nodes.size(); i += 250)
			players.push_back({r.nodes[i].point.x + 250.0f, r.nodes[i].point.y - 180.0f, r.nodes[i].point.z});
	assert(players.size() >= 60);

	//pass 1: empty blockers, verify zero KeepRight evaluations in WalledNew and bit-identical output across all column phases + fallback
	s_blockers.assign(s_lanes.size(), {});
	s_walledKeepRights = 0;
	uint64_t totalChecked = 0, totalCandidates = 0;
	const float columns[] = {1400.0f, 2100.0f, 2800.0f, 3500.0f, 1750.0f};
	for (size_t k = 0; k < players.size(); ++k) {
		const Vec3& p = players[k];
		float fx = std::sin((float)k), fy = std::cos((float)k);
		Vec3 arrival{p.x + 4200.0f, p.y - 2600.0f, p.z};
		std::vector<Vec3> riding{{p.x + 3100.0f, p.y + 1200.0f, p.z}, {p.x - 2400.0f, p.y - 1900.0f, p.z}};
		for (float col : columns) {
			uint32_t seed = (uint32_t)(k * 31 + (uint32_t)col);
			auto oldOut = CandidatesOld(p, fx, fy, 2000.0f, 9000.0f, col, arrival, 4600.0f, riding, seed);
			auto newOut = CandidatesNew(p, fx, fy, 2000.0f, 9000.0f, col, arrival, 4600.0f, riding, seed);
			assert(oldOut.size() == newOut.size());
			for (size_t j = 0; j < oldOut.size(); ++j) assert(Same(oldOut[j], newOut[j]));
			totalChecked++;
			totalCandidates += newOut.size();
		}
	}
	assert(s_walledKeepRights == 0);

	//pass 2: populated blockers on every road, verify bit-identical output with overlapping and non-overlapping blockers
	for (size_t r = 0; r < s_lanes.size(); ++r) {
		float len = s_lanes[r].length;
		if (len > 12000.0f) {
			Lanes::Blocker b1, b2;
			b1.begin = len * 0.30f; b1.end = b1.begin + 250.0f; b1.low = 10.0f; b1.high = 160.0f;
			b2.begin = len * 0.65f; b2.end = b2.begin + 300.0f; b2.low = -160.0f; b2.high = -10.0f;
			s_blockers[r].push_back(b1);
			s_blockers[r].push_back(b2);
		}
	}
	for (size_t k = 0; k < players.size(); ++k) {
		const Vec3& p = players[k];
		float fx = std::cos((float)k), fy = std::sin((float)k);
		Vec3 arrival{p.x - 3800.0f, p.y + 2100.0f, p.z};
		std::vector<Vec3> riding{{p.x - 2800.0f, p.y + 1500.0f, p.z}};
		for (float col : columns) {
			uint32_t seed = (uint32_t)(k * 97 + (uint32_t)col);
			auto oldOut = CandidatesOld(p, fx, fy, 2000.0f, 9000.0f, col, arrival, 4600.0f, riding, seed);
			auto newOut = CandidatesNew(p, fx, fy, 2000.0f, 9000.0f, col, arrival, 4600.0f, riding, seed);
			assert(oldOut.size() == newOut.size());
			for (size_t j = 0; j < oldOut.size(); ++j) assert(Same(oldOut[j], newOut[j]));
			totalChecked++;
			totalCandidates += newOut.size();
		}
	}
	assert(s_walledKeepRights > 0);
	printf("patrol candidates parity: %zu roads, %zu spots, %llu queries, %llu candidates bit-identical\n",
		s_lanes.size(), players.size(), (unsigned long long)totalChecked, (unsigned long long)totalCandidates);
	return 0;
}
'''


def shipped_roads():
	patrols_dir = ROOT / 'config/drivables/patrols'
	ini = configparser.ConfigParser(interpolation=None)
	ini.read(patrols_dir / 'patrols.ini', encoding='utf-8')
	count = ini.getint('Patrols', 'iRoads')
	paths = []
	for i in range(count):
		rel = ini.get(f'Road{i}', 'sFile').replace('\\', '/')
		p = patrols_dir / rel
		assert p.is_file(), f'missing road file: {p}'
		paths.append(str(p))
	assert len(paths) == count and count >= 21
	return paths


def squash(path):
	return re.sub(r'\s+', '', (ROOT / path).read_text(encoding='utf-8'))


def main():
	roads = shipped_roads()
	with tempfile.TemporaryDirectory(prefix='patrol-candidates-') as tmp:
		src = Path(tmp) / 'parity.cpp'
		exe = Path(tmp) / 'parity'
		src.write_text(HARNESS_CPP, encoding='utf-8')
		for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined']):
			subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-I', str(ROOT), *flags,
				str(src), str(ROOT / 'src/LaneRoad.cpp'), '-o', str(exe)], check=True)
			subprocess.run([str(exe), *roads], check=True)

	patrol = squash('drivables/PatrolRoads.cpp')
	assert 'std::deque<Network>s_networks;' in patrol
	assert 'if(!blockers||blockers->empty())returnfalse;' in patrol
	assert 'RoadObstacles::Build(network.lanes[r],network.obstacles[r]);' in patrol
	assert patrol.index('SpawnSafety::PointInView(at)') < patrol.index('Walled(r,d,p-column-lanes.trafficHalfWidth*2,p+kSpawnLead)')
	assert patrol.index('SpawnSafety::Clear(at,&unsafeWhy)') < patrol.index('Walled(r,d,p-column-lanes.trafficHalfWidth*2,p+kSpawnLead)')

	blockers = squash('drivables/LaneBlockers.cpp')
	assert 'if(indices&&r<indices->size())s_statics[r].baseIndex=&(*indices)[r];' in blockers
	assert 'statics.reshaped=true;' in blockers
	runtime = squash('drivables/LaneRuntime.cpp')
	assert 'LaneBlockers::Update(roads,s_ridden,generation,dt,PatrolRoads::ObstacleIndices());' in runtime

	journeys = squash('drivables/RiderJourneys.cpp')
	assert 'JourneyContent::Reset()' not in journeys
	main_cpp = squash('main.cpp')
	assert 'Drivables::JourneyContent::Prebuild();' in main_cpp
	print('patrol candidates: parity and spawn-cost wiring passed')


if __name__ == '__main__':
	main()
