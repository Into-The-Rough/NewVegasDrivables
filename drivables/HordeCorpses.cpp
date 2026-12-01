#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "HordeCorpses.h"
#include "HordeView.h"
#include "SceneApi.h"
#include "SpawnRetirement.h"
#include <cmath>

namespace Drivables::HordeCorpses {
	constexpr uint32_t kCapacity = 128;
	constexpr uint32_t kRetained = 16;
	constexpr uint32_t kRetirementsPerFrame = 2;
	constexpr float kInitialSeconds = 1.5f;
	constexpr float kViewMargin = 64.0f;

	struct Corpse {
		uint32_t id = 0;
		uint32_t base = 0;
		uint32_t world = 0;
		uintptr_t instance = 0;
		float age = 0;
	};

	static Corpse s_corpses[kCapacity];
	static uint32_t s_count = 0;
	static uint32_t s_epoch = 0;
	static bool s_busy = false;
	static bool s_clearing = false;
	static bool s_clearPending = false;

	static Actor* Resolve(const Corpse& corpse)
	{
		if (corpse.world != SpawnedActorWorld()) return nullptr;
		TESForm* form = LookupForm(corpse.id);
		if (!form || reinterpret_cast<uintptr_t>(form) != corpse.instance || form->typeID != kFormType_Creature) return nullptr;
		Actor* actor = static_cast<Actor*>(form);
		if (actor->IsDeleted() || actor->GetDisabled() || !actor->GetDead()) return nullptr;
		return actor->baseForm && actor->baseForm->refID == corpse.base ? actor : nullptr;
	}

	static bool OffCamera(Actor* actor)
	{
		NiNode* root = actor->GetRefNiNode();
		return root && root->m_kWorldBound && !HordeView::Visible(*root->m_kWorldBound, kViewMargin);
	}

	void Track(uint32_t refID)
	{
		if (!refID || s_clearing || s_clearPending) return;
		uint32_t free = kCapacity;
		for (uint32_t i = 0; i < kCapacity; i++) {
			if (s_corpses[i].id == refID) return;
			if (!s_corpses[i].id && free == kCapacity) free = i;
		}
		if (free == kCapacity) return;
		TESForm* form = LookupForm(refID);
		if (!form || form->typeID != kFormType_Creature) return;
		Actor* actor = static_cast<Actor*>(form);
		if (actor->IsDeleted() || actor->GetDisabled() || !actor->GetDead() || !actor->baseForm) return;
		s_corpses[free] = {refID, actor->baseForm->refID, SpawnedActorWorld(), reinterpret_cast<uintptr_t>(form), 0};
		s_count++;
	}

	void Update(float dt)
	{
		if (s_busy) return;
		s_busy = true;
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		const uint32_t epoch = s_epoch;
		Corpse selected[kRetirementsPerFrame];
		uint32_t slots[kRetirementsPerFrame] = {};
		for (uint32_t i = 0; i < kCapacity; i++) {
			Corpse& corpse = s_corpses[i];
			if (!corpse.id) continue;
			Actor* actor = Resolve(corpse);
			if (!actor) {
				corpse = {};
				s_count--;
				continue;
			}
			corpse.age += dt;
			if (s_count <= kRetained || corpse.age < kInitialSeconds || !OffCamera(actor)) continue;
			for (uint32_t j = 0; j < kRetirementsPerFrame; j++) {
				if (selected[j].id && selected[j].age >= corpse.age) continue;
				for (uint32_t k = kRetirementsPerFrame - 1; k > j; k--) {
					selected[k] = selected[k - 1];
					slots[k] = slots[k - 1];
				}
				selected[j] = corpse;
				slots[j] = i;
				break;
			}
		}
		for (uint32_t i = 0; i < kRetirementsPerFrame && s_epoch == epoch && s_count > kRetained; i++) {
			const Corpse corpse = selected[i];
			if (!corpse.id) break;
			const Corpse& owned = s_corpses[slots[i]];
			if (owned.id != corpse.id || owned.instance != corpse.instance || owned.base != corpse.base || owned.world != corpse.world) continue;
			Actor* actor = Resolve(corpse);
			if (actor && !OffCamera(actor)) continue;
			s_corpses[slots[i]] = {};
			s_count--;
			//retirement can dispatch callbacks and replace the current world
			if (actor) SafeDeleteSpawnedRef(actor);
		}
		s_busy = false;
		if (s_clearPending) Clear();
	}

	void Reset()
	{
		s_epoch++;
		for (Corpse& corpse : s_corpses) corpse = {};
		s_count = 0;
		s_clearPending = false;
	}

	void Clear()
	{
		if (s_clearing) return;
		s_epoch++;
		if (s_busy) {
			s_clearPending = true;
			return;
		}
		s_busy = true;
		s_clearing = true;
		s_clearPending = false;
		const uint32_t epoch = s_epoch;
		Corpse retired[kCapacity];
		uint32_t count = 0;
		for (Corpse& corpse : s_corpses) {
			if (corpse.id) retired[count++] = corpse;
			corpse = {};
		}
		s_count = 0;
		for (uint32_t i = 0; i < count && s_epoch == epoch; i++) {
			if (Actor* actor = Resolve(retired[i])) SafeDeleteSpawnedRef(actor);
		}
		s_clearing = false;
		s_busy = false;
	}
}
