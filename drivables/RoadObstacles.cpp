#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "RoadObstacles.h"
#include "RoadSurfaceModel.h"
#include <cmath>
#include <windows.h>

namespace Drivables::RoadObstacles {
	int64_t Key(float x, float y)
	{
		int64_t bx = (int64_t)std::floor(x / kBucket), by = (int64_t)std::floor(y / kBucket);
		return (bx << 32) ^ (by & 0xFFFFFFFF);
	}

	void Build(const Lanes::Road& road, Index& index)
	{
		index.buckets.clear();
		for (const auto& node : road.nodes) {
			float reach = (std::max)(node.left, node.right) + kReach;
			for (float dx = -reach; dx <= reach + kBucket; dx += kBucket)
				for (float dy = -reach; dy <= reach + kBucket; dy += kBucket)
					index.buckets.insert(Key(node.point.x + (std::min)(dx, reach), node.point.y + (std::min)(dy, reach)));
		}
	}

	//a collision body that moves or is batted aside: a rigid body (collisionType 1, as HkResolveBody takes it) whose motion
	//type at +0xE8 (as FlightQuery::Execute reads it) is neither fixed nor keyframed, or whose layer is clutter, props,
	//weapon or debris
	static bool Loose(NiAVObject* node)
	{
		bhkNiCollisionObject* collision = node ? node->m_collisionObject : nullptr;
		bhkWorldObject* object = collision ? collision->worldObj : nullptr;
		auto* body = object ? (hkpWorldObject*)object->refObject : nullptr;
		if (!body || body->collisionType != 1) return false;
		UInt8 motion = *((UInt8*)body + 0xE8);
		UInt8 layer = body->layerType & 0x7F;
		return (motion != hkpMotion::kMotionType_FixedRigid && motion != hkpMotion::kMotionType_KeyframedRigid) || layer == LAYER_CLUTTER
			|| layer == LAYER_PROPS || layer == LAYER_WEAPON || layer == LAYER_DEBRIS_SMALL || layer == LAYER_DEBRIS_LARGE;
	}

	//something a ride would strike carries collision on its root or one of the root's children, markers, effects and
	//most plants carry none, and none of it moves
	static bool Solid(NiNode* root)
	{
		if (!root) return false;
		bool collides = root->m_collisionObject != nullptr;
		if (Loose(root)) return false;
		if (root->m_children.data)
			for (UInt32 i = 0; i < root->m_children.Size(); i++) {
				NiAVObject* child = root->m_children[i];
				if (!child || !child->m_collisionObject) continue;
				if (Loose(child)) return false;
				collides = true;
			}
		return collides;
	}

	static bool Fill(const TESObjectREFR* ref, TESForm* base, Lanes::Footprint& out)
	{
		const SInt16* bounds = static_cast<TESBoundObject*>(base)->bounds;
		float scale = std::isfinite(ref->scale) && ref->scale > 0 ? ref->scale : 1.0f;
		if (bounds[3] <= bounds[0] || bounds[4] <= bounds[1] || bounds[5] <= bounds[2]) return false;
		out.x = ref->position.x;
		out.y = ref->position.y;
		out.z = ref->position.z;
		out.yaw = ref->rotation.z;
		out.minX = bounds[0] * scale;
		out.minY = bounds[1] * scale;
		out.minZ = bounds[2] * scale;
		out.maxX = bounds[3] * scale;
		out.maxY = bounds[4] * scale;
		out.maxZ = bounds[5] * scale;
		out.ref = ref->refID;
		return std::isfinite(out.x) && std::isfinite(out.y) && std::isfinite(out.z) && std::isfinite(out.yaw);
	}

	bool Box(const TESObjectREFR* ref, Lanes::Footprint& out)
	{
		TESForm* base = ref ? ref->baseForm : nullptr;
		return base && base->IsBoundObject() && Fill(ref, base, out);
	}

	//a placed static or moveable static, enabled, loaded and solid, not the road itself, its bounds box scaled and
	//turned as it stands
	static bool Read(TESObjectREFR* ref, Lanes::Footprint& out)
	{
		if (!ref || ref->IsDeleted() || ref->GetDisabled() || ref->IsActor()) return false;
		TESForm* base = ref->baseForm;
		if (!base || (base->typeID != kFormType_TESObjectSTAT && base->typeID != kFormType_BGSMovableStatic)) return false;
		if (RoadSurfaceModel(base->GetModelPath()) || !Solid(ref->GetRefNiNode()) || !Fill(ref, base, out)) return false;
		return (std::max)(out.maxX - out.minX, out.maxY - out.minY) <= kLargest;
	}

	//every road reading within this long of the last grid read shares it
	constexpr ULONGLONG kShareMs = 250;
	static std::vector<Lanes::Footprint> s_grid;
	static std::vector<Cell> s_cells;
	static ULONGLONG s_readAt = 0;

	static bool ReadGrid()
	{
		s_grid.clear();
		s_cells.clear();
		TES* tes = TES::GetSingleton();
		GridCellArray* grid = tes && !tes->currentInterior ? tes->gridCellArray : nullptr;
		if (!grid || !grid->gridCells) return false;
		UInt32 count = grid->gridSize * grid->gridSize;
		for (UInt32 i = 0; i < count; i++) {
			TESObjectCELL* cell = grid->gridCells[i];
			if (!cell || cell->IsInterior() || !cell->exteriorCoords) continue;
			s_cells.push_back({cell->exteriorCoords->x, cell->exteriorCoords->y});
			//fields only under the native lock, no calls back into the world
			cell->RefLockEnter();
			for (auto it = cell->objectList.Begin(); (bool)it; ++it) {
				Lanes::Footprint footprint;
				if (Read(it.Get(), footprint)) s_grid.push_back(footprint);
			}
			cell->RefLockLeave();
		}
		return true;
	}

	bool Gather(const Index& index, std::vector<Lanes::Footprint>& out, std::vector<Cell>& cells)
	{
		out.clear();
		cells.clear();
		if (index.buckets.empty()) return false;
		ULONGLONG now = GetTickCount64();
		if (!s_readAt || now - s_readAt > kShareMs) {
			s_readAt = 0;
			if (!ReadGrid()) return false;
			s_readAt = now;
		}
		for (const auto& footprint : s_grid)
			if (index.buckets.count(Key(footprint.x, footprint.y))) out.push_back(footprint);
		cells = s_cells;
		return true;
	}

	void Reset()
	{
		s_grid.clear();
		s_cells.clear();
		s_readAt = 0;
	}
}
