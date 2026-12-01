#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "internal/netimmerse.h"
#include "internal/utility.h"
#include "RaceCrowd.h"
#include "Racing.h"
#include "RaceSettings.h"
#include "RaceAudio.h"
#include "CrowdTypes.h"
#include "CrowdBehaviour.h"
#include "CrowdFigures.h"
#include "CrowdSprites.h"
#include "CrowdSpriteLayout.h"
#include "CrowdActors.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "Log.h"
#include <cfloat>
#include <cmath>
#include <algorithm>
#include <random>
#include <unordered_map>
#include <vector>

namespace Drivables::RaceCrowd
{
	constexpr unsigned kCapacity = 8000;
	//placement: rows start this far outside the road edge, one body per slot along each row
	constexpr float kVergeGap = 220.0f, kRowGap = 62.0f, kSlotSpacing = 58.0f, kJitter = 16.0f;
	//the course is dressed in blocks, four rows around the start and through corners
	constexpr float kBlockLength = 520.0f, kStartZone = 1400.0f;
	constexpr float kCornerProbe = 320.0f, kCornerAngle = 0.35f;
	constexpr unsigned kMaxRows = 4;
	//a spot must sit this far from every part of the road and near the road's own height
	constexpr float kRoadClearance = 140.0f, kMaxRise = 260.0f;
	constexpr float kDrawDistance = 12000.0f, kShadowDistance = 4500.0f;
	constexpr unsigned kGroundChecksPerFrame = 128, kGroundReadsPerFrame = 256;
	//the nearest s_figureBudget within kFigureDistance are skinned figures, everyone else a sprite.
	//a figure is some ten shapes and each is drawn again for every lighting pass it is in, five or
	//more under floodlights: 160 of them measured over ten thousand draws a frame at a night start
	static unsigned s_figureBudget = RaceSettings::kDefinitions[RaceSettings::CrowdFigures].initial;
	constexpr float kFigureDistance = 1800.0f, kFigureHysteresis = 80.0f;
	constexpr float kBudgetBin = 16.0f;
	constexpr unsigned kBudgetBins = 160;
	constexpr UInt32 kCellChildNode = 0x5497A0;

	//the worldgen stands: Bench01 every kBenchStep along each stand line from kBenchStart, two seats
	//a bench, the standing row behind them on the same terrace
	constexpr float kBenchStart = 90.0f, kBenchEnd = 60.0f, kBenchStep = 170.0f, kSeatOffset = 38.0f;
	constexpr float kStandBehind = 52.0f, kStandSpacing = 46.0f, kStandKeepOut = 260.0f;
	//nobody stands this near a raider post or the ground it fires over
	constexpr float kPostKeepOut = 260.0f;
	//nobody stands within kNeighbourGap of someone wearing the same figure
	constexpr float kNeighbourGap = 150.0f;
	enum Tier : unsigned { kStand, kCluster, kVerge, kTierCount };
	static const unsigned kDensityBudget[3] = { 2500, 5000, kCapacity };
	constexpr float kVergeEmptyShare = 0.6f;

	static std::vector<Spectator> s_crowd;
	static std::vector<unsigned> s_benchFigures;
	static const RaceCore::Track* s_course = nullptr;
	static float s_courseLength = 0;
	static unsigned s_courseCount = 0, s_groundCursor = 0;
	static unsigned s_histogram[kBudgetBins] = {};
	static float s_figureCutoff = 0;
	static NiVector3 s_lastVehicle = {};
	static UInt32 s_lastVehicleId = 0, s_preparedWorld = 0;
	static unsigned s_density = 1, s_builtDensity = ~0u;
	static bool s_updating = false, s_clearPending = false;

	static NiNode* DynamicNode(TESObjectCELL* cell)
	{
		return cell ? ((NiNode*(__thiscall*)(TESObjectCELL*))kCellChildNode)(cell) : nullptr;
	}

	void ReloadSettings(const char* path)
	{
		unsigned density = GetPrivateProfileIntA("Race", "iCrowdDensity", 1, path);
		s_density = density > 2 ? 1 : density;
		const auto& figures = RaceSettings::kDefinitions[RaceSettings::CrowdFigures];
		s_figureBudget = RaceSettings::Normalize(RaceSettings::CrowdFigures, GetPrivateProfileIntA("Race", figures.key, figures.initial, path));
	}

	static float CornerAngle(const RaceCore::Track& track, float distance)
	{
		RaceCore::Point a = RaceCore::At(track, distance - kCornerProbe).forward;
		RaceCore::Point b = RaceCore::At(track, distance + kCornerProbe).forward;
		float la = sqrtf(a.x * a.x + a.y * a.y), lb = sqrtf(b.x * b.x + b.y * b.y);
		if (la < 1e-3f || lb < 1e-3f) return 0;
		float dot = (a.x * b.x + a.y * b.y) / (la * lb);
		return acosf(dot > 1.0f ? 1.0f : dot < -1.0f ? -1.0f : dot);
	}

	static bool ClearOfRoad(const RaceCore::Track& track, float x, float y)
	{
		float limit = track.halfWidth + kRoadClearance;
		for (unsigned i = 0; i < track.count; i++) {
			float dx = track.points[i].x - x, dy = track.points[i].y - y;
			if (dx * dx + dy * dy < limit * limit) return false;
		}
		return true;
	}

	static float FacingRoad(const RaceCore::Track& track, float x, float y)
	{
		float best = FLT_MAX, heading = 0;
		for (unsigned i = 0; i < track.count; i++) {
			float dx = track.points[i].x - x, dy = track.points[i].y - y, d = dx * dx + dy * dy;
			if (d < best) { best = d; heading = atan2f(dx, dy); }
		}
		return heading;
	}

	static Spectator Make(std::mt19937& rng, float x, float y, float z, float heading, bool bench, bool terrace)
	{
		std::uniform_real_distribution<float> unit(0.0f, 1.0f);
		Spectator s = {};
		s.home = { x, y, z };
		s.position = s.home;
		s.terrace = terrace;
		s.homeHeading = s.heading = heading;
		if (bench && !s_benchFigures.empty())
			s.figure = s_benchFigures[(unsigned)(unit(rng) * s_benchFigures.size()) % s_benchFigures.size()];
		else
			s.figure = (unsigned)(unit(rng) * CrowdSpriteLayout::kFigures) % CrowdSpriteLayout::kFigures;
		s.phase = unit(rng);
		s.rate = 0.85f + unit(rng) * 0.3f;
		s.scale = 0.94f + unit(rng) * 0.12f;
		s.mesh = -1;
		CrowdBehaviour::Start(s, bench);
		return s;
	}

	//figures go out once everyone stands where they will, each avoiding the figures already given
	//to the people around them; a spot with every figure taken nearby keeps its random one
	static void AssignFigures(std::mt19937& rng)
	{
		std::uniform_real_distribution<float> unit(0.0f, 1.0f);
		auto key = [](float x, float y) {
			return ((UInt64)(UInt32)(SInt32)floorf(x / kNeighbourGap) << 32) | (UInt32)(SInt32)floorf(y / kNeighbourGap);
		};
		std::unordered_map<UInt64, std::vector<unsigned>> grid;
		unsigned clashes = 0;
		for (unsigned i = 0; i < s_crowd.size(); i++) {
			Spectator& s = s_crowd[i];
			bool taken[CrowdSpriteLayout::kFigures] = {};
			int gx = (int)floorf(s.home.x / kNeighbourGap), gy = (int)floorf(s.home.y / kNeighbourGap);
			for (int dx = -1; dx <= 1; dx++)
				for (int dy = -1; dy <= 1; dy++) {
					auto hit = grid.find(((UInt64)(UInt32)(gx + dx) << 32) | (UInt32)(gy + dy));
					if (hit == grid.end()) continue;
					for (unsigned j : hit->second) {
						const Spectator& o = s_crowd[j];
						float ox = o.home.x - s.home.x, oy = o.home.y - s.home.y;
						if (ox * ox + oy * oy < kNeighbourGap * kNeighbourGap) taken[o.figure] = true;
					}
				}
			unsigned choices[CrowdSpriteLayout::kFigures], count = 0;
			if (s.bench) {
				for (unsigned f : s_benchFigures) if (!taken[f]) choices[count++] = f;
			}
			else {
				for (unsigned f = 0; f < CrowdSpriteLayout::kFigures; f++) if (!taken[f]) choices[count++] = f;
			}
			if (count) s.figure = choices[(unsigned)(unit(rng) * count) % count];
			else clashes++;
			CrowdBehaviour::Start(s, s.bench);
			grid[key(s.home.x, s.home.y)].push_back(i);
		}
		if (clashes) Log("race crowd: %u spots had every figure nearby already", clashes);
	}

	static void Build(const RaceCore::Track& track)
	{
		s_crowd.clear();
		s_benchFigures.clear();
		for (unsigned f = 0; f < CrowdSpriteLayout::kFigures; f++)
			if (CrowdSpriteLayout::kRuns[f][CrowdFigures::Sit].frames) s_benchFigures.push_back(f);
		std::mt19937 rng((unsigned)track.length ^ (track.count << 16));
		std::uniform_real_distribution<float> unit(0.0f, 1.0f);
		auto signedUnit = [&]() { return unit(rng) * 2.0f - 1.0f; };
		std::vector<Spectator> tiers[kTierCount];
		//each stand line is a terrace of benches: two seats a bench, a standing row behind on the same step
		for (unsigned i = 0; i < track.standCount; i++) {
			const RaceCore::Stand& st = track.stands[i];
			float lo = (std::min)(st.x0, st.x1), hi = (std::max)(st.x0, st.x1), mid = (lo + hi) * 0.5f;
			float toward = FacingRoad(track, mid, st.y);
			float away = fabsf(toward) > 1.5708f ? 1.0f : -1.0f;
			for (float bx = lo + kBenchStart; bx < hi - kBenchEnd; bx += kBenchStep)
				for (int seat = -1; seat <= 1; seat += 2) {
					float px = bx + seat * kSeatOffset;
					tiers[kStand].push_back(Make(rng, px, st.y, st.z, FacingRoad(track, px, st.y), true, true));
				}
			for (float x = lo + kStandSpacing * 0.5f; x < hi; x += kStandSpacing) {
				float px = x + signedUnit() * 8.0f, py = st.y + away * kStandBehind + signedUnit() * 6.0f;
				tiers[kStand].push_back(Make(rng, px, py, st.z, FacingRoad(track, px, py) + signedUnit() * 0.15f, false, true));
			}
		}
		unsigned blocks = (unsigned)(track.length / kBlockLength);
		for (unsigned block = 0; block < blocks; block++) {
			for (int side = -1; side <= 1; side += 2) {
				float start = block * kBlockLength;
				float fromStart = start < track.length - start ? start : track.length - start;
				bool cluster = fromStart < kStartZone || CornerAngle(track, start + kBlockLength * 0.5f) > kCornerAngle;
				if (!cluster && unit(rng) < kVergeEmptyShare) continue;
				unsigned rows = cluster ? kMaxRows : 1 + (unsigned)(unit(rng) * 2.0f);
				std::vector<Spectator>& tier = tiers[cluster ? kCluster : kVerge];
				for (float along = 0; along < kBlockLength; along += kSlotSpacing) {
					RaceCore::Sample sample = RaceCore::At(track, start + along);
					float fl = sqrtf(sample.forward.x * sample.forward.x + sample.forward.y * sample.forward.y);
					if (fl < 1e-3f) continue;
					float sx = sample.forward.y / fl * side, sy = -sample.forward.x / fl * side;
					for (unsigned row = 0; row < rows; row++) {
						float lateral = track.halfWidth + kVergeGap + row * kRowGap + signedUnit() * kJitter;
						float shift = signedUnit() * kJitter + (row & 1) * kSlotSpacing * 0.5f;
						float x = sample.p.x + sx * lateral + sample.forward.x / fl * shift;
						float y = sample.p.y + sy * lateral + sample.forward.y / fl * shift;
						//facing the road, heading clockwise from +y
						float heading = atan2f(sample.p.x - x, sample.p.y - y) + signedUnit() * 0.3f;
						tier.push_back(Make(rng, x, y, sample.p.z, heading, false, false));
					}
				}
			}
		}
		unsigned found[kTierCount] = {};
		size_t budget = kDensityBudget[s_density];
		for (unsigned t = 0; t < kTierCount && s_crowd.size() < budget; t++) {
			std::vector<Spectator>& tier = tiers[t];
			//other stretches of road run close by, and the roadside stays clear in front of the stand
			size_t kept = 0;
			for (const Spectator& s : tier) {
				bool clear = ClearOfRoad(track, s.position.x, s.position.y);
				for (unsigned i = 0; clear && i < track.postCount; i++)
					clear = RaceCore::ClearOfPost(track.posts[i], s.position.x, s.position.y, kPostKeepOut);
				for (unsigned i = 0; clear && t != kStand && i < track.standCount; i++) {
					const RaceCore::Stand& st = track.stands[i];
					float lo = (std::min)(st.x0, st.x1) - kStandKeepOut, hi = (std::max)(st.x0, st.x1) + kStandKeepOut;
					clear = s.position.x < lo || s.position.x > hi || fabsf(s.position.y - st.y) > kStandKeepOut;
				}
				if (clear) tier[kept++] = s;
			}
			tier.resize(kept);
			found[t] = (unsigned)kept;
			if (s_crowd.size() + tier.size() > budget) {
				std::shuffle(tier.begin(), tier.end(), rng);
				tier.resize(budget - s_crowd.size());
			}
			s_crowd.insert(s_crowd.end(), tier.begin(), tier.end());
		}
		AssignFigures(rng);
		s_builtDensity = s_density;
		s_groundCursor = 0;
		unsigned seated = 0;
		for (const Spectator& s : s_crowd) seated += s.bench;
		Log("race crowd: %u spectators (%s), %u on bench seats: stand %u, start and corners %u, roadside %u available",
			(unsigned)s_crowd.size(), RaceSettings::kCrowdDensityChoices[s_density], seated, found[kStand], found[kCluster], found[kVerge]);
	}

	//0x4572E0 reads the landscape heightmap, no cast, and fails outside a loaded cell
	static bool Landscape(float x, float y, float& z)
	{
		TES* tes = TES::GetSingleton();
		NiPoint2 point = {x, y};
		return tes && tes->GetTerrainHeight(&point, &z) && std::isfinite(z);
	}

	//a roadside spot stands on the landscape, a terrace on the height it was built with
	static void Ground()
	{
		if (s_crowd.empty()) return;
		for (unsigned i = 0; i < kGroundChecksPerFrame; i++) {
			Spectator& s = s_crowd[s_groundCursor];
			s_groundCursor = (s_groundCursor + 1) % s_crowd.size();
			if (s.grounded) continue;
			float ground = 0;
			if (!Landscape(s.home.x, s.home.y, ground)) continue;
			s.grounded = true;
			s.readX = s.home.x;
			s.readY = s.home.y;
			if (s.terrace) {
				s.lift = s.home.z - ground;
				continue;
			}
			//a cliff or pit beside the road is no place to stand
			if (fabsf(ground - s.home.z) > kMaxRise) s.scale = 0;
			s.home.z = s.position.z = ground;
		}
	}

	static void ReleaseAll()
	{
		for (Spectator& s : s_crowd) {
			if (s.mesh >= 0) CrowdFigures::Release(s.mesh);
			s.mesh = -1;
		}
	}

	//a crowd not updated this frame would stand frozen, an empty batch hides itself at End
	static void Hide()
	{
		ReleaseAll();
		CrowdSprites::Begin();
		CrowdSprites::End();
	}

	//a load forgets the stand-ins, the save kept them and the sweep retires them out of sight
	static void ClearNow()
	{
		ReleaseAll();
		CrowdSprites::Clear();
		CrowdFigures::Clear();
		CrowdActors::Clear();
		s_crowd.clear();
		s_course = nullptr;
		s_courseLength = 0;
		s_courseCount = 0;
		s_figureCutoff = 0;
		s_lastVehicleId = 0;
		s_preparedWorld = 0;
	}

	struct Guard {
		NiNode* parent = nullptr;
		Guard() { s_updating = true; }
		~Guard()
		{
			if (s_clearPending) ClearNow();
			s_clearPending = false;
			NiReplaceObject(&parent, nullptr);
			if (s_clearPending) ClearNow();
			s_clearPending = false;
			s_updating = false;
		}
	};

	void Prepare()
	{
		if (s_updating) return;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESWorldSpace* world = pc ? pc->GetParentWorld() : nullptr;
		UInt32 worldID = world ? world->refID : 0;
		if (!worldID) return;
		bool course = false;
		for (unsigned i = 0; i < Racing::CourseCount(); ++i)
			if (Racing::CourseWorld(i) == worldID) {
				course = true;
				break;
			}
		if (!course) return;
		Guard guard;
		s_preparedWorld = worldID;
		UInt32 start = GetTickCount();
		bool sprites = CrowdSprites::Prepare();
		if (s_clearPending) return;
		bool figures = CrowdFigures::Prepare();
		if (s_clearPending) return;
		Log("race preparation: world %08X crowd sprites %s figures %s in %u ms", worldID,
			sprites ? "ready" : "unavailable", figures ? "ready" : "unavailable", GetTickCount() - start);
	}

	void Clear()
	{
		s_clearPending = true;
		if (s_updating) return;
		s_updating = true;
		ClearNow();
		s_clearPending = false;
		s_updating = false;
	}

	//the player's ride as a threat: where it is, where it heads and how fast
	static void Vehicle(CrowdScene& scene, float dt)
	{
		UInt32 vehicle = GetPlayerVehicle();
		TESForm* form = vehicle ? LookupForm(vehicle) : nullptr;
		TESObjectREFR* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		if (!ref) { s_lastVehicleId = 0; return; }
		NiVector3 p = ref->position;
		if (s_lastVehicleId == vehicle && dt > 0) {
			float vx = (p.x - s_lastVehicle.x) / dt, vy = (p.y - s_lastVehicle.y) / dt;
			float speed = sqrtf(vx * vx + vy * vy);
			if (std::isfinite(speed) && speed > 1.0f) {
				scene.vehicle = vehicle;
				scene.vehiclePosition = p;
				scene.vehicleDirection = { vx / speed, vy / speed, 0 };
				scene.vehicleSpeed = speed;
			}
		}
		s_lastVehicle = p;
		s_lastVehicleId = vehicle;
	}

	void Update(float dt)
	{
		if (s_updating || !std::isfinite(dt) || dt <= 0) return;
		Guard guard;
		if (dt > 0.1f) dt = 0.1f;
		const RaceCore::Track* course = Racing::LoadedCourse();
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!course || !pc || !pc->parentCell) {
			TESWorldSpace* world = s_preparedWorld && pc ? pc->GetParentWorld() : nullptr;
			if ((s_course || s_preparedWorld) && (!world || world->refID != s_preparedWorld)) Clear();
			//a missing cell passes in a frame, a missing course stays
			else if (!course && !s_crowd.empty()) Hide();
			return;
		}
		if (course != s_course || course->length != s_courseLength || course->count != s_courseCount || s_density != s_builtDensity) {
			Hide();
			s_course = course;
			s_courseLength = course->length;
			s_courseCount = course->count;
			Build(*course);
			return;
		}
		NiReplaceObject(&guard.parent, DynamicNode(pc->parentCell));
		bool sprites = CrowdSprites::Attach(guard.parent);
		if (s_clearPending) return;
		if (!sprites) {
			Hide();
			return;
		}
		bool figures = CrowdFigures::Attach(guard.parent);
		if (s_clearPending) return;
		Ground();
		if (s_clearPending) return;

		CrowdScene scene;
		scene.ground = Landscape;
		scene.groundReads = kGroundReadsPerFrame;
		RaceCore::Point racers[16];
		scene.racerCount = Racing::RacerPositions(racers, 16);
		scene.racers = racers;
		scene.leaderValid = Racing::LeaderPosition(scene.leader);
		Vehicle(scene, dt);

		for (unsigned& count : s_histogram) count = 0;
		bool roar = false;
		CrowdSprites::Begin();
		for (Spectator& s : s_crowd) {
			if (s.gone || !s.grounded || s.scale <= 0) continue;
			float burst = s.burst;
			CrowdBehaviour::Think(s, scene, dt);
			roar |= burst <= 0 && s.burst > 0;
			float dx = s.position.x - pc->position.x, dy = s.position.y - pc->position.y;
			float distance = sqrtf(dx * dx + dy * dy);
			if (distance > kDrawDistance) {
				if (s.mesh >= 0) CrowdFigures::Release(s.mesh);
				s.mesh = -1;
				continue;
			}
			unsigned bin = (unsigned)(distance / kBudgetBin);
			if (bin < kBudgetBins) s_histogram[bin]++;
			bool figure = figures && s_figureBudget && distance < s_figureCutoff - (s.mesh >= 0 ? 0 : kFigureHysteresis);
			if (figure && s.mesh < 0) s.mesh = CrowdFigures::Acquire(s.figure);
			if (s_clearPending) return;
			if (!figure && s.mesh >= 0) {
				CrowdFigures::Release(s.mesh);
				s.mesh = -1;
			}
			if (s.mesh >= 0)
				CrowdFigures::Pose(s.mesh, s.position, s.heading, s.scale, { s.from, s.fromTime }, { s.role, s.time }, s.blend);
			else CrowdSprites::Draw(s);
			if (s_clearPending) return;
			if (distance < kShadowDistance) CrowdSprites::Shadow(s.position, s.scale);
		}
		CrowdSprites::End();
		if (figures) CrowdFigures::Finish();
		if (s_clearPending) return;
		//the roar follows the leader past each group of spectators, the audio spaces them out
		if (roar && scene.leaderValid) RaceAudio::Roar(scene.leader);
		CrowdActors::Update(dt, nullptr, nullptr, 0);
		if (s_clearPending) return;
		//the budget turns into next frame's figure distance
		unsigned nearer = 0;
		s_figureCutoff = kFigureDistance;
		for (unsigned bin = 0; bin < kBudgetBins; bin++) {
			nearer += s_histogram[bin];
			if (nearer > s_figureBudget) {
				s_figureCutoff = bin * kBudgetBin;
				break;
			}
		}
	}
}
