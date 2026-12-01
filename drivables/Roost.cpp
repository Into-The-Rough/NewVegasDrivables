#include "internal/prefix.h"
#include "nvse/GameProcess.h"
#include "drivables/Roost.h"
#include "drivables/Config.h"
#include "internal/havok.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/SceneApi.h"
#include "drivables/MaterialApi.h"
#include "drivables/VehicleCombat.h"
#include "drivables/Log.h"
#include "dynamics/RoostPolicy.h"
#include <cmath>

namespace Drivables::Roost {
	constexpr const char* kAnchor = "DrvRoost";
	constexpr const char* kClods = "DrvRoostClods";
	constexpr const char* kDust = "DrvRoostDust";
	constexpr float kLogPeriod = 2.0f;

	struct State {
		float strength = 0, pepperClock = 0, logClock = 0;
		bool logged = false;
	};

	static State s_states[kMaxAiSessions + 1];

	struct Cooldown {
		UInt32 refID = 0;
		float until = 0;
	};

	static Cooldown s_cooldowns[16];
	static float s_clock;

	static State& Current()
	{
		return s_states[IsAiBank(s_cur) ? 1 + (s_cur - s_aiSessions) : 0];
	}

	static NiAVObject* Find(NiAVObject* root, const char* name)
	{
		NiFixedString key = NiFixedString::Intern(name);
		return root ? root->GetObjectByName(&key) : nullptr;
	}

	static void Emit(NiAVObject* root, const char* name, float births)
	{
		NiAVObject* object = Find(root, name);
		if (!object || (*(UInt32*)object != kVtbl_NiParticleSystem && *(UInt32*)object != kVtbl_BSStripParticleSystem)) return;
		NiTimeController* controller = object->m_controller;
		if (!controller || *(UInt32*)controller != kVtbl_NiPSysEmitterCtlr
			|| controller->target != object) return;
		NiInterpolator* value = ((NiInterpController*)controller)->GetInterpolator(0);
		if (!value || *(UInt32*)value != kVtbl_NiFloatInterpolator) return;
		auto* rate = (NiFloatInterpolator*)value;
		//0xa3c6d0 consumes this cached value only while keyed data is absent
		if (!rate->data) rate->value = births;
	}

	static bool Cooling(UInt32 refID)
	{
		for (const auto& c : s_cooldowns)
			if (c.refID == refID && c.until > s_clock) return true;
		return false;
	}

	static void Cool(UInt32 refID)
	{
		Cooldown* slot = &s_cooldowns[0];
		for (auto& c : s_cooldowns) {
			if (c.refID == refID) {
				slot = &c;
				break;
			}
			if (c.until <= s_clock && slot->until > s_clock) slot = &c;
			if (c.until < slot->until) slot = &c;
		}
		*slot = {refID, s_clock + RoostPolicy::kPepperCooldown};
	}

	static const char* Rejection(Actor* actor, PlayerCharacter* pc)
	{
		if (!actor || actor == pc) return "player";
		if (actor->IsDeleted() || actor->GetDisabled()) return "deleted";
		if (!actor->parentCell || !actor->GetRefNiNode()) return "unloaded";
		if (actor->lifeState != Actor::kLifeState_Alive) return "dead";
		if (!actor->baseProcess || actor->baseProcess->processLevel != 0) return "process";
		if (actor->GetIsGhost()) return "ghost";
		if (actor->GetHasKnockedState()) return "down";
		if (actor->GetSitSleepState()) return "seated";
		if (actor->IsInCombat(false)) return "combat";
		if (IsRegisteredVehicleActor(actor)) return "vehicle";
		if (IsLivingMountActor(actor)) return "mount";
		if (IsCombatSurrogate(actor->refID)) return "surrogate";
		return nullptr;
	}

	//the fan is measured from the rear contact along the bike's heading on the ground plane
	static void Pepper(State& state, const NiVector3& origin, float dt)
	{
		state.pepperClock -= dt;
		if (state.pepperClock > 0) return;
		state.pepperClock = RoostPolicy::kPepperInterval;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		ProcessManager* pm = ProcessManager::Get();
		if (!pc || !pm) return;
		float backX = -s_hkFrame.fwdX, backY = -s_hkFrame.fwdY;
		float sideX = s_hkFrame.leftX, sideY = s_hkFrame.leftY;
		UInt32 ids[128];
		unsigned used = 0, walked = 0;
		for (auto n = pm->highActors.Head(); n && walked++ < 256; n = n->next)
			if (n->data && used < _countof(ids)) ids[used++] = n->data->refID;
		unsigned pushed = 0;
		for (unsigned i = 0; i < used && pushed < RoostPolicy::kPepperMax; ++i) {
			TESForm* form = LookupForm(ids[i]);
			Actor* actor = form && form->IsActor() ? (Actor*)form : nullptr;
			if (!actor || actor == pc || !actor->parentCell || actor->parentCell != pc->parentCell && (!actor->parentCell->worldSpace || !pc->parentCell || actor->parentCell->worldSpace != pc->parentCell->worldSpace)) continue;
			float dx = actor->position.x - origin.x, dy = actor->position.y - origin.y, dz = actor->position.z - origin.z;
			float along = dx * backX + dy * backY;
			float lateral = dx * sideX + dy * sideY;
			if (!RoostPolicy::InSpray(along, lateral, dz)) continue;
			if (Cooling(ids[i])) continue;
			if (const char* reason = Rejection(actor, pc)) {
				Log("roost: %08X in the fan, skipped (%s)", ids[i], reason);
				Cool(ids[i]);
				continue;
			}
			float force = actor->AdjustPushForce(RoostPolicy::PushAt(along, state.strength));
			if (!std::isfinite(force) || force <= 0) continue;
			Cool(ids[i]);
			Log("roost: peppered %08X at %.0f units, force %.2f strength %.2f", ids[i], along, force, state.strength);
			actor->baseProcess->PushActorAway(actor, origin.x, origin.y, origin.z - 8, force);
			++pushed;
			//the push can reorder the process lists, the snapshot stays valid but the actor is re-resolved
			form = LookupForm(ids[i]);
			if (!form || !form->IsActor()) break;
		}
	}

	void Update(TESObjectREFR* vehicle, float dt)
	{
		State& state = Current();
		if (!vehicle || !std::isfinite(dt) || dt <= 0) return;
		NiAVObject* root = (NiAVObject*)GetVehicleNode(vehicle);
		if (!root) return;
		s_clock += dt;
		if (s_clock > 36000) {
			s_clock -= 36000;
			for (auto& c : s_cooldowns) c = {};
		}
		const auto& patch = s_dynamics.patch[2];
		bool grounded = patch.supported && !s_airborne && !s_cur->passiveMotion && !s_rollover && !s_hkRollover.active;
		float target = RoostPolicy::Target(patch.slipRatio, s_actions.throttle,
			LooseGroundMaterial(s_cur->wheelSurfaceRuntime.wheelMaterial[2]), grounded && s_engineOn);
		state.strength = RoostPolicy::Follow(state.strength, target, dt);
		float scale = s_cfg.roost;
		Emit(root, kClods, RoostPolicy::Clods(state.strength, scale));
		Emit(root, kDust, RoostPolicy::Dust(state.strength, scale));
		if (state.strength > 0.01f && !state.logged) {
			state.logged = true;
			Log("roost: %08X spraying, slip %.2f throttle %.2f material %d speed %.1f", vehicle->refID,
				patch.slipRatio, s_actions.throttle, s_cur->wheelSurfaceRuntime.wheelMaterial[2], s_cur->planarMotion.speed / 70.0f);
		}
		if (state.strength <= 0.01f) state.logged = false;
		if (s_cur == &s_playerSession && state.strength >= RoostPolicy::kPepperStrength) {
			NiAVObject* anchor = Find(root, kAnchor);
			if (anchor) Pepper(state, anchor->m_transformWorld.translate, dt);
		} else state.pepperClock = 0;
	}

	void Reset(NiAVObject* root)
	{
		Emit(root, kClods, 0);
		Emit(root, kDust, 0);
		Current() = State();
	}
}
