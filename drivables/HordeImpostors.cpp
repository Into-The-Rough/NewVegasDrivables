#include "HordeBoundary.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "internal/netimmerse.h"
#include "internal/utility.h"
#include "nvse/GameTasks.h"
#include "HordeImpostors.h"
#include "HordeWorkBudget.h"
#include "HordeView.h"
#include "SpriteBatch.h"
#include "OrganicHits.h"
#include "SceneApi.h"
#include "Traffic.h"
#include "Log.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

//the horde beyond the ring of real ghouls is a sea of rigid pose meshes: one nif per
//phase of the feral run cycle, every impostor a clone of the first pose whose geometry
//data is swapped as its phase advances. no actor, no havok, no skinning
namespace Drivables::HordeImpostors
{
	constexpr unsigned kPoses = 32, kGaits = 3, kLevels = 2, kMaxImpostors = 6000;
	//level 1 is the decimated bake, used past kLodDistance, past kFarDistance poses only flip every third frame
	constexpr float kLodDistance = 1200.0f, kFarDistance = 2500.0f;
	static const char* const kLevelSuffix[kLevels] = { "", "_lod" };
	constexpr unsigned kContactQueue = 16;
	constexpr float kGhoulMass = 60.0f, kHitSpeed = 105.0f;
	constexpr float kStandoffBand = 250.0f;
	//personal reach runs from kReachMin to kReachMin + kReachSpread, most bodies near the front
	constexpr float kReachMin = 0.6f, kReachSpread = 2.4f, kPressFloor = 0.06f, kMarginSpread = 60.0f;
	//gait 0 is the run cycle, gait 1 the walk, cycle lengths from the baked clips
	//gait 2 is the claw cycle, a pose set only: the sprite sheet shows a clawing body walking
	constexpr unsigned kAttackGait = 2;
	static const char* const kGaitNames[kGaits] = { "run", "walk", "attack" };
	static const float kCycleSeconds[kGaits] = { 0.6666667f, 1.3333334f, 1.6f };
	static const float kGaitSpeed[kGaits] = { 1.0f, 0.38f, 0.0f };
	//a body leaning on a ride slower than kGripSpeed (units/s) for kGripDelay starts clawing at it,
	//at most kMaxClawing at a time, a faster ride shakes the grip off
	constexpr float kGripSpeed = 210.0f, kGripDelay = 1.5f, kGripReach = 14.0f;
	constexpr unsigned kMaxClawing = 10;
	constexpr float kWalkShare = 0.3f;
	constexpr float kSeparation = 48.0f;
	//grid cells as wide as the separation radius, the span covers the cull radius both ways
	constexpr float kGridCell = kSeparation;
	constexpr unsigned kGridSpan = 200;
	//steering (separation, wander, terrain) runs every frame near, every kLodStride frames past
	//kLodDistance and every kFarStride frames past kFarDistance, motion itself runs every frame
	constexpr unsigned kLodStride = 2, kFarStride = 3;
	constexpr float kHiddenSteerSeconds = 0.1f, kHiddenSteerClearance = 512.0f;
	//a body switches to its sprite past spriteDistance and back to its mesh inside spriteDistance less this
	constexpr float kSpriteHysteresis = 100.0f;
	constexpr float kSpriteBoundHeight = 64.0f, kSpriteBoundRadius = 128.0f;
	constexpr float kViewMargin = 128.0f, kViewSpread = 0.2f;
	//tools/ghoul_sprites_layout.json: 2 gaits x 32 frames x 16 angles on a 32 x 32 atlas
	constexpr unsigned kSpriteFrames = 32, kSpriteAngles = 16;
	static const char* const kSpritePath = "meshes\\drivables\\horde\\ghoul_sprites.nif";
	static const char* const kElementPath = "meshes\\drivables\\horde\\elements.nif";
	static const char* const kBatchPaths[] = {kSpritePath, kElementPath};
	constexpr unsigned kBatchCount = sizeof(kBatchPaths) / sizeof(*kBatchPaths);
	static SpriteBatch s_sprites(kSpritePath, {32, 32, 148.48f, 0.09375f}, 6000);
	static SpriteBatch s_elements(kElementPath, {4, 8, 160.0f, 0.05f}, kMaxImpostors);
	static bool s_elementsReady=false;
	//distance histogram that turns the mesh budget into a cutoff distance for the next frame
	constexpr float kBudgetBin = 16.0f;
	constexpr unsigned kBudgetBins = 512;
	constexpr float kCameraExclusion = 1.75f, kBehindSpread = 1.4f;
	constexpr UInt32 kUnloadFile = 0x445300;
	constexpr unsigned kLoadBatch = 8;
	constexpr double kLoadBudgetMicros = 2000;
	constexpr UInt32 kClone = 0xA5D680, kNiNew = 0xAA13E0, kNiNodeCtor = 0xA5ECB0;
	constexpr UInt32 kUpdate = 0xA59C60, kCellChildNode = 0x5497A0;

	struct Impostor
	{
		NiNode* node = nullptr;
		NiGeometry* shape = nullptr;
		NiVector3 position = {};
		float heading = 0, phase = 0, speedScale = 1, groundZ = 0;
		float wanderPhase = 0, scale = 1;
		float moveX = 0, moveY = 0, targetHeading = 0, drive = 0.4f, steerTime = 0;
		float steerDelay = 0;
		bool steeringDeferred = false;
		//this body's stand-off as a multiple of the shared one, so the front of the sea is ragged
		float reach = 1.0f;
		//how far off the ride's outline this body stops, so the mob round a ride is not a clean shell
		float margin = 0;
		float grip = 0;
		bool clawing = false;
		unsigned shownGait = 0;
		int pose = -1;
		unsigned gait = 0, level = 0;
		bool sprite = false;
		bool removed = false;
		HordeElementPolicy::State elements;
	};
	struct Contact { NiVector3 position; float heading; };

	static NiAVObject* s_templates[kLevels][kGaits][kPoses] = {};
	static NiGeometryData* s_poseData[kLevels][kGaits][kPoses] = {};
	static unsigned s_frame = 0;
	enum Section { kSectionAdd, kSectionGrid, kSectionLoop, kSectionNodes, kSectionCount };
	static double s_sectionMicros[kSectionCount] = {};
	static unsigned s_updateFrames = 0, s_steers = 0, s_pairTests = 0;
	static unsigned s_deferredSteers = 0;
	static unsigned s_band[3] = {};
	static unsigned s_histogram[kBudgetBins] = {};
	//sprites go to the batch nearest first so the depth test rejects what the front rows hide
	struct SpriteRequest { NiVector3 position; unsigned cell; float scale; unsigned bin; };
	static std::vector<SpriteRequest> s_spriteRequests, s_spriteOrder;
	static unsigned s_spriteBins[kBudgetBins] = {};
	static unsigned s_meshes = 0;
	static float s_budgetDistance = 1e9f;
	static LARGE_INTEGER s_tickRate = {};
	static Contact s_contacts[kContactQueue];
	static unsigned s_contactCount = 0, s_contacts_total = 0;
	static NiNode* s_root = nullptr;
	static bool s_loaded = false, s_loadFailed = false, s_attached = false, s_spritesReady = false, s_attackReady = false;
	static bool s_loading = false, s_clearing = false, s_discardPoses = false;
	static unsigned s_loadCursor = 0, s_loadBatches = 0;
	static unsigned s_batchCursor = 0;
	static NiAVObject* s_batchTemplates[kBatchCount] = {};
	static double s_loadMicros = 0, s_loadPeakMicros = 0;
	static unsigned s_clawing = 0;
	static NiVector3 s_clawAt = {};
	static std::vector<Impostor> s_impostors;
	static std::mt19937 s_rng{ 0x48u };
	static float s_statusTimer = 0;
	static unsigned s_promoted = 0, s_demoted = 0, s_culled = 0;
	static unsigned s_squashed = 0, s_epoch = 0;
	static bool s_updating = false;
	static size_t s_respawnCursor = 0;
	static short s_grid[kGridSpan * kGridSpan];
	static short s_next[kMaxImpostors];

	static void AddRef(NiRefObject* object) { InterlockedIncrement((volatile LONG*)&object->m_uiRefCount); }
	static void ReleaseRef(NiRefObject* object)
	{
		if (!InterlockedDecrement((volatile LONG*)&object->m_uiRefCount)) object->Free();
	}
	static ModelLoader* Loader() { return ModelLoader::GetSingleton(); }
	static void Unload(ModelLoader* loader, const char* path)
	{
		//0x445300 releases one model-cache hold independently of the ni references
		((void(__thiscall*)(ModelLoader*, const char*, UInt8, int))kUnloadFile)(loader, path, 1, 1);
	}
	//child node 4 of a cell is the dynamic bucket the world render draws every frame,
	//the same home the debris and wreck props use
	static NiNode* DynamicNode(TESObjectCELL* cell)
	{
		return cell ? ((NiNode*(__thiscall*)(TESObjectCELL*))kCellChildNode)(cell) : nullptr;
	}
	static void UpdateNode(NiAVObject* node)
	{
		NiUpdateData data = {};
		((void(__thiscall*)(NiAVObject*, NiUpdateData*))kUpdate)(node, &data);
	}
	//vtable 41 UpdateDownwardPass: world transform and bound of the node and its children only
	static void UpdateDownward(NiAVObject* node)
	{
		NiUpdateData data = {};
		(*(void(__thiscall**)(NiAVObject*, NiUpdateData*, UInt32))(*(UInt8**)node + 0xA4))(node, &data, 0);
	}
	//vtable 63 UpdateUpwardPass: the node's bound from its children, then the parent chain
	static void UpdateUpward(NiAVObject* node)
	{
		(*(void(__thiscall**)(NiAVObject*))(*(UInt8**)node + 0xFC))(node);
	}
	static double Micros(const LARGE_INTEGER& from, const LARGE_INTEGER& to)
	{
		return s_tickRate.QuadPart ? (to.QuadPart - from.QuadPart) * 1e6 / (double)s_tickRate.QuadPart : 0.0;
	}

	static NiGeometry* FirstShape(NiAVObject* root)
	{
		NiNode* node = root ? root->GetNiNode() : nullptr;
		if (!node) return nullptr;
		for (UInt32 i = 0; i < node->m_children.Size(); i++) {
			NiAVObject* child = node->m_children.data[i];
			NiGeometry* geometry = child ? child->GetNiGeometry() : nullptr;
			if (geometry) return geometry;
		}
		return nullptr;
	}

	static bool Load()
	{
		if (s_loading || s_clearing) return false;
		if (s_loaded || s_loadFailed) return s_loaded;
		ModelLoader* loader = Loader();
		if (!loader) return false;
		s_loading = true;
		struct Guard {
			~Guard() { s_loading = false; }
		} guard;
		unsigned epoch = s_epoch;
		if (!s_tickRate.QuadPart) QueryPerformanceFrequency(&s_tickRate);
		LARGE_INTEGER start = {}, now = {};
		bool timed = QueryPerformanceCounter(&start) != 0;
		double elapsed = 0;
		for (unsigned count = 0; count < kLoadBatch && s_loadCursor < kLevels * kGaits * kPoses; ++count) {
			unsigned l = s_loadCursor / (kGaits * kPoses);
			unsigned g = s_loadCursor / kPoses % kGaits, i = s_loadCursor % kPoses;
			char path[96];
			snprintf(path, sizeof path, "meshes\\drivables\\horde\\ghoul_%s%s_%u.nif", kGaitNames[g], kLevelSuffix[l], i);
			NiAVObject* root = loader->LoadModel(path, 0, true, false, false);
			if (epoch != s_epoch) {
				Unload(loader, path);
				return false;
			}
			NiGeometry* shape = FirstShape(root);
			NiGeometryData* data = shape ? shape->geometryData : nullptr;
			if (!root || !data) {
				Log("horde impostors: %s%s pose %u failed to load (root %p shape %p)", kGaitNames[g], kLevelSuffix[l], i, root, shape);
				Unload(loader, path);
				if (epoch != s_epoch) return false;
				if (g != kAttackGait) {
					s_loadFailed = true;
					return false;
				}
				s_loadCursor += kPoses - i;
			} else {
				AddRef(root);
				AddRef(data);
				s_templates[l][g][i] = root;
				s_poseData[l][g][i] = data;
				++s_loadCursor;
			}
			if (timed && QueryPerformanceCounter(&now) && now.QuadPart >= start.QuadPart) elapsed = Micros(start, now);
			if (elapsed >= kLoadBudgetMicros) break;
		}
		++s_loadBatches;
		s_loadMicros += elapsed;
		if (elapsed > s_loadPeakMicros) s_loadPeakMicros = elapsed;
		if (s_loadCursor < kLevels * kGaits * kPoses) return false;
		s_loaded = true;
		s_attackReady = s_poseData[0][kAttackGait][kPoses - 1] && s_poseData[1][kAttackGait][kPoses - 1];
		Log("horde impostors: %u levels x %u gaits x %u poses loaded, %u and %u vertices", kLevels, kGaits, kPoses,
			s_poseData[0][0][0]->numVertices, s_poseData[1][0][0]->numVertices);
		Log("horde pose loading: %u batches total %.3f max %.3f ms", s_loadBatches, s_loadMicros / 1000, s_loadPeakMicros / 1000);
		return true;
	}

	bool Prepare()
	{
		if (s_updating || s_loading || s_clearing) return false;
		if (!s_loaded) {
			Load();
			return s_loadFailed;
		}
		if (s_batchCursor == kBatchCount) return true;
		ModelLoader* loader = Loader();
		if (!loader) return false;
		s_loading = true;
		struct Guard {
			~Guard() { s_loading = false; }
		} guard;
		unsigned epoch = s_epoch;
		const char* path = kBatchPaths[s_batchCursor];
		LARGE_INTEGER start = {}, end = {};
		bool timed = QueryPerformanceCounter(&start) != 0;
		NiAVObject* root = loader->LoadModel(path, 0, true, false, false);
		if (epoch != s_epoch) {
			Unload(loader, path);
			return false;
		}
		if (root) {
			AddRef(root);
			s_batchTemplates[s_batchCursor] = root;
		} else {
			Unload(loader, path);
			if (epoch != s_epoch) return false;
		}
		++s_batchCursor;
		double micros = timed && QueryPerformanceCounter(&end) && end.QuadPart >= start.QuadPart ? Micros(start, end) : 0;
		Log("horde batch preload: %s %s %.3f ms", path, root ? "cached" : "unavailable", micros / 1000);
		return s_batchCursor == kBatchCount;
	}

	static bool Attach(TESObjectCELL* cell)
	{
		NiNode* dynamic = DynamicNode(cell);
		if (!dynamic) return false;
		if (!s_root) {
			void* memory = ((void*(__cdecl*)(UInt32))kNiNew)(0xAC);
			s_root = memory ? ((NiNode*(__thiscall*)(void*, int))kNiNodeCtor)(memory, 0) : nullptr;
			if (!s_root) return false;
			AddRef(s_root);
		}
		//AddObject detaches from the previous parent itself, a cell that unloaded has
		//already cleared its children's parent pointer
		if (s_root->m_parent != dynamic) {
			dynamic->AddObject(s_root, true);
			UpdateNode(s_root);
			Log("horde impostors: attached under cell %08X dynamic node %p", cell->refID, dynamic);
		}
		s_attached = true;
		s_spritesReady = s_sprites.Attach(s_root);
		s_elementsReady = s_elements.Attach(s_root);
		return true;
	}

	static void Detach()
	{
		if (!s_attached || !s_root) return;
		if (s_root->m_parent) s_root->m_parent->RemoveObject(s_root);
		s_attached = false;
	}

	static bool Create(Impostor& impostor)
	{
		NiAVObject* clone = ((NiAVObject*(__thiscall*)(NiAVObject*))kClone)(s_templates[0][0][0]);
		NiGeometry* shape = FirstShape(clone);
		if (!clone || !shape) {
			if (clone) { AddRef(clone); ReleaseRef(clone); }
			return false;
		}
		AddRef(clone);
		clone->m_flags |= NiAVObject::kNiFlag_IgnoreFade;
		impostor.node = clone->GetNiNode();
		impostor.shape = shape;
		impostor.pose = -1;
		s_root->AddObject(clone, true);
		return true;
	}

	static void Destroy(Impostor& impostor)
	{
		if (!impostor.node) return;
		if (s_root) s_root->RemoveObject(impostor.node);
		ReleaseRef(impostor.node);
		impostor.node = nullptr;
		impostor.shape = nullptr;
	}

	void Clear(bool keepPoses)
	{
		if (!keepPoses) s_discardPoses = true;
		if (s_clearing) return;
		s_clearing = true;
		struct Guard {
			~Guard() { s_clearing = false; }
		} guard;
		++s_epoch;
		s_respawnCursor = 0;
		s_squashed = 0;
		s_deferredSteers = 0;
		for (auto& impostor : s_impostors) Destroy(impostor);
		s_impostors.clear();
		s_sprites.Clear();
		s_elements.Clear();
		s_elementsReady=false;
		s_spritesReady = false;
		Detach();
		if (s_root) {
			ReleaseRef(s_root);
			s_root = nullptr;
		}
		if (s_discardPoses) {
			ModelLoader* loader = Loader();
			for (unsigned i = 0; i < kBatchCount; ++i) {
				NiAVObject* root = s_batchTemplates[i];
				s_batchTemplates[i] = nullptr;
				if (!root) continue;
				ReleaseRef(root);
				if (loader) Unload(loader, kBatchPaths[i]);
			}
			s_batchCursor = 0;
			for (unsigned l = 0; l < kLevels; l++) {
				for (unsigned g = 0; g < kGaits; g++) {
					for (unsigned i = 0; i < kPoses; i++) {
						NiGeometryData* data = s_poseData[l][g][i];
						NiAVObject* root = s_templates[l][g][i];
						s_poseData[l][g][i] = nullptr;
						s_templates[l][g][i] = nullptr;
						if (data) ReleaseRef(data);
						if (root) ReleaseRef(root);
						if (loader && root) {
							char path[96];
							snprintf(path, sizeof path, "meshes\\drivables\\horde\\ghoul_%s%s_%u.nif", kGaitNames[g], kLevelSuffix[l], i);
							Unload(loader, path);
						}
					}
				}
			}
			s_loaded = false;
			s_attackReady = false;
			s_loadFailed = false;
			s_loadCursor = s_loadBatches = 0;
			s_loadMicros = s_loadPeakMicros = 0;
			s_discardPoses = false;
		}
		s_contactCount = 0;
		Log("horde impostors: cleared, promoted %u demoted %u culled %u", s_promoted, s_demoted, s_culled);
		s_promoted = s_demoted = s_culled = 0;
	}

	static float CameraYaw(PlayerCharacter* pc)
	{
		UInt8* scene = *(UInt8**)0x11DEB7C;
		UInt8* camera = scene ? *(UInt8**)(scene + 0xAC) : nullptr;
		if (camera) {
			const float* m = (const float*)(camera + 0x68);
			float fx = m[0], fy = m[3];
			if (std::isfinite(fx) && std::isfinite(fy) && fx * fx + fy * fy > 1e-4f)
				return atan2f(fy, fx);
		}
		return 1.5707963f - pc->rotation.z;
	}

	//a point behind the camera in a distance band, snapped to ground near the player's height
	bool PickSpawnPoint(float nearest, float farthest, NiVector3& out, float* heading)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		if (farthest < nearest + 50.0f) farthest = nearest + 50.0f;
		float cameraYaw = CameraYaw(pc);
		std::uniform_real_distribution<float> spread(-kBehindSpread, kBehindSpread);
		std::uniform_real_distribution<float> range(nearest, farthest);
		for (unsigned attempt = 0; attempt < 8; attempt++) {
			float bearing = cameraYaw + 3.1415927f + spread(s_rng);
			float away = bearing - cameraYaw;
			while (away > 3.1415927f) away -= 6.2831853f;
			while (away < -3.1415927f) away += 6.2831853f;
			if (fabsf(away) < kCameraExclusion) continue;
			float distance = range(s_rng);
			NiVector3 at = { pc->position.x + cosf(bearing) * distance,
				pc->position.y + sinf(bearing) * distance, pc->position.z };
			if (!HordeBoundary::AllowsSpawn(at.x,at.y)) continue;
			if (!HordeWorkBudget::TakeProbe()) return false;
			if (!Traffic::GroundSnap(at, pc->position.z)) continue;
			if (fabsf(at.z - pc->position.z) > 600.0f) continue;
			out = at;
			//actor heading is clockwise from +y
			if (heading) *heading = atan2f(pc->position.x - at.x, pc->position.y - at.y);
			return true;
		}
		return false;
	}

	//each body gets its own build, pace, gait and stride phase
	static void Individualise(Impostor& impostor)
	{
		std::uniform_real_distribution<float> pace(0.85f, 1.15f), unit(0.0f, 1.0f), build(0.92f, 1.08f);
		impostor.speedScale = pace(s_rng);
		impostor.phase = unit(s_rng);
		impostor.wanderPhase = unit(s_rng) * 6.2831853f;
		impostor.scale = build(s_rng);
		impostor.gait = unit(s_rng) < kWalkShare ? 1 : 0;
		float spread = unit(s_rng);
		impostor.reach = kReachMin + kReachSpread * spread * spread;
		impostor.margin = unit(s_rng) * kMarginSpread;
		impostor.moveX = impostor.moveY = 0;
		impostor.targetHeading = impostor.heading;
		impostor.drive = 0.4f;
		impostor.steerTime = 0;
		impostor.steerDelay = 0;
		impostor.steeringDeferred = false;
		impostor.pose = -1;
		if (impostor.node) impostor.node->m_transformLocal.scale = impostor.scale;
	}

	static void Respawn(Impostor& impostor, const Params& params)
	{
		impostor.elements={};
		impostor.removed = true;
		if (impostor.node) impostor.node->Hide();
		if (!HordeWorkBudget::TakeRespawn()) return;
		NiVector3 at;
		float heading = 0;
		if (!PickSpawnPoint(params.spawnNear, params.spawnFar, at, &heading)) return;
		impostor.position = at;
		impostor.groundZ = at.z;
		impostor.heading = heading;
		Individualise(impostor);
		impostor.grip = 0;
		impostor.clawing = false;
		impostor.removed = false;
	}

	unsigned Squashed() { return s_squashed; }

	unsigned Element(const NiVector3& centre, HordeElementPolicy::Kind kind)
	{
		unsigned affected=0;
		for (auto& imp:s_impostors) {
			if (imp.removed || !HordeElementPolicy::Near(imp.position.x-centre.x,imp.position.y-centre.y,imp.position.z-centre.z)) continue;
			HordeElementPolicy::Apply(imp.elements,kind);
			++affected;
		}
		return affected;
	}

	static void RemoveBody(Impostor& imp)
	{
		imp.removed = true;
		if (imp.node) imp.node->Hide();
	}

	static bool Burn(Impostor& imp, float dt)
	{
		if (imp.removed || !HordeElementPolicy::Step(imp.elements,dt)) return false;
		RemoveBody(imp);
		++s_squashed;
		return true;
	}

	static bool Squish(Impostor& imp, const Params& params, float facing)
	{
		if (imp.removed || !params.obstacleVehicle || params.obstacleSpeed <= kHitSpeed || facing <= 0) return false;
		NiVector3 at = imp.position;
		float mass = kGhoulMass * imp.scale * imp.scale * imp.scale * facing * facing;
		RemoveBody(imp);
		++s_squashed;
		OrganicHits::Hit(params.obstacleVehicle, mass, params.obstacleSpeed / 70.0f, at);
		return true;
	}

	unsigned Wipeout()
	{
		unsigned killed=0;
		for (auto& imp:s_impostors) if (!imp.removed) { RemoveBody(imp); ++killed; }
		s_squashed+=killed;
		s_clawing=0;
		s_sprites.Begin();
		s_sprites.End();
		s_elements.Begin();
		s_elements.End();
		return killed;
	}

	void Add(const NiVector3& position, float heading)
	{
		if (!HordeBoundary::AllowsSpawn(position.x,position.y)) return;
		if (s_impostors.size() >= kMaxImpostors || !s_loaded || !s_root) return;
		Impostor impostor;
		if (!Create(impostor)) return;
		impostor.position = position;
		impostor.groundZ = position.z;
		impostor.heading = heading;
		Individualise(impostor);
		s_impostors.push_back(impostor);
		s_demoted++;
	}

	bool TakeNearest(float ring, NiVector3& position, float& heading)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !(ring > 0)) return false;
		int best = -1;
		float bestDistance = ring * ring;
		for (size_t i = 0; i < s_impostors.size(); i++) {
			//keep timed effects on their owner; contact still squishes them through the normal score path.
			if (s_impostors[i].removed || HordeElementPolicy::Active(s_impostors[i].elements)) continue;
			float dx = s_impostors[i].position.x - pc->position.x;
			float dy = s_impostors[i].position.y - pc->position.y;
			float distance = dx * dx + dy * dy;
			if (distance < bestDistance) {
				bestDistance = distance;
				best = (int)i;
			}
		}
		if (best < 0) return false;
		position = s_impostors[best].position;
		heading = s_impostors[best].heading;
		Destroy(s_impostors[best]);
		s_impostors[best] = s_impostors.back();
		s_impostors.pop_back();
		s_promoted++;
		return true;
	}

	bool TakeContact(NiVector3& position, float& heading)
	{
		if (!s_contactCount) return false;
		const Contact& contact = s_contacts[--s_contactCount];
		position = contact.position;
		heading = contact.heading;
		return true;
	}

	unsigned Clawing(NiVector3& at)
	{
		if (s_clawing) at = s_clawAt;
		return s_clawing;
	}

	unsigned Count()
	{
		return (unsigned)s_impostors.size();
	}

	static void BuildGrid(const NiVector3& origin)
	{
		for (auto& head : s_grid) head = -1;
		for (size_t i = 0; i < s_impostors.size(); i++) {
			s_next[i] = -1;
			if (s_impostors[i].removed) continue;
			int gx = (int)floorf((s_impostors[i].position.x - origin.x) / kGridCell) + kGridSpan / 2;
			int gy = (int)floorf((s_impostors[i].position.y - origin.y) / kGridCell) + kGridSpan / 2;
			if (gx < 0 || gy < 0 || gx >= (int)kGridSpan || gy >= (int)kGridSpan) continue;
			short& head = s_grid[gy * kGridSpan + gx];
			s_next[i] = head;
			head = (short)i;
		}
	}

	static void Separate(size_t index, const NiVector3& origin, float& pushX, float& pushY)
	{
		const Impostor& self = s_impostors[index];
		int gx = (int)floorf((self.position.x - origin.x) / kGridCell) + kGridSpan / 2;
		int gy = (int)floorf((self.position.y - origin.y) / kGridCell) + kGridSpan / 2;
		pushX = pushY = 0;
		for (int cy = gy - 1; cy <= gy + 1; cy++) {
			for (int cx = gx - 1; cx <= gx + 1; cx++) {
				if (cx < 0 || cy < 0 || cx >= (int)kGridSpan || cy >= (int)kGridSpan) continue;
				for (short j = s_grid[cy * kGridSpan + cx]; j >= 0; j = s_next[j]) {
					if ((size_t)j == index || s_impostors[j].removed) continue;
					s_pairTests++;
					float dx = self.position.x - s_impostors[j].position.x;
					float dy = self.position.y - s_impostors[j].position.y;
					float d2 = dx * dx + dy * dy;
					if (d2 >= kSeparation * kSeparation || d2 < 1e-3f) continue;
					float d = sqrtf(d2);
					float strength = (kSeparation - d) / (kSeparation * d);
					pushX += dx * strength;
					pushY += dy * strength;
				}
			}
		}
	}

	//the costly half of a step: heading, pace and the ground under the feet
	static void Steer(Impostor& imp, size_t index, const NiVector3& origin, float dx, float dy, float distance,
		float standoff, TES* tes)
	{
		float elapsed = imp.steerTime;
		imp.steerTime = 0;
		s_steers++;
		//the sea closes on the player and eases off across kStandoffBand as each body nears its
		//own stand-off, where it keeps leaning in and the crowd behind builds up against it
		float dirX = distance > 1.0f ? dx / distance : 0, dirY = distance > 1.0f ? dy / distance : 0;
		float press = (distance - standoff * imp.reach) / kStandoffBand;
		press = press < kPressFloor ? kPressFloor : press > 1 ? 1 : press;
		float moveScale = press;
		float pushX, pushY;
		Separate(index, origin, pushX, pushY);
		//a slow drift of heading keeps the sea from marching in lockstep
		imp.wanderPhase += elapsed * 0.7f;
		float wander = sinf(imp.wanderPhase) * 0.25f;
		float wx = dirX * cosf(wander) - dirY * sinf(wander), wy = dirX * sinf(wander) + dirY * cosf(wander);
		float vx = wx * moveScale + pushX * 0.8f, vy = wy * moveScale + pushY * 0.8f;
		float len = sqrtf(vx * vx + vy * vy);
		if (len > 1.0f) { vx /= len; vy /= len; len = 1.0f; }
		imp.moveX = vx;
		imp.moveY = vy;
		imp.drive = 0.4f + 0.6f * len * moveScale;
		//a body held up at its stand-off faces the player, not wherever the jostling shoves it
		if (press < 0.5f) imp.targetHeading = atan2f(dirX, dirY);
		else if (len > 0.05f) imp.targetHeading = atan2f(vx, vy);
		//the landscape height is read straight off the LAND grid, no ray
		if (tes) {
			NiPoint2 point = { imp.position.x, imp.position.y };
			float ground = 0;
			if (tes->GetTerrainHeight(&point, &ground) && std::isfinite(ground)) imp.groundZ = ground;
		}
	}

	static void Replenish(const Params& params)
	{
		unsigned wanted = params.count > kMaxImpostors ? kMaxImpostors : params.count;
		while (s_impostors.size() > wanted) {
			Destroy(s_impostors.back());
			s_impostors.pop_back();
		}
		for (size_t visited = 0; visited < s_impostors.size() && HordeWorkBudget::RespawnsLeft(); ++visited) {
			if (s_respawnCursor >= s_impostors.size()) s_respawnCursor = 0;
			Impostor& imp = s_impostors[s_respawnCursor++];
			if (imp.removed) Respawn(imp, params);
		}
		while (s_impostors.size() < wanted && HordeWorkBudget::RespawnsLeft()) {
			Impostor impostor;
			if (!Create(impostor)) break;
			Respawn(impostor, params);
			s_impostors.push_back(impostor);
		}
	}

	static void Step(float dt, const Params& params)
	{
		unsigned epoch = s_epoch;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell || !std::isfinite(dt) || dt <= 0) return;
		if (!Load() || !Attach(pc->parentCell)) return;
		if (dt > 0.1f) dt = 0.1f;
		LARGE_INTEGER marks[kSectionCount + 1];
		QueryPerformanceCounter(&marks[0]);
		s_frame++;
		Replenish(params);
		QueryPerformanceCounter(&marks[1]);
		BuildGrid(pc->position);
		QueryPerformanceCounter(&marks[2]);
		TES* tes = TES::GetSingleton();
		float obstacleKeep = params.obstacleRadius + 24.0f;
		bool ramming = params.obstacleSpeed > 250.0f;
		unsigned swapsLeft = params.swaps;
		s_band[0] = s_band[1] = s_band[2] = 0;
		s_clawing = 0;
		for (unsigned& count : s_histogram) count = 0;
		float spriteCutoff = s_budgetDistance < params.spriteDistance ? s_budgetDistance : params.spriteDistance;
		s_meshes = 0;
		s_sprites.Begin();
		s_elements.Begin();
		s_spriteRequests.clear();
		for (unsigned& count : s_spriteBins) count = 0;
		for (size_t i = 0; i < s_impostors.size(); i++) {
			Impostor& imp = s_impostors[i];
			if (imp.removed) continue;
			float movement=imp.elements.frost>0 ? HordeElementPolicy::kSlow : 1.0f;
			if (Burn(imp,dt)) continue;
			float dx = pc->position.x - imp.position.x, dy = pc->position.y - imp.position.y;
			float distance = sqrtf(dx * dx + dy * dy);
			if (distance > params.cull) {
				//finish a burn off-screen before reusing its body, so driving away cannot erase the kill.
				if (HordeElementPolicy::Active(imp.elements)) { imp.node->Hide(); continue; }
				RemoveBody(imp);
				s_culled++;
				continue;
			}
			//a fast ride reaching an impostor hands it over as a contact, a slow one shoulders it aside
			//nearest point on the ride's spine, the outline is a capsule around it
			float along = (imp.position.x - params.obstacleX) * params.obstacleForwardX
				+ (imp.position.y - params.obstacleY) * params.obstacleForwardY;
			along = along < -params.obstacleHalfLength ? -params.obstacleHalfLength
				: along > params.obstacleHalfLength ? params.obstacleHalfLength : along;
			float spineX = params.obstacleX + params.obstacleForwardX * along;
			float spineY = params.obstacleY + params.obstacleForwardY * along;
			float ox = imp.position.x - spineX, oy = imp.position.y - spineY;
			float obstacleDistance = sqrtf(ox * ox + oy * oy);
			float keep = obstacleKeep + imp.margin;
			bool leaning = imp.elements.frost<=0 && params.obstacleVehicle && params.obstacleSpeed < kGripSpeed && obstacleDistance < keep + kGripReach;
			imp.grip = leaning ? imp.grip + dt : 0;
			imp.clawing = imp.grip >= kGripDelay && s_clawing < kMaxClawing;
			if (imp.clawing) {
				if (!s_clawing || (s_frame + i) % (s_clawing + 1) == 0) s_clawAt = imp.position;
				s_clawing++;
				//a clawing body faces the ride's side, not the player
				if (obstacleDistance > 1.0f) imp.targetHeading = atan2f(-ox, -oy);
			}
			if (obstacleDistance < keep) {
				//struck at speed it becomes a real ghoul on the spot and the ride's collision
				//does the rest; overflow contacts use the squish path below
				if (ramming && swapsLeft && s_contactCount < kContactQueue && !HordeElementPolicy::Active(imp.elements)) {
					swapsLeft--;
					s_contacts[s_contactCount++] = { imp.position, imp.heading };
					s_contacts_total++;
					RemoveBody(imp);
					continue;
				}
				//only a body the ride drives into takes momentum, a glancing one by cos squared
				float facing = obstacleDistance > 1.0f
					? (ox * params.obstacleDirX + oy * params.obstacleDirY) / obstacleDistance : 0;
				if (Squish(imp, params, facing)) {
					if (epoch != s_epoch) return;
					continue;
				}
				if (obstacleDistance > 1.0f) {
					imp.position.x = spineX + ox / obstacleDistance * keep;
					imp.position.y = spineY + oy / obstacleDistance * keep;
				}
			}
			unsigned bin = (unsigned)(distance / kBudgetBin);
			s_histogram[bin < kBudgetBins ? bin : kBudgetBins - 1]++;
			unsigned band = distance > kFarDistance ? 2 : distance > kLodDistance ? 1 : 0;
			s_band[band]++;
			unsigned stride = band == 2 ? kFarStride : band == 1 ? kLodStride : 1;
			imp.steerTime += dt;
			imp.steerDelay -= dt;
			bool steer = (s_frame + i) % stride == 0;
			float travel = fabsf(params.speed * imp.speedScale) * kHiddenSteerSeconds;
			float steerReach = keep + kHiddenSteerClearance + fabsf(params.obstacleSpeed) * kHiddenSteerSeconds + travel;
			NiBound steeringBounds(imp.position.x, imp.position.y, imp.position.z + kSpriteBoundHeight * imp.scale, kSpriteBoundRadius * imp.scale);
			bool hidden = obstacleDistance > steerReach
				&& !HordeView::Visible(steeringBounds, kViewMargin + distance * kViewSpread + travel);
			if (hidden) {
				if (steer && imp.steerDelay > 0) {
					steer = false;
					imp.steeringDeferred = true;
					s_deferredSteers++;
				}
				if (steer) imp.steerDelay = kHiddenSteerSeconds;
			} else {
				steer = steer || imp.steeringDeferred;
				imp.steerDelay = imp.phase * kHiddenSteerSeconds;
			}
			if (steer) {
				imp.steeringDeferred = false;
				Steer(imp, i, pc->position, dx, dy, distance, params.standoff, tes);
			}
			unsigned gait = imp.clawing ? kAttackGait : imp.gait;
			float speed = params.speed * imp.speedScale * kGaitSpeed[gait] * movement;
			imp.position.x += imp.moveX * speed * dt;
			imp.position.y += imp.moveY * speed * dt;
			float turn = imp.targetHeading - imp.heading;
			while (turn > 3.1415927f) turn -= 6.2831853f;
			while (turn < -3.1415927f) turn += 6.2831853f;
			float step = 6.0f * dt;
			if (turn > step) turn = step;
			else if (turn < -step) turn = -step;
			imp.heading += turn;
			imp.phase += movement * (imp.clawing ? dt / kCycleSeconds[kAttackGait] * imp.speedScale
				: dt / kCycleSeconds[imp.gait] * imp.drive * imp.speedScale);
			while (imp.phase >= 1.0f) imp.phase -= 1.0f;
			imp.position.z = imp.groundZ;
			bool sprite = s_spritesReady && distance > spriteCutoff - (imp.sprite ? kSpriteHysteresis : 0);
			//all baked poses fit inside the sprite bound
			NiBound bounds(imp.position.x, imp.position.y, imp.position.z + kSpriteBoundHeight * imp.scale, kSpriteBoundRadius * imp.scale);
			bool visible = HordeView::Visible(bounds, kViewMargin + distance * kViewSpread);
			if (visible && s_elementsReady && HordeElementPolicy::Active(imp.elements)) {
				unsigned frame=imp.elements.fire>0 ? (unsigned)((HordeElementPolicy::kPyroSeconds-imp.elements.fire)*12)%8
					: 8+(unsigned)((HordeElementPolicy::kCryoSeconds-imp.elements.frost)*8)%16;
				s_elements.Add(imp.position,frame,imp.scale);
			}
			imp.node->SetHidden(sprite || !visible);
			if (sprite != imp.sprite) {
				imp.sprite = sprite;
				if (!sprite) {
					imp.pose = -1;
				}
			}
			if (!visible) continue;
			if (sprite) {
				unsigned angle = (unsigned)(s_sprites.ViewTurns(imp.position, imp.heading) * kSpriteAngles + 0.5f) % kSpriteAngles;
				unsigned frame = (unsigned)(imp.phase * kSpriteFrames) % kSpriteFrames;
				unsigned spriteBin = (unsigned)(distance / kBudgetBin);
				if (spriteBin >= kBudgetBins) spriteBin = kBudgetBins - 1;
				s_spriteBins[spriteBin]++;
				unsigned sheetGait = imp.clawing ? 1 : imp.gait;
				s_spriteRequests.push_back({ imp.position, (sheetGait * kSpriteFrames + frame) * kSpriteAngles + angle, imp.scale, spriteBin });
				continue;
			}
			s_meshes++;
			unsigned level = band ? 1 : 0;
			int pose = (int)(imp.phase * kPoses);
			if (pose >= (int)kPoses) pose = kPoses - 1;
			unsigned shown = imp.clawing && s_attackReady ? kAttackGait : imp.gait;
			if ((pose != imp.pose || level != imp.level || shown != imp.shownGait) && (band < 2 || (s_frame + i) % 3 == 0)) {
				imp.pose = pose;
				imp.level = level;
				imp.shownGait = shown;
				NiReplaceObject(&imp.shape->geometryData, s_poseData[level][shown][pose]);
			}
			imp.node->m_transformLocal.translate = imp.position;
			((void(__thiscall*)(NiMatrix33*, float))kAddr_MakeZRotation)(&imp.node->m_transformLocal.rotate, imp.heading);
			UpdateDownward(imp.node);
		}
		unsigned offset = 0;
		for (unsigned& count : s_spriteBins) {
			unsigned here = count;
			count = offset;
			offset += here;
		}
		s_spriteOrder.resize(s_spriteRequests.size());
		for (const SpriteRequest& request : s_spriteRequests) s_spriteOrder[s_spriteBins[request.bin]++] = request;
		for (const SpriteRequest& request : s_spriteOrder) s_sprites.Add(request.position, request.cell, request.scale);
		s_sprites.End();
		s_elements.End();
		unsigned nearer = 0;
		s_budgetDistance = 1e9f;
		for (unsigned bin = 0; bin < kBudgetBins; bin++) {
			nearer += s_histogram[bin];
			if (nearer > params.meshBudget) {
				s_budgetDistance = bin * kBudgetBin;
				break;
			}
		}
		QueryPerformanceCounter(&marks[3]);
		UpdateUpward(s_root);
		QueryPerformanceCounter(&marks[4]);
		for (unsigned s = 0; s < kSectionCount; s++) s_sectionMicros[s] += Micros(marks[s], marks[s + 1]);
		s_updateFrames++;
		s_statusTimer += dt;
		if (s_statusTimer >= 5.0f) {
			s_statusTimer = 0;
			double frames = s_updateFrames ? (double)s_updateFrames : 1.0;
			double total = 0;
			for (double micros : s_sectionMicros) total += micros;
			Log("horde impostors: %u live (near %u lod %u far %u meshes %u sprites %u cutoff %.0f), promoted %u demoted %u culled %u contacts %u squashed %u, "
				"update %.0f us/frame (add %.0f grid %.0f loop %.0f nodes %.0f), steers %.0f pair tests %.0f hidden deferred %.0f per frame over %u frames",
				(unsigned)s_impostors.size(), s_band[0], s_band[1], s_band[2], s_meshes, s_sprites.Count(),
				s_budgetDistance < params.spriteDistance ? s_budgetDistance : params.spriteDistance, s_promoted, s_demoted, s_culled, s_contacts_total, s_squashed,
				total / frames, s_sectionMicros[kSectionAdd] / frames, s_sectionMicros[kSectionGrid] / frames,
				s_sectionMicros[kSectionLoop] / frames, s_sectionMicros[kSectionNodes] / frames,
				s_steers / frames, s_pairTests / frames, s_deferredSteers / frames, s_updateFrames);
			for (double& micros : s_sectionMicros) micros = 0;
			s_updateFrames = s_steers = s_pairTests = s_deferredSteers = 0;
		}
	}

	void Update(float dt, const Params& params)
	{
		if (s_updating) return;
		s_updating = true;
		Step(dt, params);
		s_updating = false;
	}
}
