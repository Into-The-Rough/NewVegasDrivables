#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "drivables/Config.h"
#include "drivables/OneBody.h"
#include "drivables/SceneApi.h"
#include "drivables/Balloon.h"
#include "drivables/BalloonCanvas.h"
#include "drivables/BalloonIdle.h"
#include <cmath>

namespace Drivables {
	Config* ProfileForForm(UInt32 formID);
}

namespace Drivables::BalloonIdle {
	constexpr unsigned kSlots = 3;
	constexpr float kRange = 6000.0f; //units from the player a parked balloon keeps moving
	constexpr float kRescan = 0.5f;
	constexpr float kStreamerHeight = 250.0f; //units the streamer hangs over the ground
	constexpr float kEnvelopeHeight = 900.0f;

	struct Slot {
		UInt32 hull = 0;
		BalloonCanvas::State canvas;
	};

	static Slot s_slots[kSlots];
	static float s_rescan = 0;

	static TESObjectREFR* Live(UInt32 id, NiNode** root)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		if (!form || !form->GetIsReference()) return nullptr;
		auto ref = (TESObjectREFR*)form;
		if (!ref->parentCell || ref->IsDeleted() || ref->GetDisabled()) return nullptr;
		*root = ref->GetRefNiNode();
		return *root ? ref : nullptr;
	}

	static Config* Profile(UInt32 hull)
	{
		Config* config = ProfileForForm(OneBody::ProfileFormForHull(hull));
		return config && IsBalloon(*config) ? config : nullptr;
	}

	static void Drop(Slot& slot)
	{
		NiNode* root = nullptr;
		if (slot.hull != Balloon::Piloted() && Live(slot.hull, &root)) BalloonCanvas::Release(slot.canvas, root);
		slot = Slot();
	}

	//the nearest parked balloons in reach, the one being flown is the pilot's own
	static void Rescan(const NiVector3& player)
	{
		UInt32 best[kSlots] = {};
		float bestDistance[kSlots] = {kRange, kRange, kRange};
		UInt32 ids[64], after = 0, piloted = Balloon::Piloted();
		for (;;) {
			UInt32 count = OneBody::CopyHullRefsAfter(after, ids, 64);
			if (!count) break;
			after = ids[count - 1];
			for (UInt32 i = 0; i < count; ++i) {
				NiNode* root = nullptr;
				TESObjectREFR* hull = ids[i] != piloted ? Live(ids[i], &root) : nullptr;
				if (!hull || !Profile(ids[i])) continue;
				float distance = std::hypot(hull->position.x - player.x, hull->position.y - player.y);
				for (unsigned k = 0; k < kSlots; ++k) {
					if (distance >= bestDistance[k]) continue;
					for (unsigned m = kSlots - 1; m > k; --m) {
						best[m] = best[m - 1];
						bestDistance[m] = bestDistance[m - 1];
					}
					best[k] = ids[i];
					bestDistance[k] = distance;
					break;
				}
			}
		}
		for (Slot& slot : s_slots) {
			bool kept = false;
			for (UInt32 id : best) kept |= id && id == slot.hull;
			if (slot.hull && !kept) Drop(slot);
		}
		for (UInt32 id : best) {
			if (!id) continue;
			bool held = false;
			for (const Slot& slot : s_slots) held |= slot.hull == id;
			for (Slot& slot : s_slots)
				if (!held && !slot.hull) {
					slot.hull = id;
					held = true;
				}
		}
	}

	void Update(float dt)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc || !pc->parentCell || !std::isfinite(dt) || dt <= 0) return;
		s_rescan -= dt;
		if (s_rescan <= 0) {
			s_rescan = kRescan;
			Rescan(pc->position);
		}
		for (Slot& slot : s_slots) {
			if (!slot.hull) continue;
			NiNode* root = nullptr;
			Config* config = slot.hull != Balloon::Piloted() ? Profile(slot.hull) : nullptr;
			if (!config || !Live(slot.hull, &root)) {
				slot = Slot();
				continue;
			}
			const BalloonDynamics::Params& p = config->balloonParams;
			BalloonCanvas::Inputs in;
			in.floatHeat = p.floatHeat;
			in.maxHeat = p.maxHeat;
			if (!Balloon::Heat(slot.hull, in.heat)) in.heat = p.floatHeat * p.preheat;
			in.breathe = p.breathe;
			Balloon::StillAir(p, kStreamerHeight, in.airX, in.airY);
			Balloon::StillAir(p, kEnvelopeHeight, in.windX, in.windY);
			in.anchored = 1;
			in.spin = p.spin;
			BalloonCanvas::Update(slot.canvas, root, in, dt);
		}
	}

	bool Adopt(UInt32 hull, const BalloonCanvas::State& state)
	{
		NiNode* root = nullptr;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		//a wreck's fabric lies baked flat
		if (!pc || !hull || !Profile(hull) || !Live(hull, &root) || !(OneBody::Health(hull) > 0)) return false;
		Slot* into = nullptr;
		float farthest = -1;
		for (Slot& slot : s_slots) {
			if (slot.hull == hull || !slot.hull) {
				into = &slot;
				break;
			}
			NiNode* other = nullptr;
			TESObjectREFR* ref = Live(slot.hull, &other);
			float distance = ref ? std::hypot(ref->position.x - pc->position.x, ref->position.y - pc->position.y) : kRange * 2;
			if (distance > farthest) {
				farthest = distance;
				into = &slot;
			}
		}
		if (into->hull && into->hull != hull) Drop(*into);
		into->hull = hull;
		into->canvas = state;
		return true;
	}

	void Take(UInt32 hull, BalloonCanvas::State& state)
	{
		for (Slot& slot : s_slots)
			if (hull && slot.hull == hull) {
				state = slot.canvas;
				slot = Slot();
			}
	}

	void Reset()
	{
		for (Slot& slot : s_slots) slot = Slot();
		s_rescan = 0;
	}
}
