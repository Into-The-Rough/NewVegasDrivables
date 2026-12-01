#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "nvse/GameForms.h"
#include "nvse/GameSettings.h"
#include "MineHazards.h"
#include <cmath>

namespace Drivables::MineHazards {
	constexpr float kGatherPeriod = .25f;
	//room kept past the reach the engine tests a rider against
	constexpr float kMargin = 40;
	static MineKeepOut::Mine s_mines[MineKeepOut::kMaxMines];
	static UInt32 s_count = 0, s_users = 0;
	static float s_wait = 0;

	UInt32 Space(const TESObjectCELL* cell)
	{
		if (!cell) return 0;
		if (cell->IsInterior()) return cell->refID;
		return cell->worldSpace ? cell->worldSpace->refID : 0;
	}

	void Reset()
	{
		s_count = 0;
		s_users = 0;
		s_wait = 0;
	}

	void Release(UInt32 user)
	{
		s_users &= ~user;
		if (!s_users) {
			s_count = 0;
			s_wait = 0;
		}
	}

	UInt32 Mines(const MineKeepOut::Mine*& out)
	{
		out = s_mines;
		return s_count;
	}

	void Gather(float dt, UInt32 user)
	{
		s_users |= user;
		//the period runs on the lowest user's calls alone, so two users a frame read no more often than one
		if (user != (s_users & (0u - s_users)) || (s_wait -= dt) > 0) return;
		s_wait = kGatherPeriod;
		s_count = 0;
		ProcessManager* manager = ProcessManager::Get();
		if (!manager->objects.data) return;
		UInt32 upper = manager->objects.firstFreeEntry;
		if (upper > manager->objects.capacity) upper = manager->objects.capacity;
		//0x11CF7E0 = fMineExteriorRadiusMult, the proximity test 0x9C39E0 scales the reach by it outside
		const float exterior = reinterpret_cast<Setting*>(0x11CF7E0)->data.f;
		for (UInt32 i = 0; i < upper && s_count < MineKeepOut::kMaxMines; i++) {
			MobileObject* object = manager->objects.data[i];
			if (!object || object->typeID != kFormType_GrenadeProjectile) continue;
			Projectile* mine = static_cast<Projectile*>(object);
			if (mine->IsDeleted() || (mine->projFlags & Projectile::kProjFlag_MineDisarmed) || !mine->parentCell || !mine->baseForm
				|| mine->baseForm->typeID != kFormType_BGSProjectile || !mine->IsProximityTriggered() || mine->GetDisabled())
				continue;
			float radius = static_cast<BGSProjectile*>(mine->baseForm)->altProximity * (mine->parentCell->IsInterior() ? 1 : exterior);
			const NiVector3& at = mine->position;
			if (!(radius > 0) || !std::isfinite(radius) || !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z)) continue;
			s_mines[s_count++] = {mine->refID, Space(mine->parentCell), at.x, at.y, at.z, radius + kMargin};
		}
	}

	MineKeepOut::Cut Nearest(TESObjectREFR* ride, const RoadSectionFollow::Point& from, const RoadSectionFollow::Point& mid,
		const RoadSectionFollow::Point& target, float halfWidth)
	{
		if (!ride || !s_count) return {};
		return MineKeepOut::Nearest(from, mid, target, halfWidth, Space(ride->parentCell), s_mines, s_count);
	}
}
