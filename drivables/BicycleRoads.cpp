#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "drivables/BicycleRoads.h"
#include "drivables/RoadSurfaceModel.h"
#include "drivables/WheelClearance.h"
#include "drivables/SceneApi.h"
#include <cmath>
#include <cstring>

namespace Drivables {
	UInt32 DrivablesFrame();
}

namespace Drivables::BicycleRoads {
	constexpr uint32_t kMaxGrid = 11, kMaxVisits = 32768;
	constexpr float kMargin = 384, kRefreshDistance = 128, kRefreshTime = 0.25f;
	static Candidates s_candidates;
	static uint32_t s_vehicle = 0, s_cell = 0, s_frame = 0;
	static uintptr_t s_root = 0;
	static NiVector3 s_position;
	static float s_wait = 0;
	static bool s_busy = false;

	static bool Road(TESObjectREFR* ref)
	{
		if (!ref || !ref->baseForm || ref->IsDeleted()) return false;
		auto* base = ref->baseForm;
		if (base->typeID != kFormType_TESObjectSTAT && base->typeID != kFormType_BGSStaticCollection) return false;
		return RoadSurfaceModel(base->GetModelPath());
	}

	NiNode* Resolve(uint32_t id)
	{
		auto* form = LookupForm(id);
		if (!form || !form->GetIsReference()) return nullptr;
		auto* ref = (TESObjectREFR*)form;
		if (!Road(ref) || !ref->parentCell || !ref->parentCell->IsAttached() || ref->GetDisabled()) return nullptr;
		return ref->GetRefNiNode();
	}

	static bool Near(NiNode* root, const NiVector3& position)
	{
		if (!root || !root->m_kWorldBound) return false;
		const auto& bound = *root->m_kWorldBound;
		if (!std::isfinite(bound.radius) || bound.radius <= 0) return false;
		//padded candidate bounds cover both tyres between refreshes, native pick tests the surface
		float radius = bound.radius + kMargin;
		return std::fabs(bound.center.x - position.x) <= radius
			&& std::fabs(bound.center.y - position.y) <= radius
			&& std::fabs(bound.center.z - position.z) <= radius;
	}

	static void Collect(TESObjectCELL* cell, const NiVector3& position, uint32_t& visits)
	{
		if (s_candidates.limited || !cell || !cell->IsAttached()) return;
		cell->RefLockEnter();
		for (auto it = cell->objectList.Begin(); it; ++it) {
			if (visits++ >= kMaxVisits) {
				s_candidates.limited = true;
				break;
			}
			auto* ref = it.Get();
			if (!Road(ref) || !Near(ref->GetRefNiNode(), position)) continue;
			bool seen = false;
			for (uint32_t i = 0; i < s_candidates.count; ++i) seen |= s_candidates.ids[i] == ref->refID;
			if (seen) continue;
			if (s_candidates.count == kCapacity) {
				s_candidates.limited = true;
				break;
			}
			s_candidates.ids[s_candidates.count++] = ref->refID;
		}
		cell->RefLockLeave();
	}

	Candidates Nearby(const WheelClearance::Scene& scene)
	{
		if (s_busy || !scene.vehicle || !scene.root || !scene.vehicle->parentCell) return {};
		auto* parent = scene.vehicle->parentCell;
		const auto& position = ((NiAVObject*)scene.root)->m_transformWorld.translate;
		uint32_t frame = DrivablesFrame();
		float dx = position.x - s_position.x, dy = position.y - s_position.y, dz = position.z - s_position.z;
		bool reset = scene.refID != s_vehicle || parent->refID != s_cell || (uintptr_t)scene.root != s_root
			|| frame < s_frame || frame - s_frame > 1;
		if (frame != s_frame && std::isfinite(scene.dt) && scene.dt > 0) s_wait -= scene.dt;
		s_frame = frame;
		if (!reset && s_wait > 0 && dx * dx + dy * dy + dz * dz < kRefreshDistance * kRefreshDistance) return s_candidates;
		s_busy = true;
		s_candidates = {};
		s_vehicle = scene.refID;
		s_cell = parent->refID;
		s_root = (uintptr_t)scene.root;
		s_position = position;
		s_wait = kRefreshTime;
		uint32_t visits = 0;
		Collect(parent, position, visits);
		auto* world = parent->worldSpace;
		//0x588070 stores the persistent cell at world+0x34
		if (world && world->cell != parent) Collect(world->cell, position, visits);
		auto* tes = TES::GetSingleton();
		auto* grid = tes ? tes->gridCellArray : nullptr;
		if (world && grid && grid->gridCells && grid->gridSize <= kMaxGrid) {
			for (uint32_t i = 0; i < grid->gridSize * grid->gridSize && !s_candidates.limited; ++i) {
				auto* cell = grid->gridCells[i];
				if (cell && cell != parent && cell != world->cell && cell->worldSpace == world) Collect(cell, position, visits);
			}
		} else if (world && grid && grid->gridSize > kMaxGrid) s_candidates.limited = true;
		s_busy = false;
		return s_candidates;
	}
}
