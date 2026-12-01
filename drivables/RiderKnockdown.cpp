#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "drivables/RiderKnockdown.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/RideNavigationAccess.h"
#include "drivables/SceneQueries.h"
#include "drivables/Log.h"
#include <cmath>
#include <cstdio>

namespace Drivables::RiderKnockdown
{
	constexpr UInt32 kAddr_FindBlendObject = 0xC81C50;		//cdecl(nBip01), the fixed-depth walk 0xC82580 reads +0x18 from, null on a miss
	constexpr UInt32 kAddr_IsKindOf = 0x653290;				//thiscall(object, NiRTTI*), object or null
	constexpr UInt32 kRTTI_bhkBlendCollisionObject = 0x1267E64;

	static void* BlendObject(NiAVObject* node)
	{
		void* collision = node ? (void*)node->m_collisionObject : nullptr;
		return collision
			? ThisCall<void*>(kAddr_IsKindOf, collision, (void*)kRTTI_bhkBlendCollisionObject) : nullptr;
	}

	static void LogChain(Actor* actor, int state)
	{
		AnimData* data = actor->baseProcess ? actor->baseProcess->GetAnimData() : nullptr;
		NiNode* bip = data ? data->nBip01 : nullptr;
		//the knock machine skips an actor whose GetAnimData is the 1st person graph
		AnimData* machine = actor->GetAnimData();
		bool paused = actor == (Actor*)PlayerCharacter::GetSingleton()
			&& machine && machine == ((PlayerCharacter*)actor)->animData1stPerson;
		void* found = bip ? CdeclCall<void*>(kAddr_FindBlendObject, bip) : nullptr;
		const char* foundOn = found ? "a node off this chain" : "nothing, state 2 cannot end";
		char chain[400];
		int length = 0;
		chain[0] = 0;
		NiAVObject* node = bip;
		for (int depth = 0; node && depth <= 4 && length < (int)sizeof(chain) - 80; ++depth) {
			const char* name = node->GetName();
			void* blend = BlendObject(node);
			if (blend && blend == found) foundOn = name ? name : "<unnamed>";
			int wrote = blend
				? snprintf(chain + length, sizeof(chain) - length, "%s%.60s [blend %.2f]",
					depth ? " > " : "", name ? name : "<unnamed>", *(float*)((UInt8*)blend + 0x18))
				: snprintf(chain + length, sizeof(chain) - length, "%s%.60s",
					depth ? " > " : "", name ? name : "<unnamed>");
			if (wrote <= 0) break;
			length += wrote;
			NiNode* asNode = node->GetNiNode();
			node = asNode && asNode->m_children.firstFreeEntry && asNode->m_children.data
				? asNode->m_children.data[0] : nullptr;
		}
		Log("knockdown: %08X knock state %d, %s view, machine %s, chain %s, engine blend walk finds %.60s",
			actor->refID, state,
			actor == (Actor*)PlayerCharacter::GetSingleton()
				&& !((PlayerCharacter*)actor)->IsThirdPerson() ? "1st" : "3rd",
			paused ? "paused on the 1st person graph" : "running",
			length ? chain : "<no nBip01>", foundOn);
	}

	int Observe(Watch& watch, Actor* actor, float dt)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		int state = actor && actor->baseProcess ? (int)actor->baseProcess->GetKnockedState() : -1;
		if (state == 2) watch.ragdoll += dt;
		else {
			watch.ragdoll = 0;
			watch.retry = 0;
		}
		if (state > 0 && watch.state <= 0) LogChain(actor, state);
		watch.state = state;
		return state;
	}

	bool EndStuckRagdoll(Watch& watch, Actor* actor, float dt)
	{
		if (!std::isfinite(dt) || dt < 0) dt = 0;
		if (!actor || !actor->baseProcess || actor->GetDead() || watch.state != 2
			|| watch.ragdoll < kStuckRagdollSeconds) return false;
		watch.retry -= dt;
		if (watch.retry > 0) return false;
		watch.retry = kEndRetrySeconds;
		//0x920B80 self-gates on fatigue >= 0 and no paralysis, the load path uses it to reset a knocked player
		float fatigue = actor->avOwner.GetActorValue(kAVCode_Fatigue);
		bool paralysed = actor->GetIsParalyzed();
		float held = watch.ragdoll;
		actor->baseProcess->FinishKnockdown(actor);
		int state = actor->baseProcess ? (int)actor->baseProcess->GetKnockedState() : -1;
		Log("knockdown: %08X ragdoll held %.1fs in state 2, engine no-GetUp end gave state %d (fatigue %.0f paralysed %u)",
			actor->refID, held, state, fatigue, paralysed ? 1u : 0u);
		if (state != 2) {
			watch.ragdoll = 0;
			watch.state = state;
		}
		return state == 0;
	}

	static float FreeDistance(PlayerCharacter* pc, const VehicleBailout::Vector3& dir, float reach,
		UInt32 vehicleID, UInt32 filter)
	{
		NiVector3 from = { pc->position.x, pc->position.y, pc->position.z + kPushProbeHeight };
		NiVector3 to = { from.x + dir.x * reach, from.y + dir.y * reach, from.z + dir.z * reach };
		float start = 0;
		//actors and the thrown vehicle move with the rider, a wall behind them still counts
		for (int pass = 0; pass < 3; ++pass) {
			NiVector3 at = { from.x + dir.x * start, from.y + dir.y * start, from.z + dir.z * start };
			float fraction = 1.0f;
			bool complete = false;
			TESObjectREFR* owner = nullptr;
			bool hit = SceneQueries::ProbeRay(RideNavigationAccess::RayContext(), { at, to, filter, true },
				{ &fraction, nullptr, &owner, nullptr, nullptr, nullptr, &complete });
			if (!complete) return NAN;
			if (!hit || !std::isfinite(fraction)) return reach - kPushBodyRadius;
			float distance = start + (reach - start) * fraction;
			if (owner && (owner->IsActor() || owner->refID == vehicleID)) {
				start = distance + 1.0f;
				if (start >= reach) return reach - kPushBodyRadius;
				continue;
			}
			return distance - kPushBodyRadius;
		}
		return start - kPushBodyRadius;
	}

	VehicleBailout::ClearPush PlanPush(PlayerCharacter* pc, const VehicleBailout::Vector3& slide,
		const VehicleBailout::Vector3& side, float force, UInt32 vehicleID)
	{
		VehicleBailout::ClearPush plan;
		plan.direction = slide;
		if (!pc || !std::isfinite(force) || force <= 0) return plan;
		float travel = force * kPushTravelPerForce;
		if (travel > kPushTravelMax) travel = kPushTravelMax;
		float reach = travel + kPushBodyRadius;
		UInt32 filter = VehicleFilterInfo(pc, LAYER_CAMERAPICK);
		float slideFree = FreeDistance(pc, slide, reach, vehicleID, filter);
		float sideFree = std::isfinite(slideFree) && slideFree < travel
			? FreeDistance(pc, side, reach, vehicleID, filter) : NAN;
		plan = VehicleBailout::ChooseClearPush(slide, side, slideFree, sideFree, travel);
		if (plan.side || plan.scale < 1)
			Log("bailout: push path blocked, slide free %.0f side free %.0f of %.0f, %s x%.2f dir %.2f/%.2f/%.2f",
				slideFree, sideFree, travel, plan.side ? "side" : "slide", plan.scale,
				plan.direction.x, plan.direction.y, plan.direction.z);
		return plan;
	}
}
